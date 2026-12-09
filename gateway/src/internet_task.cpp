// CoreIOT (ThingsBoard API) over MQTT. This task is the ONLY owner of the MQTT client (LAB4 Ex.5).
//  - blocks on xBinarySemaphoreInternet (0 % CPU while waiting)
//  - leaves the inner loop and goes back to waiting when isWifiConnected becomes false (BOOT pressed)
//  - reconnects to the broker with exponential back-off when the broker is lost but Wi-Fi is fine
//  - telemetry every 10 s; shared attributes (thresholds, fw_*) and RPC from CoreIOT; OTA (T14)
#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include "global.h"
#include "sensor_avg.h"
#include "levels.h"
#include "config.h"
#include "ota.h"
#include "version.h"
#include "mainserver.h"
#include "espnow_rx.h"
#include "secrets_include.h"          // copy secrets.h.example -> secrets.h (git-ignored)

#define TELEMETRY_PERIOD_MS 10000
#define TOPIC_TELEMETRY   "v1/devices/me/telemetry"
#define TOPIC_ATTRIBUTES  "v1/devices/me/attributes"
#define TOPIC_ATTR_REQ    "v1/devices/me/attributes/request/1"
#define TOPIC_ATTR_RESP   "v1/devices/me/attributes/response/+"
#define TOPIC_RPC_REQ     "v1/devices/me/rpc/request/+"
#define TOPIC_FW_RESP     "v2/fw/response/+/chunk/+"
// Shared attributes the gateway wants from CoreIOT on every connect (thresholds + firmware package)
#define ATTR_KEYS "fw_title,fw_version,fw_size,fw_checksum,fw_checksum_algorithm," \
  "t_cold,t_caution,t_warning,t_danger,h_dry,h_humid,h_danger,light_low_pct,light_high_pct," \
  "light_dark_adc,light_bright_adc,dist_base_cm,dist_margin_cm,dist_fixed_cm,idle_min,alerts_enabled,auto_mode"

static WiFiClient   s_net;
static PubSubClient s_mqtt(s_net);

static bool asBool(JsonVariantConst v)
{
  if (v.is<bool>()) return v.as<bool>();
  if (v.is<const char *>()) return !strcmp(v.as<const char *>(), "true") || !strcmp(v.as<const char *>(), "1");
  return v.as<int>() != 0;
}

static void respond(const String &reqId, const String &body)
{
  s_mqtt.publish(("v1/devices/me/rpc/response/" + reqId).c_str(), body.c_str());
}

// Server-side RPC. Examples:
//   {"method":"setAlerts","params":true}        {"method":"setAutoMode","params":false}
//   {"method":"setConfig","params":{"t_warning":31,"h_dry":35}}   {"method":"getConfig"}
//   {"method":"getLedStatus"}                                  (reads both LEDs)
//   {"method":"setLed","params":{"led":1,"state":true}}           (manual mode only)
//   {"method":"calibrate","params":"dark|bright|distance"}
//   {"method":"nodeSetPeriod","params":5000}    {"method":"nodeReboot"}    {"method":"reboot"}
static void handleRpc(const String &topic, const byte *payload, unsigned len)
{
  String reqId = topic.substring(topic.lastIndexOf('/') + 1);
  JsonDocument doc;
  if (deserializeJson(doc, payload, len)) { respond(reqId, "{\"error\":\"bad json\"}"); return; }
  const char *method = doc["method"] | "";
  JsonVariantConst params = doc["params"];
  Serial.printf("[MQTT] RPC %s\n", method);

  String out = "{\"ok\":true}";
  if (!strcmp(method, "setAlerts") || !strcmp(method, "setAutoMode")) {
    JsonDocument p;
    p[!strcmp(method, "setAlerts") ? "alerts_enabled" : "auto_mode"] = asBool(params);
    cfgApply(p.as<JsonObjectConst>());
    Config c = cfgGet();
    out = (!strcmp(method, "setAlerts") ? c.alerts_enabled : c.auto_mode) ? "true" : "false";
  } else if (!strcmp(method, "setConfig")) {
    int n = params.is<JsonObjectConst>() ? cfgApply(params.as<JsonObjectConst>()) : -1;
    out = n < 0 ? "{\"ok\":false,\"error\":\"rejected\"}" : "{\"ok\":true,\"applied\":" + String(n) + "}";
  } else if (!strcmp(method, "getConfig")) {
    JsonDocument r; cfgToJson(cfgGet(), r.to<JsonObject>());
    out = ""; serializeJson(r, out);
  } else if (!strcmp(method, "getLedStatus")) {
    JsonDocument status;
    status["led1"] = getLedStatus(1);
    status["led2"] = getLedStatus(2);
    status["led2_available"] = led2Available();
    out = "";
    serializeJson(status, out);
  } else if (!strcmp(method, "setLed")) {
    int led = params["led"] | 0;
    if (setLedManual(led, asBool(params["state"]))) {
      if (led == 2) out = "{\"ok\":true,\"pending\":true}";
    } else {
      const char *error = led != 1 && led != 2 ? "invalid led id"
                        : cfgGet().auto_mode ? "auto mode is on" : "sensor node unavailable";
      JsonDocument reply;
      reply["ok"] = false;
      reply["error"] = error;
      out = "";
      serializeJson(reply, out);
    }
  } else if (!strcmp(method, "calibrate")) {
    const char *w = params.is<const char *>() ? params.as<const char *>() : "";
    bool ok = !strcmp(w, "dark") ? cfgCalibLight(false) : !strcmp(w, "bright") ? cfgCalibLight(true)
            : !strcmp(w, "distance") ? cfgCalibDistance() : !strcmp(w, "reset_light") ? cfgResetLightCalib() : false;
    out = ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"no valid reading\"}";
  } else if (!strcmp(method, "nodeSetPeriod")) {
    out = nodeSendCmd(CMD_SET_PERIOD, params.as<uint32_t>()) ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"node unknown\"}";
  } else if (!strcmp(method, "nodeReboot")) {
    out = nodeSendCmd(CMD_REBOOT, 0) ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"node unknown\"}";
  } else if (!strcmp(method, "reboot")) {
    respond(reqId, out); s_mqtt.loop(); delay(300); ESP.restart();
  } else {
    out = "{\"ok\":false,\"error\":\"unknown method\"}";
  }
  respond(reqId, out);
}

