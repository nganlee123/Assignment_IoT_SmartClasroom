// CoreIOT (ThingsBoard API) over MQTT. This task is the ONLY owner of the MQTT client (LAB4 Ex.5).
//  - blocks on xBinarySemaphoreInternet (0 % CPU while waiting)
//  - leaves the inner loop and goes back to waiting when isWifiConnected becomes false (BOOT pressed)
//  - reconnects to the broker with exponential back-off when the broker is lost but Wi-Fi is fine
#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include "global.h"
#include "sensor_avg.h"
#include "levels.h"
#include "secrets.h"          // copy secrets.h.example -> secrets.h (git-ignored)

#define TELEMETRY_PERIOD_MS 10000
#define TOPIC_TELEMETRY "v1/devices/me/telemetry"
#define TOPIC_RPC_REQ   "v1/devices/me/rpc/request/+"

static WiFiClient   s_net;
static PubSubClient s_mqtt(s_net);
static volatile bool s_alertsEnabled = true;     // switched from a CoreIOT RPC (F06/T07 control)

// Server-side RPC, e.g. {"method":"setAlerts","params":true}. Minimal parsing on purpose.
static void onRpc(char *topic, byte *payload, unsigned int len)
{
  String body; for (unsigned i = 0; i < len; i++) body += (char)payload[i];
  String t(topic);
  String reqId = t.substring(t.lastIndexOf('/') + 1);
  if (body.indexOf("setAlerts") >= 0) s_alertsEnabled = body.indexOf("true") >= 0;
  s_mqtt.publish(("v1/devices/me/rpc/response/" + reqId).c_str(), s_alertsEnabled ? "true" : "false");
  Serial.printf("[MQTT] RPC %s\n", body.c_str());
}

static void publishTelemetry(const char *alert)
{
  float t, h, l, d;
  if (!getAverage4(&t, &h, &l, &d)) return;          // nothing received from the sensor node yet
  SnapshotShared s = getSharedSnapshot();
  char buf[320];
  int n = snprintf(buf, sizeof(buf),
    "{\"temperature\":%.2f,\"humidity\":%.2f,\"light\":%.0f,\"distance\":%.1f,"
    "\"temp_level\":\"%s\",\"hum_level\":\"%s\",\"room\":\"%s\",\"env\":\"%s\",\"ai\":\"%s\",\"rssi\":%d",
    t, h, l, d, tempLevelNow(), humLevelNow(), s.room.c_str(), s.env.c_str(), s.ai.c_str(), WiFi.RSSI());
  if (alert) n += snprintf(buf + n, sizeof(buf) - n, ",\"alert\":\"%s\"", alert);
  snprintf(buf + n, sizeof(buf) - n, "}");
  bool ok = s_mqtt.publish(TOPIC_TELEMETRY, buf);
  Serial.printf("[MQTT] %s %s\n", ok ? "sent" : "FAILED", buf);
}

void internet_task(void *)
{
  s_mqtt.setServer(COREIOT_HOST, COREIOT_PORT);
  s_mqtt.setCallback(onRpc);
  s_mqtt.setBufferSize(512);

  while (1)
  {
    xSemaphoreTake(xBinarySemaphoreInternet, portMAX_DELAY);     // 0 % CPU while blocked
    Serial.println("[NET] Internet ready");

    uint32_t backoff = 1000, lastSend = 0;
    String prevTemp = tempLevelNow(), prevHum = humLevelNow();   // alert only on the TRANSITION to danger

    while (isWifiConnected)
    {
      if (!s_mqtt.connected())
      {
        setCloud(false);
        // username = device access token, password empty (ThingsBoard convention)
        if (s_mqtt.connect(COREIOT_CLIENT_ID, COREIOT_TOKEN, NULL)) {
          s_mqtt.subscribe(TOPIC_RPC_REQ);
          setCloud(true);
          backoff = 1000;
          Serial.println("[MQTT] connected");
        } else {
          Serial.printf("[MQTT] connect failed rc=%d, retry in %lu ms\n", s_mqtt.state(), (unsigned long)backoff);
          vTaskDelay(pdMS_TO_TICKS(backoff));
          backoff = min<uint32_t>(backoff * 2, 30000);
          continue;
        }
      }
      s_mqtt.loop();

      if (millis() - lastSend >= TELEMETRY_PERIOD_MS)
      {
        lastSend = millis();
        const char *alert = NULL;
        String nt = tempLevelNow(), nh = humLevelNow();
        if (s_alertsEnabled) {
          if (nt == "danger" && prevTemp != "danger") alert = "temp_danger";
          else if (nh == "danger" && prevHum != "danger") alert = "hum_danger";
        }
        prevTemp = nt; prevHum = nh;
        publishTelemetry(alert);
      }
      vTaskDelay(pdMS_TO_TICKS(100));
    }

    // Wi-Fi lost / BOOT pressed: stop cleanly, then wait for the next semaphore
    s_mqtt.disconnect();
    setCloud(false);
    Serial.println("[NET] Wi-Fi gone, MQTT stopped");
  }
}
