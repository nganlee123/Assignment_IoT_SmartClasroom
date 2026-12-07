// Sensor Node: DHT20 (I2C) + photoresistor (analog) + OhStem ultrasonic V3 (Trig/Echo) -> ESP-NOW -> Gateway.
//
// What this firmware does beyond the LAB3 skeleton:
//  * pairs with the gateway by itself: broadcasts a PairReq on every channel until a gateway answers.
//    No MAC to copy, and when the gateway changes channel/interface (AP <-> STA) the node finds it again
//    in ~2 s instead of hopping channels every 10 s;
//  * samples the distance every 250 ms inside each 2 s window and sends median + minimum;
//  * reports which sensors are really wired (flags), so the gateway never treats "-1" as data;
//  * measures ESP-NOW delivery time (send -> MAC-level ACK) and loss: "[LAT]" lines for the report;
//  * accepts a firmware image from the gateway over ESP-NOW (T14, node side) with CRC check and
//    boot-count rollback.
#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <Update.h>
#include <Preferences.h>      // also included by common/ota_guard.h; listed here so PlatformIO's LDF finds the library
#include <DHT20.h>
#include <Adafruit_NeoPixel.h>
#include <algorithm>
#include <atomic>
#include "pins.h"
#include "gw_mac.h"
#include "shared_types.h"
#include "espnow_compat.h"
#include "crc32.h"
#include "ota_guard.h"

#define FW_VERSION 100          // 1.0.0 (reported to the gateway -> CoreIOT as node_fw)

enum NodeStatus { ST_INIT, ST_PAIRING, ST_OK, ST_SEND_FAIL, ST_SENSOR_ERR, ST_OTA };
static volatile NodeStatus g_status = ST_INIT;

static DHT20 dht20;
static std::atomic<bool> led2Requested{false};
static std::atomic<bool> led2On{false};
static uint32_t g_seq = 0;
static uint8_t  g_channel = 1;
static uint8_t  g_gwMac[6] = {0};
static uint8_t  g_myMac[6] = {0};
static const uint8_t BCAST[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

static volatile bool     g_paired = false;
static volatile bool     g_needPair = true;
static volatile bool     g_pairing = false;      // true while broadcasting PairReq (send callbacks ignored)
static volatile bool     g_pairAck = false;
static volatile bool     g_otaActive = false;
static volatile uint32_t g_period = SAMPLE_PERIOD_MS;

// ---- ESP-NOW delivery statistics (updated from the send callback) ----
static volatile uint32_t g_tSendUs = 0;
static volatile uint32_t g_ok = 0, g_fail = 0, g_failRun = 0;
static volatile uint64_t g_latSum = 0;
static volatile uint32_t g_latMin = 0xFFFFFFFF, g_latMax = 0;

struct RxMsg { uint8_t mac[6]; uint8_t len; uint8_t data[ESPNOW_MAX_MSG]; };
static QueueHandle_t qRx = NULL;

static bool macIsZero(const uint8_t *m) { for (int i = 0; i < 6; i++) if (m[i]) return false; return true; }

// ---------------------------------------------------------------- ESP-NOW callbacks
static void onSent(EspNowSendInfo, esp_now_send_status_t st)
{
  if (g_pairing || g_otaActive) return;            // only data frames count as statistics
  uint32_t dt = micros() - g_tSendUs;
  if (st == ESP_NOW_SEND_SUCCESS) {
    g_failRun = 0; g_ok = g_ok + 1;
    g_latSum += dt; if (dt < g_latMin) g_latMin = dt; if (dt > g_latMax) g_latMax = dt;
    if (g_status != ST_SENSOR_ERR) g_status = ST_OK;
  } else {
    g_failRun = g_failRun + 1; g_fail = g_fail + 1; g_status = ST_SEND_FAIL;
  }
}

static void onRecv(EspNowRecvInfo info, const uint8_t *data, int len)
{
  if (len < 1 || len > (int)ESPNOW_MAX_MSG || !qRx) return;
  RxMsg m;
  memcpy(m.mac, espnowSrcMac(info), 6);
  m.len = (uint8_t)len;
  memcpy(m.data, data, len);
  xQueueSend(qRx, &m, 0);                          // never block in the Wi-Fi task
}

// ---------------------------------------------------------------- peers / pairing
static void setGateway(const uint8_t *mac)
{
  if (!macIsZero(g_gwMac) && memcmp(g_gwMac, mac, 6) != 0) esp_now_del_peer(g_gwMac);   // gateway MAC changed (AP <-> STA)
  memcpy(g_gwMac, mac, 6);
  if (!esp_now_is_peer_exist(g_gwMac)) {
    esp_now_peer_info_t p = {};
    memcpy(p.peer_addr, g_gwMac, 6);
    p.channel = 0;                                 // 0 = follow the current channel
    p.encrypt = false;
    esp_now_add_peer(&p);
  }
}

// Broadcast PairReq on channels 1..13 (starting from the last good one) until a PairAck arrives.
static bool doPair()
{
  g_pairing = true; g_pairAck = false; g_status = ST_PAIRING;
  PairPacket req = {MSG_PAIR_REQ, PROTO_VER, (uint32_t)ESPNOW_PAIR_KEY, 0, FW_VERSION};
  for (int round = 0; round < 3 && !g_pairAck; round++) {
    for (int i = 0; i < 13 && !g_pairAck; i++) {
      uint8_t ch = (uint8_t)((g_channel - 1 + i) % 13 + 1);
      esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE);
      esp_now_send(BCAST, (uint8_t *)&req, sizeof(req));
      for (int w = 0; w < 12 && !g_pairAck; w++) vTaskDelay(pdMS_TO_TICKS(10));   // wait up to 120 ms
      if (g_pairAck) g_channel = ch;
    }
  }
  g_pairing = false;
  if (g_pairAck) {
    Serial.printf("[PAIR] gateway %02X:%02X:%02X:%02X:%02X:%02X on channel %u\n", g_gwMac[0], g_gwMac[1],
                  g_gwMac[2], g_gwMac[3], g_gwMac[4], g_gwMac[5], g_channel);
    g_paired = true; g_needPair = false; g_failRun = 0;
    return true;
  }
  Serial.println("[PAIR] no gateway answered, retrying");
  return false;
}

