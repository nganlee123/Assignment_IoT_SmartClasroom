#include "config.h"
#include "sensor_avg.h"
#include "global.h"
#include <Preferences.h>

#define CFG_MAGIC 0xC1A55002u

static Config s_cfg;
static SemaphoreHandle_t s_mutex = NULL;
static volatile bool s_dirty = false;

static Config defaults()
{
  Config c = {};
  c.magic = CFG_MAGIC;
  c.t_cold = 22.0f; c.t_caution = 28.0f; c.t_warning = 30.0f; c.t_danger = 35.0f;
  c.h_dry = 40.0f;  c.h_humid = 70.0f;   c.h_danger = 85.0f;
  c.light_low_pct = 20.0f; c.light_high_pct = 90.0f;
  c.light_dark_adc = 0.0f; c.light_bright_adc = 4095.0f;
  c.dist_base_cm = 0.0f; c.dist_margin_cm = 20.0f; c.dist_fixed_cm = 100.0f;
  c.idle_min = 10;
  c.alerts_enabled = 1; c.auto_mode = 1;
  return c;
}

static bool consistent(const Config &c)
{
  if (!(c.t_caution < c.t_warning && c.t_warning < c.t_danger)) return false;
  if (!(c.h_dry < c.h_humid && c.h_humid < c.h_danger)) return false;
  if (!(c.light_low_pct < c.light_high_pct)) return false;
  if (fabsf(c.light_bright_adc - c.light_dark_adc) < 100.0f) return false;   // calibration points too close
  if (c.dist_base_cm > 0 && c.dist_base_cm - c.dist_margin_cm < 5.0f) return false;
  return true;
}

static void save(const Config &c)
{
  Preferences p; p.begin("classroom", false);
  p.putBytes("cfg", &c, sizeof(c));
  p.end();
}

void cfgInit()
{
  s_mutex = xSemaphoreCreateMutex();
  s_cfg = defaults();
  Preferences p; p.begin("classroom", true);
  Config c;
  if (p.getBytesLength("cfg") == sizeof(c) && p.getBytes("cfg", &c, sizeof(c)) == sizeof(c) &&
      c.magic == CFG_MAGIC && consistent(c))
    s_cfg = c;
  else
    Serial.println("[CFG] no valid saved configuration, using defaults");
  p.end();
}

Config cfgGet()
{
  xSemaphoreTake(s_mutex, portMAX_DELAY);
  Config c = s_cfg;
  xSemaphoreGive(s_mutex);
  return c;
}

static bool asBool(JsonVariantConst v, bool *out)
{
  if (v.is<bool>()) { *out = v.as<bool>(); return true; }
  if (v.is<int>())  { *out = v.as<int>() != 0; return true; }
  if (v.is<const char *>()) { const char *s = v.as<const char *>(); *out = (!strcmp(s, "true") || !strcmp(s, "1")); return true; }
  return false;
}

int cfgApply(JsonObjectConst j, bool persist)
{
  Config n = cfgGet();
  int cnt = 0; bool bad = false;

#define NUM(key, field, lo, hi) \
  if (!j[key].isNull()) { if (j[key].is<float>()) { float v = j[key].as<float>(); \
      if (v >= (lo) && v <= (hi)) { n.field = v; cnt++; } else bad = true; } else bad = true; }
#define BOOL(key, field) \
  if (!j[key].isNull()) { bool b; if (asBool(j[key], &b)) { n.field = b ? 1 : 0; cnt++; } else bad = true; }

  NUM("t_cold",         t_cold,          0, 40)
  NUM("t_caution",      t_caution,       10, 50)
  NUM("t_warning",      t_warning,       10, 60)
  NUM("t_danger",       t_danger,        10, 80)
  NUM("h_dry",          h_dry,           0, 100)
  NUM("h_humid",        h_humid,         0, 100)
  NUM("h_danger",       h_danger,        0, 100)
  NUM("light_low_pct",  light_low_pct,   0, 100)
  NUM("light_high_pct", light_high_pct,  0, 100)
  NUM("light_dark_adc", light_dark_adc,  0, 4095)
  NUM("light_bright_adc", light_bright_adc, 0, 4095)
  NUM("dist_base_cm",   dist_base_cm,    0, 400)
  NUM("dist_margin_cm", dist_margin_cm,  1, 200)
  NUM("dist_fixed_cm",  dist_fixed_cm,   5, 400)
  if (!j["idle_min"].isNull()) {
    if (j["idle_min"].is<int>() && j["idle_min"].as<int>() >= 1 && j["idle_min"].as<int>() <= 1440) { n.idle_min = j["idle_min"].as<int>(); cnt++; }
    else bad = true;
  }
  BOOL("alerts_enabled", alerts_enabled)
  BOOL("auto_mode",      auto_mode)
#undef NUM
#undef BOOL

  if (bad || !consistent(n)) { Serial.println("[CFG] rejected: value out of range or inconsistent"); return -1; }
  if (cnt == 0) return 0;

  xSemaphoreTake(s_mutex, portMAX_DELAY);
  s_cfg = n;
  xSemaphoreGive(s_mutex);
  if (persist) save(n);
  s_dirty = true;
  Serial.printf("[CFG] %d value(s) updated\n", cnt);
  return cnt;
}

void cfgToJson(const Config &c, JsonObject o)
{
  o["t_cold"] = c.t_cold;           o["t_caution"] = c.t_caution;
  o["t_warning"] = c.t_warning;     o["t_danger"] = c.t_danger;
  o["h_dry"] = c.h_dry;             o["h_humid"] = c.h_humid;       o["h_danger"] = c.h_danger;
  o["light_low_pct"] = c.light_low_pct;   o["light_high_pct"] = c.light_high_pct;
  o["light_dark_adc"] = c.light_dark_adc; o["light_bright_adc"] = c.light_bright_adc;
  o["dist_base_cm"] = c.dist_base_cm;     o["dist_margin_cm"] = c.dist_margin_cm;
  o["dist_fixed_cm"] = c.dist_fixed_cm;   o["idle_min"] = c.idle_min;
  o["alerts_enabled"] = (bool)c.alerts_enabled;
  o["auto_mode"] = (bool)c.auto_mode;
}

void cfgReset()
{
  Config d = defaults();
  xSemaphoreTake(s_mutex, portMAX_DELAY);
  s_cfg = d;
  xSemaphoreGive(s_mutex);
  save(d);
  s_dirty = true;
}

bool cfgConsumeDirty()
{
  bool d = s_dirty;
  s_dirty = false;
  return d;
}

bool cfgCalibLight(bool bright)
{
  float t, h, l, d;
  if (!getAverage4(&t, &h, &l, &d) || l < 0) return false;
  JsonDocument doc;
  doc[bright ? "light_bright_adc" : "light_dark_adc"] = l;
  return cfgApply(doc.as<JsonObjectConst>()) > 0;
}

bool cfgResetLightCalib()
{
  JsonDocument doc;
  doc["light_dark_adc"] = 0; doc["light_bright_adc"] = 4095;
  return cfgApply(doc.as<JsonObjectConst>()) > 0;
}

bool cfgCalibDistance()
{
  float t, h, l, d;
  if (!getAverage4(&t, &h, &l, &d) || d < 0) return false;
  JsonDocument doc;
  doc["dist_base_cm"] = d;
  return cfgApply(doc.as<JsonObjectConst>()) > 0;
}