static void handleAttributes(const byte *payload, unsigned len)
{
  JsonDocument doc;
  if (deserializeJson(doc, payload, len)) return;
  // attribute push = flat object; response to our request = {"shared":{...}}
  JsonObjectConst o = doc["shared"].is<JsonObjectConst>() ? doc["shared"].as<JsonObjectConst>() : doc.as<JsonObjectConst>();
  cfgApply(o);                                // unknown keys (fw_*) are ignored by cfgApply
  otaOnAttributes(o);
}

static void onMessage(char *topic, byte *payload, unsigned len)
{
  String t(topic);
  if (t.startsWith("v2/fw/response/")) {
    int p = t.lastIndexOf("/chunk/");
    if (p > 0) otaOnChunk(t.substring(p + 7).toInt(), payload, len);
  } else if (t.startsWith("v1/devices/me/rpc/request/")) {
    handleRpc(t, payload, len);
  } else if (t.startsWith(TOPIC_ATTRIBUTES)) {
    handleAttributes(payload, len);
  }
}

static float r2(float v) { return roundf(v * 100.0f) / 100.0f; }

static bool publishTelemetry(const char *alert)
{
  Config c = cfgGet();
  SnapshotShared s = getSharedSnapshot();
  JsonDocument d;
  d["node_online"] = s.nodeOnline;
  d["alerts_enabled"] = (bool)c.alerts_enabled;   // RuleChain filters check this so the toggle also mutes the rules
  d["auto_mode"] = (bool)c.auto_mode;
  d["room"] = s.room; d["env"] = s.env; d["ai"] = s.ai;
  d["fw_version"] = FW_VERSION;
  d["rssi"] = WiFi.RSSI();                         // gateway <-> router
  uint32_t total = g_rxCount + g_lostCount;
  d["loss_pct"] = total ? r2(100.0f * g_lostCount / total) : 0;
  if (g_linkRssi) d["link_rssi"] = (int)g_linkRssi;   // node <-> gateway (ESP-NOW)
  if (g_nodeFw) d["node_fw"] = g_nodeFw;

  float t, h, l, dist;
  // Only fresh data is published: when the node is offline the sensor keys are simply absent
  // (CoreIOT then shows the device's last value with an old timestamp, and node_online = false).
  if (s.nodeOnline && getAverage4(&t, &h, &l, &dist)) {
    d["temperature"] = r2(t); d["humidity"] = r2(h);
    if (l >= 0) { d["light"] = (int)l; d["light_pct"] = r2(lightPct(l, c)); }   // absent when the sensor is not wired
    if (dist >= 0) d["distance"] = r2(dist);
    d["temp_level"] = tempLevelNow(); d["hum_level"] = humLevelNow(); d["light_level"] = lightLevelNow();
  }
  if (alert) d["alert"] = alert;

  char buf[768];
  if (measureJson(d) >= sizeof(buf)) { Serial.println("[MQTT] telemetry too long, skipped"); return false; }
  serializeJson(d, buf, sizeof(buf));
  bool ok = s_mqtt.publish(TOPIC_TELEMETRY, buf);
  Serial.printf("[MQTT] %s %s\n", ok ? "sent" : "FAILED", buf);
  return ok;
}