// ---------------------------------------------------------------- sensors
static float pingOnce()
{
  digitalWrite(TRIG_PIN, LOW);  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH); delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);
  unsigned long us = pulseIn(ECHO_PIN, HIGH, ECHO_TIMEOUT_US);
  if (!us) return -1;
  float cm = us * 0.0343f / 2.0f;
  return (cm < DIST_MIN_CM || cm > DIST_MAX_CM) ? -1 : cm;
}

// One distance sample = median of DIST_PINGS pings (rejects single spurious echoes).
static float readDistanceCm()
{
  float v[DIST_PINGS]; int n = 0;
  for (int i = 0; i < DIST_PINGS; i++) {
    float c = pingOnce();
    if (c >= 0) v[n++] = c;
    vTaskDelay(pdMS_TO_TICKS(DIST_PING_GAP_MS));
  }
  if (n == 0) return -1;
  std::sort(v, v + n);
  return v[n / 2];
}

static float readLightRaw()
{
  uint32_t s = 0;
  for (int i = 0; i < LIGHT_OVERSAMPLE; i++) s += analogRead(LIGHT_PIN);
  return (float)s / LIGHT_OVERSAMPLE;
}

static void printStats()
{
  uint32_t tot = g_ok + g_fail;
  Serial.printf("[LAT] sent=%lu ok=%lu fail=%lu loss=%.1f%% delivery_us avg=%.0f min=%lu max=%lu\n",
                (unsigned long)tot, (unsigned long)g_ok, (unsigned long)g_fail,
                tot ? 100.0f * g_fail / tot : 0.0f,
                g_ok ? (float)((double)g_latSum / g_ok) : 0.0f,
                (unsigned long)(g_ok ? g_latMin : 0), (unsigned long)g_latMax);
}

