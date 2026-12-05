// ESP-NOW side of the gateway. The receive callback only copies the frame into a queue; everything else
// (pairing, source check, averaging, levels, statistics, OTA acks) runs in espnow_rx_task.
//
// Pairing (replaces the hand-copied MAC and the slow channel hopping of the first version):
//   node  --PairReq(key) broadcast on ch 1..13-->  gateway (listens on its current channel)
//   node  <--PairAck(channel) unicast------------  gateway   (frame source MAC = the MAC to use,
//                                                              i.e. the AP MAC in AP mode, STA MAC in STA mode)
// Only the paired node's MSG_SENSOR frames are accepted; frames from any other MAC are dropped (and the
// sender is told to pair again with a broadcast NACK, rate limited).
#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <Preferences.h>
#include "global.h"
#include "sensor_avg.h"
#include "levels.h"
#include "config.h"
#include "espnow_rx.h"
#include "espnow_compat.h"
#include "crc32.h"
#include "events.h"

#define CSV_LOG 1                 // 1 = print "CSV,t,h,light_pct,d" per sample: used by ai/collect_serial.py
#define ENABLE_RSSI_SNIFFER 1     // read the real ESP-NOW RSSI (promiscuous mode, management frames only)

static const uint8_t BCAST[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
static uint8_t s_nodeMac[6] = {0};
static volatile bool s_nodeKnown = false;

static uint32_t s_lastSeq = 0;
static bool s_haveSeq = false;

// ---- OTA relay state (written by espnow_rx_task, read by the web task that streams the image) ----
static volatile bool s_ackFlag = false;
static volatile uint32_t s_ackNext = 0;
static volatile uint8_t s_ackStatus = 0;
static uint32_t s_otaOff = 0, s_otaCrc = 0;

bool nodeKnown() { return s_nodeKnown; }

static bool isNodeMac(const uint8_t *m) { return s_nodeKnown && memcmp(m, s_nodeMac, 6) == 0; }
static wifi_interface_t ifidx() { return WiFi.getMode() == WIFI_AP ? WIFI_IF_AP : WIFI_IF_STA; }

static void ensurePeer(const uint8_t *mac)
{
  if (esp_now_is_peer_exist(mac)) return;
  esp_now_peer_info_t p = {};
  memcpy(p.peer_addr, mac, 6);
  p.channel = 0;                          // follow the current channel
  p.ifidx = ifidx();                      // AP-only mode must send through the AP interface
  p.encrypt = false;
  esp_now_add_peer(&p);
}

static esp_err_t sendTo(const uint8_t *mac, const void *d, size_t n)
{
  ensurePeer(mac);
  return esp_now_send(mac, (const uint8_t *)d, n);
}

// ---------------------------------------------------------------- callbacks
static void onRecv(EspNowRecvInfo info, const uint8_t *data, int len)
{
  if (len < 1 || len > (int)ESPNOW_MAX_MSG || !qRx) return;
  RxMsg m;
  memcpy(m.mac, espnowSrcMac(info), 6);
  m.len = (uint8_t)len;
  memcpy(m.data, data, len);
  xQueueSend(qRx, &m, 0);                 // never block in the Wi-Fi task
}

#if ENABLE_RSSI_SNIFFER
// ESP-NOW frames are vendor action frames (management type). Core 2.x does not hand the RSSI to the receive
// callback, so read it from the promiscuous feed: addr2 (transmitter) sits at offset 10 of the 802.11 header.
static void snifferCb(void *buf, wifi_promiscuous_pkt_type_t type)
{
  if (type != WIFI_PKT_MGMT || !s_nodeKnown) return;
  const wifi_promiscuous_pkt_t *p = (const wifi_promiscuous_pkt_t *)buf;
  if (p->rx_ctrl.sig_len < 16) return;
  if (memcmp(p->payload + 10, s_nodeMac, 6) == 0) g_linkRssi = p->rx_ctrl.rssi;
}
#endif

void espnowReinit()
{
  esp_now_deinit();
  if (esp_now_init() != ESP_OK) { Serial.println("[RX] esp_now_init failed"); return; }
  esp_now_register_recv_cb(onRecv);
  ensurePeer(BCAST);                      // for NACK
  if (s_nodeKnown) ensurePeer(s_nodeMac);
#if ENABLE_RSSI_SNIFFER
  wifi_promiscuous_filter_t f = {WIFI_PROMIS_FILTER_MASK_MGMT};
  esp_wifi_set_promiscuous_filter(&f);
  esp_wifi_set_promiscuous_rx_cb(snifferCb);
  esp_wifi_set_promiscuous(true);
#endif
  uint8_t ch; wifi_second_chan_t sc;
  esp_wifi_get_channel(&ch, &sc);
  Serial.printf("[RX] ESP-NOW ready on channel %u (%s)\n", ch, WiFi.getMode() == WIFI_AP ? "AP" : "STA");
}

// ---------------------------------------------------------------- gateway -> node
bool nodeSendCmd(uint8_t cmd, uint32_t arg)
{
  if (!s_nodeKnown) return false;
  CmdPacket c = {MSG_CMD, cmd, arg};
  return sendTo(s_nodeMac, &c, sizeof(c)) == ESP_OK;
}

// One OTA frame with application-level ACK. Returns true when the node confirms `expectNext`.
static bool otaTx(const void *pkt, size_t len, uint32_t expectNext, int tries, uint32_t waitMs)
{
  for (int t = 0; t < tries; t++) {
    s_ackFlag = false;
    if (sendTo(s_nodeMac, pkt, len) != ESP_OK) { vTaskDelay(pdMS_TO_TICKS(20)); continue; }
    uint32_t t0 = millis();
    while (millis() - t0 < waitMs) {
      if (s_ackFlag) {
        if (s_ackStatus != 0) return false;                       // node reported an error
        if (s_ackNext == expectNext) return true;
        break;                                                    // duplicate/gap ACK: resend
      }
      vTaskDelay(pdMS_TO_TICKS(2));
    }
  }
  return false;
}

bool nodeOtaBegin(uint32_t size)
{
  if (!s_nodeKnown) return false;
  s_otaOff = 0; s_otaCrc = 0;
  g_nodeOtaBusy = true;
  OtaBeginPacket b = {MSG_OTA_BEGIN, size};
  bool ok = otaTx(&b, sizeof(b), 0, 1, 10000);                    // the node erases the target slot first
  if (!ok) g_nodeOtaBusy = false;
  return ok;
}

bool nodeOtaWrite(const uint8_t *d, size_t n)
{
  while (n) {
    size_t k = n > OTA_CHUNK_BYTES ? OTA_CHUNK_BYTES : n;
    OtaDataPacket p;
    p.type = MSG_OTA_DATA; p.offset = s_otaOff; p.len = (uint8_t)k;
    memcpy(p.data, d, k);
    if (!otaTx(&p, OTA_DATA_HEADER + k, s_otaOff + k, 6, 150)) { g_nodeOtaBusy = false; return false; }
    s_otaCrc = crc32_update(s_otaCrc, d, k);
    s_otaOff += k; d += k; n -= k;
  }
  return true;
}

bool nodeOtaEnd()
{
  OtaEndPacket e = {MSG_OTA_END, s_otaCrc};
  bool ok = otaTx(&e, sizeof(e), s_otaOff, 1, 10000);             // node verifies the image, then reboots
  g_nodeOtaBusy = false;
  if (ok) { g_lastRxMs = 0; s_haveSeq = false; }                  // node will be silent for a few seconds
  return ok;
}

// ---------------------------------------------------------------- receive task
static void handleSensor(const RxMsg &m)
{
  const SensorPacket *p = (const SensorPacket *)m.data;
  if (p->ver != PROTO_VER) return;

  if (s_haveSeq && p->seq == s_lastSeq) return;                   // duplicate
  if (s_haveSeq && p->seq > s_lastSeq + 1) g_lostCount = g_lostCount + (p->seq - s_lastSeq - 1);
  // p->seq < s_lastSeq = the node rebooted: new baseline, the cumulative totals are kept on purpose
  s_lastSeq = p->seq; s_haveSeq = true;
  g_rxCount = g_rxCount + 1;

  bool wasOnline = nodeOnline();
  g_lastRxMs = millis();
  if (!wasOnline) { clearSamples(); Serial.println("[NODE] online"); eventLog("node", "online"); }
  g_nodeFlags = p->flags;
  g_nodeFw = p->fw;

  addSample(*p);
  float t, h, l, d;
  if (getAverage4(&t, &h, &l, &d)) {
    Config c = cfgGet();
    updateLevels(c, t, h, l, p->dist_min, p->flags, millis());
    float lp = lightPct(l, c);
    Serial.printf("[RX] seq=%lu raw T=%.2f H=%.1f L=%.0f D=%.1f Dmin=%.1f rssi=%d | avg T=%.2f H=%.1f L=%.0f(%.0f%%) D=%.1f\n",
                  (unsigned long)p->seq, p->temp, p->hum, p->light, p->dist, p->dist_min, (int)g_linkRssi, t, h, l, lp, d);
#if CSV_LOG
    Serial.printf("CSV,%.2f,%.2f,%.1f,%.1f\n", t, h, lp, d);
#endif
  }
}

static void handleMsg(const RxMsg &m, uint32_t &lastNack)
{
  switch (m.data[0]) {
    case MSG_PAIR_REQ: {
      if (m.len != sizeof(PairPacket)) return;
      const PairPacket *r = (const PairPacket *)m.data;
      if (r->ver != PROTO_VER || r->key != (uint32_t)ESPNOW_PAIR_KEY) return;
      bool changed = !s_nodeKnown || memcmp(s_nodeMac, m.mac, 6) != 0;
      if (changed) {
        memcpy(s_nodeMac, m.mac, 6); s_nodeKnown = true;
        Preferences p; p.begin("espnow", false); p.putBytes("node", s_nodeMac, 6); p.end();
        g_linkRssi = 0;
      }
      uint8_t ch; wifi_second_chan_t sc; esp_wifi_get_channel(&ch, &sc);
      PairPacket a = {MSG_PAIR_ACK, PROTO_VER, (uint32_t)ESPNOW_PAIR_KEY, ch, 0};
      sendTo(m.mac, &a, sizeof(a));
      Serial.printf("[PAIR] node %02X:%02X:%02X:%02X:%02X:%02X fw=%u %s, channel %u\n", m.mac[0], m.mac[1], m.mac[2],
                    m.mac[3], m.mac[4], m.mac[5], r->fw, changed ? "paired" : "re-confirmed", ch);
      break;
    }
    case MSG_SENSOR:
      if (m.len != sizeof(SensorPacket)) return;
      if (!isNodeMac(m.mac)) {                                    // stranger, or we lost our pairing table
        if (millis() - lastNack > 1000) {
          lastNack = millis();
          NackPacket n = {MSG_NACK, PROTO_VER, {0}};
          memcpy(n.mac, m.mac, 6);
          sendTo(BCAST, &n, sizeof(n));
        }
        return;
      }
      handleSensor(m);
      break;
    case MSG_OTA_ACK:
      if (m.len == sizeof(OtaAckPacket) && isNodeMac(m.mac)) {
        const OtaAckPacket *a = (const OtaAckPacket *)m.data;
        s_ackNext = a->next; s_ackStatus = a->status; s_ackFlag = true;
      }
      break;
    default: break;
  }
}

void espnow_rx_task(void *)
{
  uint8_t sta[6], ap[6];
  esp_read_mac(sta, ESP_MAC_WIFI_STA); esp_read_mac(ap, ESP_MAC_WIFI_SOFTAP);
  Serial.printf("[GW] STA MAC %02X:%02X:%02X:%02X:%02X:%02X | AP MAC %02X:%02X:%02X:%02X:%02X:%02X (no need to copy: nodes pair automatically)\n",
                sta[0], sta[1], sta[2], sta[3], sta[4], sta[5], ap[0], ap[1], ap[2], ap[3], ap[4], ap[5]);

  { Preferences p; p.begin("espnow", true);
    if (p.getBytes("node", s_nodeMac, 6) == 6) { s_nodeKnown = true; Serial.println("[GW] remembered paired node from NVS"); }
    p.end(); }

  RxMsg m;
  uint32_t lastStat = millis(), lastNack = 0;
  bool wasOnline = false;

  while (1)
  {
    if (xQueueReceive(qRx, &m, pdMS_TO_TICKS(500)) == pdTRUE) handleMsg(m, lastNack);

    bool on = nodeOnline();
    if (wasOnline && !on && !g_nodeOtaBusy) {
      Serial.println("[NODE] OFFLINE (no packet for 10 s)");
      levelsNodeOffline();
      eventLog("node", "offline");
    }
    wasOnline = on;

    if (millis() - lastStat > 30000) {
      lastStat = millis();
      uint32_t total = g_rxCount + g_lostCount;
      Serial.printf("[STAT] node=%s received=%lu lost=%lu loss=%.1f%% rssi=%d dBm\n", on ? "online" : "OFFLINE",
                    (unsigned long)g_rxCount, (unsigned long)g_lostCount,
                    total ? 100.0f * g_lostCount / total : 0.0f, (int)g_linkRssi);
    }
  }
}
