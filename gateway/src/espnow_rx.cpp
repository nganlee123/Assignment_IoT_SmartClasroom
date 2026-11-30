// ESP-NOW receiver (gateway). The callback only copies the packet into a queue; everything else
// (averaging, levels, printing) runs in espnow_rx_task.
#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include "global.h"
#include "sensor_avg.h"
#include "levels.h"
#include "mainserver.h"

#define CSV_LOG 1   // 1 = print "CSV,t,h,l,d" per sample: used by ai/collect_serial.py

static uint32_t s_lastSeq = 0, s_rx = 0, s_lost = 0;
static bool s_haveSeq = false;

// Core >= 3.0: first argument is esp_now_recv_info_t*; core 2.x: const uint8_t* mac.
#if ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 0, 0)
static void onRecv(const esp_now_recv_info_t *, const uint8_t *data, int len)
#else
static void onRecv(const uint8_t *, const uint8_t *data, int len)
#endif
{
  if (len == sizeof(SensorPacket) && qSensor) xQueueSend(qSensor, data, 0);   // never block here
}

// Must be called after EVERY WiFi.mode() change (AP <-> STA): see startAP()/main_server_task().
void espnowReinit()
{
  esp_now_deinit();
  if (esp_now_init() != ESP_OK) { Serial.println("[RX] esp_now_init failed"); return; }
  esp_now_register_recv_cb(onRecv);
  uint8_t ch; wifi_second_chan_t sc;
  esp_wifi_get_channel(&ch, &sc);
  Serial.printf("[RX] ESP-NOW ready on channel %u\n", ch);
}

void espnow_rx_task(void *)
{
  Serial.print("[GW] MAC = "); Serial.println(WiFi.macAddress());   // put this into sensor_node/include/gw_mac.h
  SensorPacket p;
  uint32_t lastStat = millis();

  while (1)
  {
    if (xQueueReceive(qSensor, &p, pdMS_TO_TICKS(500)) == pdTRUE)
    {
      s_rx++;
      if (s_haveSeq && p.seq > s_lastSeq + 1) s_lost += p.seq - s_lastSeq - 1;
      if (s_haveSeq && p.seq < s_lastSeq) { s_lost = 0; s_rx = 1; }       // sensor node rebooted
      s_lastSeq = p.seq; s_haveSeq = true;

      addSample(p);
      float t, h, l, d;
      if (getAverage4(&t, &h, &l, &d)) {
        updateLevels(t, h, l, d, millis());
        Serial.printf("[RX] seq=%lu raw T=%.2f H=%.1f | avg T=%.2f H=%.1f L=%.0f D=%.1f\n",
                      (unsigned long)p.seq, p.temp, p.hum, t, h, l, d);
#if CSV_LOG
        Serial.printf("CSV,%.2f,%.2f,%.0f,%.1f\n", t, h, l, d);
#endif
      }
    }
    if (millis() - lastStat > 30000) {
      lastStat = millis();
      uint32_t total = s_rx + s_lost;
      Serial.printf("[STAT] received=%lu lost=%lu loss=%.1f%%\n", (unsigned long)s_rx, (unsigned long)s_lost,
                    total ? 100.0f * s_lost / total : 0.0f);
    }
  }
}