static void sensor_task(void *)
{
  Wire.begin(I2C_SDA, I2C_SCL);
  dht20.begin();
  if (LIGHT_PIN >= 0) pinMode(LIGHT_PIN, INPUT);
  const bool haveDist = (TRIG_PIN >= 0 && ECHO_PIN >= 0);
  if (haveDist) { pinMode(TRIG_PIN, OUTPUT); pinMode(ECHO_PIN, INPUT); }

  float emaT = 0, emaH = 0;
  bool first = true;
  uint32_t lastStat = millis();

  while (1)
  {
    if (g_otaActive) { vTaskDelay(pdMS_TO_TICKS(200)); continue; }       // firmware transfer in progress

    // (Re-)pair when never paired, when the gateway said "unknown node" (NACK), or when 5 frames in a row
    // got no MAC-level ACK (gateway moved to another channel/interface or went away).
    if (!g_paired || g_needPair || g_failRun >= 5) {
      g_paired = false;
      if (!doPair()) { vTaskDelay(pdMS_TO_TICKS(1000)); continue; }
    }

    // ---- one window: fast distance sampling, then one DHT20 read ----
    uint32_t period = g_period, t0 = millis();
    float dv[24]; int dn = 0;
    if (haveDist) {
      while (millis() - t0 + DIST_SAMPLE_MS + 150 < period && dn < 24) {
        float d = readDistanceCm();
        if (d >= 0) dv[dn++] = d;
        vTaskDelay(pdMS_TO_TICKS(DIST_SAMPLE_MS));
      }
    }
    uint32_t used = millis() - t0;
    if (used < period) vTaskDelay(pdMS_TO_TICKS(period - used));
    float dmed = -1, dmin = -1;
    if (dn) { std::sort(dv, dv + dn); dmed = dv[dn / 2]; dmin = dv[0]; }

    int rc = dht20.read();
    float t = dht20.getTemperature(), h = dht20.getHumidity();
    bool bad = (rc != DHT20_OK) || isnan(t) || isnan(h) || t < -40 || t > 80 || h < 0 || h > 100;

    if (bad) {
      g_status = ST_SENSOR_ERR;
      Serial.printf("[SENSOR] DHT20 error (rc=%d)\n", rc);
    } else {
      if (first) { emaT = t; emaH = h; first = false; }
      else { emaT = EMA_ALPHA * t + (1 - EMA_ALPHA) * emaT; emaH = EMA_ALPHA * h + (1 - EMA_ALPHA) * emaH; }

      SensorPacket pkt = {};
      pkt.type = MSG_SENSOR; pkt.ver = PROTO_VER;
      pkt.flags = (LIGHT_PIN >= 0 ? FLAG_LIGHT : 0) | (haveDist ? FLAG_DIST : 0) |
                  FLAG_LED2 | (led2On.load() ? FLAG_LED2_ON : 0);
      pkt.n_valid = (uint8_t)dn;
      pkt.seq = g_seq++;
      pkt.ts_ms = millis();
      pkt.temp = emaT; pkt.hum = emaH;
      pkt.light = (LIGHT_PIN >= 0) ? readLightRaw() : -1;
      pkt.dist = dmed; pkt.dist_min = dmin;
      pkt.fw = FW_VERSION;

      g_tSendUs = micros();
      esp_err_t e = esp_now_send(g_gwMac, (uint8_t *)&pkt, sizeof(pkt));
      Serial.printf("[TX] seq=%lu T=%.2f H=%.1f L=%.0f D=%.1f Dmin=%.1f (%d/%d echoes) send=%s\n",
                    (unsigned long)pkt.seq, pkt.temp, pkt.hum, pkt.light, pkt.dist, pkt.dist_min, dn,
                    haveDist ? (int)(period / DIST_SAMPLE_MS) : 0, e == ESP_OK ? "queued" : "ERR");
      if (e != ESP_OK) g_failRun = g_failRun + 1;      // e.g. peer missing: force a re-pair
    }
    if (millis() - lastStat > 30000) { lastStat = millis(); printStats(); }
  }
}

