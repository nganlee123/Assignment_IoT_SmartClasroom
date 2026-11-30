// Sensor Node: DHT20 + light + distance -> ESP-NOW -> Gateway.
// Built from LAB3 (Wire.begin(11,12), DHT20, EMA filter, NeoPixel status task).
#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <DHT20.h>
#include <Adafruit_NeoPixel.h>
#include "pins.h"
#include "gw_mac.h"
#include "shared_types.h"

enum NodeStatus { ST_INIT, ST_OK, ST_SEND_FAIL, ST_SENSOR_ERR };
static volatile NodeStatus g_status = ST_INIT;

static DHT20 dht20;
static uint32_t g_seq = 0;
static uint8_t  g_channel = 1;
static volatile int g_failCount = 0;

// ---- ESP-NOW callbacks: signature depends on the Arduino-ESP32 core version ----
// (core 2.x: const uint8_t* mac; core >= 3.1: const wifi_tx_info_t*). If the compiler complains,
// check the signature in esp_now.h of YOUR core and adjust this one function.
#if ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 1, 0)
static void onSent(const wifi_tx_info_t *, esp_now_send_status_t st)
#else
static void onSent(const uint8_t *, esp_now_send_status_t st)
#endif
{
  if (st == ESP_NOW_SEND_SUCCESS) { g_failCount = 0; if (g_status != ST_SENSOR_ERR) g_status = ST_OK; }
  else { g_failCount++; g_status = ST_SEND_FAIL; }
}

static void setChannel(uint8_t ch)
{
  esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE);
  Serial.printf("[TX] channel -> %u\n", ch);
}

static void espnowSetup()
{
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  setChannel(g_channel);
  if (esp_now_init() != ESP_OK) { Serial.println("[TX] esp_now_init failed"); return; }
  esp_now_register_send_cb(onSent);
  esp_now_peer_info_t p = {};
  memcpy(p.peer_addr, GW_MAC, 6);
  p.channel = 0;            // 0 = use the current channel
  p.encrypt = false;
  esp_now_add_peer(&p);
}

static float readDistanceCm()
{
  if (TRIG_PIN < 0 || ECHO_PIN < 0) return -1;
  digitalWrite(TRIG_PIN, LOW);  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH); delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);
  unsigned long us = pulseIn(ECHO_PIN, HIGH, 30000);      // 30 ms timeout
  return us ? us * 0.0343f / 2.0f : -1;
}

static void sensor_task(void *)
{
  Wire.begin(I2C_SDA, I2C_SCL);
  dht20.begin();
  if (LIGHT_PIN >= 0) pinMode(LIGHT_PIN, INPUT);
  if (TRIG_PIN >= 0)  pinMode(TRIG_PIN, OUTPUT);
  if (ECHO_PIN >= 0)  pinMode(ECHO_PIN, INPUT);

  float emaT = 0, emaH = 0;
  bool first = true;

  while (1)
  {
    int rc = dht20.read();
    float t = dht20.getTemperature(), h = dht20.getHumidity();
    bool bad = (rc != DHT20_OK) || isnan(t) || isnan(h) || t < -40 || t > 80 || h < 0 || h > 100;

    if (bad) {
      g_status = ST_SENSOR_ERR;
      Serial.printf("[SENSOR] DHT20 error (rc=%d)\n", rc);
    } else {
      if (first) { emaT = t; emaH = h; first = false; }
      else { emaT = EMA_ALPHA * t + (1 - EMA_ALPHA) * emaT; emaH = EMA_ALPHA * h + (1 - EMA_ALPHA) * emaH; }

      SensorPacket pkt;
      pkt.seq   = g_seq++;
      pkt.ts_ms = millis();
      pkt.temp  = emaT;
      pkt.hum   = emaH;
      pkt.light = (LIGHT_PIN >= 0) ? analogRead(LIGHT_PIN) : -1;
      pkt.dist  = readDistanceCm();

      esp_err_t e = esp_now_send(GW_MAC, (uint8_t *)&pkt, sizeof(pkt));
      Serial.printf("[TX] seq=%lu T=%.2f H=%.1f L=%.0f D=%.1f send=%s\n", (unsigned long)pkt.seq,
                    pkt.temp, pkt.hum, pkt.light, pkt.dist, e == ESP_OK ? "queued" : "ERR");

      // No ACK for 5 packets in a row: the gateway probably moved to another channel
      // (it follows the router when it switches AP -> STA). Scan 1..13 until an ACK arrives.
      if (g_failCount >= 5) { g_channel = g_channel % 13 + 1; setChannel(g_channel); g_failCount = 0; }
    }
    vTaskDelay(pdMS_TO_TICKS(SAMPLE_PERIOD_MS));
  }
}

// LAB3 Ex.1/3 style status LED: green OK, red = no ACK, yellow blinking = sensor error
static void neopixel_task(void *)
{
  Adafruit_NeoPixel strip(1, NEO_PIN, NEO_GRB + NEO_KHZ800);
  strip.begin(); strip.clear(); strip.show();
  bool blink = false;
  while (1)
  {
    switch (g_status) {
      case ST_OK:         strip.setPixelColor(0, strip.Color(0, 255, 0)); break;
      case ST_SEND_FAIL:  strip.setPixelColor(0, strip.Color(255, 0, 0)); break;
      case ST_SENSOR_ERR: blink = !blink; strip.setPixelColor(0, blink ? strip.Color(255, 255, 0) : 0); break;
      default:            strip.setPixelColor(0, strip.Color(0, 0, 255)); break;
    }
    strip.show();
    vTaskDelay(pdMS_TO_TICKS(300));
  }
}

void setup()
{
  Serial.begin(115200);
  espnowSetup();
  xTaskCreate(sensor_task,   "sensor", 4096, NULL, 2, NULL);
  xTaskCreate(neopixel_task, "neo",    2048, NULL, 1, NULL);
}

void loop() { vTaskDelay(pdMS_TO_TICKS(1000)); }
