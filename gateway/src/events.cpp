#include "events.h"
#include "sensor_avg.h"
#include "config.h"
#include "levels.h"
#include <ArduinoJson.h>

#define EV_N 48

struct Ev { uint32_t id, ms; char type[8]; char detail[32]; float t, h, l, d; };
static Ev s_ring[EV_N];
static uint32_t s_nextId = 1;
static SemaphoreHandle_t s_mutex = NULL;

void eventsInit() { s_mutex = xSemaphoreCreateMutex(); }

void eventLog(const char *type, const char *detail)
{
  if (!s_mutex) return;
  float t = -1, h = -1, l = -1, d = -1;
  getAverage4(&t, &h, &l, &d);                       // before taking our own mutex
  float lp = lightPct(l, cfgGet());

  xSemaphoreTake(s_mutex, portMAX_DELAY);
  Ev &e = s_ring[(s_nextId - 1) % EV_N];
  e.id = s_nextId++; e.ms = millis();
  strlcpy(e.type, type, sizeof(e.type)); strlcpy(e.detail, detail, sizeof(e.detail));
  e.t = t; e.h = h; e.l = lp; e.d = d;
  xSemaphoreGive(s_mutex);
  Serial.printf("[EVT] %s: %s\n", type, detail);
}

String eventsJson()
{
  JsonDocument doc;
  doc["uptime_ms"] = millis();
  JsonArray arr = doc["events"].to<JsonArray>();
  if (s_mutex) {
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    uint32_t first = s_nextId > EV_N ? s_nextId - EV_N : 1;       // oldest id still in the ring
    for (uint32_t id = first; id < s_nextId; id++) {
      const Ev &e = s_ring[(id - 1) % EV_N];
      JsonObject o = arr.add<JsonObject>();
      o["id"] = e.id; o["ms"] = e.ms; o["type"] = e.type; o["detail"] = e.detail;
      o["t"] = serialized(String(e.t, 1)); o["h"] = serialized(String(e.h, 1));
      o["l"] = serialized(String(e.l, 0)); o["d"] = serialized(String(e.d, 1));
    }
    xSemaphoreGive(s_mutex);
  }
  String out; serializeJson(doc, out);
  return out;
}