// Effective configuration as client attributes, so CoreIOT also sees values changed on the web page.
static void publishConfigAttributes()
{
  JsonDocument d; cfgToJson(cfgGet(), d.to<JsonObject>());
  char buf[640]; serializeJson(d, buf, sizeof(buf));
  s_mqtt.publish(TOPIC_ATTRIBUTES, buf);
}

static void publishLedAttributes(int &lastState)
{
  const bool led1 = getLedStatus(1);
  const bool led2 = getLedStatus(2);
  const bool available = led2Available();
  const int state = led1 | (led2 << 1) | (available << 2);
  if (state == lastState) return;

  JsonDocument attrs;
  attrs["led1"] = led1;
  attrs["led2"] = led2;
  attrs["led2_available"] = available;
  char buf[96];
  serializeJson(attrs, buf, sizeof(buf));
  if (s_mqtt.publish(TOPIC_ATTRIBUTES, buf)) lastState = state;
}

void internet_task(void *)
{
  s_mqtt.setServer(COREIOT_HOST, COREIOT_PORT);
  s_mqtt.setCallback(onMessage);
  s_mqtt.setBufferSize(OTA_MQTT_CHUNK + 512);       // a firmware chunk (4 KB) + topic must fit
  s_mqtt.setSocketTimeout(5);

  while (1)
  {
    xSemaphoreTake(xBinarySemaphoreInternet, portMAX_DELAY);     // 0 % CPU while blocked
    Serial.println("[NET] Internet ready");

    uint32_t backoff = 1000, lastSend = 0;
    int lastLedState = -1;
    String prevTemp = tempLevelNow(), prevHum = humLevelNow();   // alert only on the TRANSITION to danger

    while (isWifiConnected)
    {
      if (WiFi.status() != WL_CONNECTED) {         // router lost: Wi-Fi auto-reconnects, wait for it
        setCloud(false);
        if (s_mqtt.connected()) s_mqtt.disconnect();
        vTaskDelay(pdMS_TO_TICKS(1000));
        continue;
      }
      if (!s_mqtt.connected())
      {
        setCloud(false);
        // username = device access token, password empty (ThingsBoard convention)
        if (s_mqtt.connect(COREIOT_CLIENT_ID, COREIOT_TOKEN, NULL)) {
          s_mqtt.subscribe(TOPIC_RPC_REQ);
          s_mqtt.subscribe(TOPIC_ATTRIBUTES);
          s_mqtt.subscribe(TOPIC_ATTR_RESP);
          s_mqtt.subscribe(TOPIC_FW_RESP);
          s_mqtt.publish(TOPIC_ATTR_REQ, "{\"sharedKeys\":\"" ATTR_KEYS "\"}");
          otaOnConnected(s_mqtt);
          publishConfigAttributes();
          lastLedState = -1;                       // publish even if unchanged after reconnect
          setCloud(true);
          backoff = 1000; lastSend = 0;
          Serial.println("[MQTT] connected");
        } else {
          Serial.printf("[MQTT] connect failed rc=%d, retry in %lu ms\n", s_mqtt.state(), (unsigned long)backoff);
          vTaskDelay(pdMS_TO_TICKS(backoff));
          backoff = min<uint32_t>(backoff * 2, 30000);
          continue;
        }
      }
      s_mqtt.loop();

      if (otaPending()) otaRun(s_mqtt);            // blocking download; reboots on success
      if (cfgConsumeDirty()) publishConfigAttributes();
      publishLedAttributes(lastLedState);

      if (millis() - lastSend >= TELEMETRY_PERIOD_MS)
      {
        lastSend = millis();
        Config c = cfgGet();
        const char *alert = NULL;
        String nt = tempLevelNow(), nh = humLevelNow();
        if (c.alerts_enabled && nodeOnline()) {
          if (nt == "danger" && prevTemp != "danger") alert = "temp_danger";
          else if (nh == "danger" && prevHum != "danger") alert = "hum_danger";
        }
        bool ok = publishTelemetry(alert);
        // keep the old level when an alert was due but could not be sent: it is retried next period
        if (ok || !alert) { prevTemp = nt; prevHum = nh; }
      }
      vTaskDelay(pdMS_TO_TICKS(100));
    }

    // Wi-Fi lost / BOOT pressed: stop cleanly, then wait for the next semaphore
    s_mqtt.disconnect();
    setCloud(false);
    Serial.println("[NET] Wi-Fi gone, MQTT stopped");
  }
}
