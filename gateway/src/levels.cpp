#include "levels.h"
#include "global.h"

static const char *TEMP_NAMES[4] = {"normal", "caution", "warning", "danger"};
static const char *HUM_NAMES[4]  = {"dry", "ok", "humid", "danger"};
static int s_tempLvl = -1, s_humLvl = -1;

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

const char *tempLevelNow() { return s_tempLvl < 0 ? "normal" : TEMP_NAMES[s_tempLvl]; }
const char *humLevelNow()  { return s_humLvl  < 0 ? "ok"     : HUM_NAMES[s_humLvl]; }

static const char *lightLevel(float l)
{
  if (l < 0) return "ok";                     // sensor not wired: do not penalise the room
  if (l < LIGHT_LOW) return "dark";
  if (l > LIGHT_HIGH) return "bright";
  return "ok";
}

// ---- room state from the distance sensor ----
static bool s_present = false;
static uint32_t s_changeTs[UNSTABLE_CHANGES];
static int s_changeN = 0;
static uint32_t s_lastActive = 0;
static String s_roomPrev = "";

static void updateRoom(float dist, uint32_t now)
{
  bool present = (dist >= 0 && dist < DIST_PRESENT_CM);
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
  for (int i = 0; i < s_changeN; i++) if (now - s_changeTs[i] <= 60000UL) recent++;

  const char *room;
  if (recent >= UNSTABLE_CHANGES)          room = "unstable";
  else if (present)                        room = "active";
  else if (now - s_lastActive > IDLE_LONG_MS) room = "idle_long";
  else                                     room = "empty";

  if (s_roomPrev != room) { Serial.printf("[ROOM] %s -> %s\n", s_roomPrev.c_str(), room); s_roomPrev = room; }
  setRoom(room);
}

void updateLevels(float t, float h, float light, float dist, uint32_t now_ms)
{
  const float tt[3] = {T1, T2, T3};
  const float hh[3] = {H_DRY, H_HUMID, H_DANGER};

  int nt = stepLevel(s_tempLvl, t, tt, HYST_T);
  int nh = stepLevel(s_humLvl,  h,  hh, HYST_H);
  if (nt != s_tempLvl) {
    Serial.printf("[TEMP] level %s -> %s (%.1f C)\n", s_tempLvl < 0 ? "-" : TEMP_NAMES[s_tempLvl], TEMP_NAMES[nt], t);
    s_tempLvl = nt;
  }
  if (nh != s_humLvl) {
    Serial.printf("[HUM] level %s -> %s (%.1f %%)\n", s_humLvl < 0 ? "-" : HUM_NAMES[s_humLvl], HUM_NAMES[nh], h);
    s_humLvl = nh;
  }

  const char *env;
  if (s_tempLvl == 3 || s_humLvl == 3) env = "poor";
  else if (s_tempLvl >= 1 || s_humLvl != 1 || strcmp(lightLevel(light), "ok") != 0) env = "attention";
  else env = "good";
  setEnv(env);

  updateRoom(dist, now_ms);
}