// ---------------------------------------------------------------- status LED
static void neopixel_task(void *)
{
  Adafruit_NeoPixel strip(1, NEO_PIN, NEO_GRB + NEO_KHZ800);
  Adafruit_NeoPixel led2(4, LED2_RGB_PIN, NEO_GRB + NEO_KHZ800);
  strip.begin(); strip.clear(); strip.show();
  led2.begin(); led2.clear(); led2.show();
  bool blink = false;
  while (1)
  {
    const bool wanted = led2Requested.load();
    if (wanted != led2On.load()) {
      led2.fill(wanted ? led2.Color(0, 48, 0) : 0);
      led2.show();
      led2On.store(wanted);
      Serial.printf("[LED2] %s\n", wanted ? "ON" : "OFF");
    }

    blink = !blink;
    switch (g_status) {
      case ST_OK:         strip.setPixelColor(0, strip.Color(0, 255, 0)); break;              // green
      case ST_SEND_FAIL:  strip.setPixelColor(0, strip.Color(255, 0, 0)); break;              // red
      case ST_SENSOR_ERR: strip.setPixelColor(0, blink ? strip.Color(255, 255, 0) : 0); break; // yellow blink
      case ST_PAIRING:    strip.setPixelColor(0, blink ? strip.Color(0, 0, 255) : 0); break;   // blue blink
      case ST_OTA:        strip.setPixelColor(0, strip.Color(160, 0, 160)); break;             // purple
      default:            strip.setPixelColor(0, strip.Color(0, 0, 255)); break;
    }
    strip.show();
    vTaskDelay(pdMS_TO_TICKS(300));
  }
}

// ---------------------------------------------------------------- receive task: pairing, commands, OTA
static void sendOtaAck(uint32_t next, uint8_t status)
{
  OtaAckPacket a = {MSG_OTA_ACK, next, status};
  esp_now_send(g_gwMac, (uint8_t *)&a, sizeof(a));
}

