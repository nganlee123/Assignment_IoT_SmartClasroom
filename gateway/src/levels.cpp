#include "levels.h"
#include "global.h"
#include "shared_types.h"
#include "events.h"

static const char *TEMP_NAMES[4] = {"normal", "caution", "warning", "danger"};
static const char *HUM_NAMES[4]  = {"dry", "ok", "humid", "danger"};
static const char *LIGHT_NAMES[3] = {"ok", "dark", "bright"};
static int s_tempLvl = -1, s_humLvl = -1, s_lightLvl = 0;
static bool s_cold = false;

// Level index with hysteresis. th[] are the 3 rising thresholds. Going UP happens exactly at the
// threshold; going DOWN only after the value is `hy` below it (e.g. leave "humid" below 59 %).
static int stepLevel(int cur, float v, const float th[3], float hy)
{
  if (cur < 0) {                              // first sample: no hysteresis
    cur = 0;
    while (cur < 3 && v >= th[cur]) cur++;
    return cur;
  }
  while (cur < 3 && v >= th[cur]) cur++;
  while (cur > 0 && v < th[cur - 1] - hy) cur--;
  return cur;
}

const char *tempLevelNow()  { return s_tempLvl < 0 ? "normal" : TEMP_NAMES[s_tempLvl]; }
const char *humLevelNow()   { return s_humLvl  < 0 ? "ok"     : HUM_NAMES[s_humLvl]; }
const char *lightLevelNow() { return LIGHT_NAMES[s_lightLvl]; }

float lightPct(float raw, const Config &c)
{
  if (raw < 0) return -1;
  float span = c.light_bright_adc - c.light_dark_adc;      // sign = polarity of the module
  if (fabsf(span) < 1.0f) return -1;
  float p = (raw - c.light_dark_adc) / span * 100.0f;
  return p < 0 ? 0 : (p > 100 ? 100 : p);
}

// ---- room state from the distance sensor ----
static bool s_present = false;
static uint32_t s_changeTs[UNSTABLE_CHANGES];
static int s_changeN = 0;
static uint32_t s_lastActive = 0;
static bool s_roomInit = false;
static String s_roomPrev = "";

static void publishRoom(const char *room)
{
  if (s_roomPrev != room) {
    Serial.printf("[ROOM] %s -> %s\n", s_roomPrev.c_str(), room);
    if (s_roomPrev.length()) { char b[32]; snprintf(b, sizeof(b), "%s>%s", s_roomPrev.c_str(), room); eventLog("room", b); }
    s_roomPrev = room;
  }
  setRoom(room);
}

// distMin = the smallest echo of THIS packet's 2 s window: a person walking past is seen even though the
// 10-sample average would hide them. -1 = no valid echo, which is NOT the same as "far away" (a body that
// absorbs the sound gives no echo too), so it is treated as "no presence evidence", never as presence.
static void updateRoom(const Config &c, float distMin, uint8_t flags, uint32_t now)
{
  if (!(flags & FLAG_DIST)) { publishRoom("no_sensor"); return; }
  if (!s_roomInit) { s_lastActive = now; s_roomInit = true; }

  float thr = (c.dist_base_cm > 0) ? (c.dist_base_cm - c.dist_margin_cm) : c.dist_fixed_cm;
  bool present = (distMin >= 0 && distMin < thr);
  if (present != s_present) {
    s_present = present;
    if (s_changeN == UNSTABLE_CHANGES) {      // drop the oldest
      for (int i = 1; i < UNSTABLE_CHANGES; i++) s_changeTs[i - 1] = s_changeTs[i];
      s_changeN--;
    }
    s_changeTs[s_changeN++] = now;
  }
  if (present) s_lastActive = now;

  int recent = 0;
  for (int i = 0; i < s_changeN; i++) if (now - s_changeTs[i] <= UNSTABLE_WINDOW_MS) recent++;

  const char *room;
  if (recent >= UNSTABLE_CHANGES)                                   room = "unstable";
  else if (present)                                                 room = "active";
  else if (now - s_lastActive > (uint32_t)c.idle_min * 60000UL)     room = "idle_long";
  else                                                              room = "empty";
  publishRoom(room);
}

void updateLevels(const Config &c, float t, float h, float lightRaw, float distMin, uint8_t flags, uint32_t now_ms)
{
  const float tt[3] = {c.t_caution, c.t_warning, c.t_danger};
  const float hh[3] = {c.h_dry, c.h_humid, c.h_danger};

  int nt = stepLevel(s_tempLvl, t, tt, HYST_T);
  int nh = stepLevel(s_humLvl,  h,  hh, HYST_H);
  if (nt != s_tempLvl) {
    Serial.printf("[TEMP] level %s -> %s (%.1f C)\n", s_tempLvl < 0 ? "-" : TEMP_NAMES[s_tempLvl], TEMP_NAMES[nt], t);
    if (s_tempLvl >= 0) { char b[32]; snprintf(b, sizeof(b), "%s>%s", TEMP_NAMES[s_tempLvl], TEMP_NAMES[nt]); eventLog("temp", b); }
    s_tempLvl = nt;
  }
  if (nh != s_humLvl) {
    Serial.printf("[HUM] level %s -> %s (%.1f %%)\n", s_humLvl < 0 ? "-" : HUM_NAMES[s_humLvl], HUM_NAMES[nh], h);
    if (s_humLvl >= 0) { char b[32]; snprintf(b, sizeof(b), "%s>%s", HUM_NAMES[s_humLvl], HUM_NAMES[nh]); eventLog("hum", b); }
    s_humLvl = nh;
  }
  s_cold = s_cold ? (t < c.t_cold + HYST_T) : (t < c.t_cold);

  // light: only judged when the node says the sensor is wired
  int nl = 0;
  if ((flags & FLAG_LIGHT) && lightRaw >= 0) {
    float p = lightPct(lightRaw, c);
    if (p >= 0) {
      if (s_lightLvl == 1)      nl = (p < c.light_low_pct + HYST_L) ? 1 : 0;
      else if (s_lightLvl == 2) nl = (p > c.light_high_pct - HYST_L) ? 2 : 0;
      else                      nl = (p < c.light_low_pct) ? 1 : (p > c.light_high_pct ? 2 : 0);
    }
  }
  if (nl != s_lightLvl) {
    Serial.printf("[LIGHT] %s -> %s\n", LIGHT_NAMES[s_lightLvl], LIGHT_NAMES[nl]);
    char b[32]; snprintf(b, sizeof(b), "%s>%s", LIGHT_NAMES[s_lightLvl], LIGHT_NAMES[nl]); eventLog("light", b);
    s_lightLvl = nl;
  }

  // Environment (F03): good / attention / poor
  const char *env;
  if (s_tempLvl == 3 || s_humLvl == 3) env = "poor";
  else if (s_tempLvl >= 1 || s_cold || s_humLvl != 1 || s_lightLvl != 0) env = "attention";
  else env = "good";
  setEnv(env);
  static String envPrev = "";
  if (envPrev != env) {
    if (envPrev.length()) { char b[32]; snprintf(b, sizeof(b), "%s>%s", envPrev.c_str(), env); eventLog("env", b); }
    envPrev = env;
  }

  updateRoom(c, distMin, flags, now_ms);
}

void levelsNodeOffline()
{
  s_roomInit = false; s_present = false; s_changeN = 0;   // restart presence/idle timing when the node returns
  setEnv("unknown");
  publishRoom("node_offline");
}