static void rx_task(void *)
{
  RxMsg m;
  uint32_t otaExpected = 0, otaSize = 0, otaCrc = 0, otaLastMs = 0;
  bool confirmed = false;

  while (1)
  {
    if (xQueueReceive(qRx, &m, pdMS_TO_TICKS(500)) == pdTRUE)
    {
      const uint8_t type = m.data[0];
      const bool fromGw = g_paired && memcmp(m.mac, g_gwMac, 6) == 0;

      if (type == MSG_PAIR_ACK && m.len == sizeof(PairPacket) && g_pairing) {
        PairPacket *a = (PairPacket *)m.data;
        if (a->ver == PROTO_VER && a->key == (uint32_t)ESPNOW_PAIR_KEY &&
            (macIsZero(GW_MAC_LOCK) || memcmp(GW_MAC_LOCK, m.mac, 6) == 0)) {
          setGateway(m.mac);
          g_pairAck = true;
        }
      }
      else if (type == MSG_NACK && m.len == sizeof(NackPacket)) {
        NackPacket *n = (NackPacket *)m.data;
        if (memcmp(n->mac, g_myMac, 6) == 0 && !g_otaActive) { Serial.println("[PAIR] gateway does not know us -> re-pair"); g_needPair = true; }
      }
      else if (type == MSG_CMD && m.len == sizeof(CmdPacket) && fromGw) {
        CmdPacket *c = (CmdPacket *)m.data;
        if (c->cmd == CMD_SET_PERIOD) { g_period = constrain(c->arg, 1000UL, 60000UL); Serial.printf("[CMD] period = %lu ms\n", (unsigned long)g_period); }
        else if (c->cmd == CMD_REBOOT) { Serial.println("[CMD] reboot"); delay(100); ESP.restart(); }
        else if (c->cmd == CMD_SET_LED2 && c->arg <= 1 && !g_otaActive) {
          led2Requested.store(c->arg == 1);
        }
      }
      else if (type == MSG_OTA_BEGIN && m.len == sizeof(OtaBeginPacket) && fromGw) {
        OtaBeginPacket *b = (OtaBeginPacket *)m.data;
        if (g_otaActive) { Update.abort(); }
        g_otaActive = true; g_status = ST_OTA;
        if (b->size > 0 && Update.begin(b->size)) {
          otaExpected = 0; otaCrc = 0; otaSize = b->size; otaLastMs = millis();
          Serial.printf("[OTA] begin, %lu bytes\n", (unsigned long)otaSize);
          sendOtaAck(0, 0);
        } else {
          g_otaActive = false; g_status = ST_OK;
          Serial.printf("[OTA] begin failed: %s\n", Update.errorString());
          sendOtaAck(0, 1);
        }
      }
      else if (type == MSG_OTA_DATA && fromGw && g_otaActive && m.len >= OTA_DATA_HEADER) {
        OtaDataPacket *d = (OtaDataPacket *)m.data;
        if (d->len > 0 && d->len <= OTA_CHUNK_BYTES && m.len >= OTA_DATA_HEADER + d->len) {
          otaLastMs = millis();
          if (d->offset == otaExpected) {
            if (Update.write(d->data, d->len) == d->len) {
              otaCrc = crc32_update(otaCrc, d->data, d->len);
              otaExpected += d->len;
              if ((otaExpected / OTA_CHUNK_BYTES) % 200 == 0) Serial.printf("[OTA] %lu/%lu\n", (unsigned long)otaExpected, (unsigned long)otaSize);
              sendOtaAck(otaExpected, 0);
            } else {
              Serial.printf("[OTA] write failed: %s\n", Update.errorString());
              Update.abort(); g_otaActive = false; g_status = ST_OK;
              sendOtaAck(otaExpected, 1);
            }
          } else {
            sendOtaAck(otaExpected, 0);             // duplicate or gap: tell the gateway where we are
          }
        }
      }
      else if (type == MSG_OTA_END && m.len == sizeof(OtaEndPacket) && fromGw && g_otaActive) {
        OtaEndPacket *e = (OtaEndPacket *)m.data;
        if (otaExpected == otaSize && otaCrc == e->crc && Update.end(true)) {
          Serial.println("[OTA] image verified, restarting into the new firmware");
          otaGuardArm();
          sendOtaAck(otaExpected, 0);
          delay(400);
          ESP.restart();
        } else {
          Serial.printf("[OTA] verify failed (got %lu/%lu bytes, crc %08lX vs %08lX): %s\n",
                        (unsigned long)otaExpected, (unsigned long)otaSize, (unsigned long)otaCrc,
                        (unsigned long)e->crc, Update.errorString());
          Update.abort(); g_otaActive = false; g_status = ST_OK;
          sendOtaAck(otaExpected, 3);
        }
      }
    }

    if (g_otaActive && millis() - otaLastMs > 10000) {          // gateway vanished mid-transfer
      Serial.println("[OTA] timeout, aborted (old firmware stays)");
      Update.abort(); g_otaActive = false; g_status = ST_OK;
    }
    // Healthy for 30 s and paired: a freshly flashed image is now confirmed (no rollback).
    if (!confirmed && g_paired && millis() > 30000) { otaGuardConfirm(); confirmed = true; }
  }
}

void setup()
{
  Serial.begin(115200);
  otaGuardBoot();                                   // may roll back to the previous firmware

  qRx = xQueueCreate(8, sizeof(RxMsg));
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  esp_wifi_set_channel(g_channel, WIFI_SECOND_CHAN_NONE);
  esp_read_mac(g_myMac, ESP_MAC_WIFI_STA);
  Serial.printf("[NODE] fw %d.%d.%d  MAC %02X:%02X:%02X:%02X:%02X:%02X\n", FW_VERSION / 100, (FW_VERSION / 10) % 10,
                FW_VERSION % 10, g_myMac[0], g_myMac[1], g_myMac[2], g_myMac[3], g_myMac[4], g_myMac[5]);

  if (esp_now_init() != ESP_OK) { Serial.println("[NODE] esp_now_init failed"); }
  esp_now_register_send_cb(onSent);
  esp_now_register_recv_cb(onRecv);
  esp_now_peer_info_t b = {};
  memcpy(b.peer_addr, BCAST, 6);
  b.channel = 0; b.encrypt = false;
  esp_now_add_peer(&b);                             // broadcast peer for PairReq

  xTaskCreate(rx_task,       "rx",     4096, NULL, 3, NULL);
  xTaskCreate(sensor_task,   "sensor", 4096, NULL, 2, NULL);
  xTaskCreate(neopixel_task, "neo",    2048, NULL, 1, NULL);
}

void loop() { vTaskDelay(pdMS_TO_TICKS(1000)); }
