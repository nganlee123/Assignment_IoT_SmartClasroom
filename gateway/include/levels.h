#pragma once
#include <stdint.h>
#include "config.h"

// Thresholds are NOT compile-time constants any more: they live in Config (config.h), editable from the
// web page, CoreIOT shared attributes or RPC, and stored in NVS. Only the hysteresis and the
// "unstable room" parameters stay here.
#define HYST_T   0.5f    // degC
#define HYST_H   1.0f    // %RH (LAB4 Ex.3)
#define HYST_L   3.0f    // % of the light range
#define UNSTABLE_CHANGES    6          // presence flips within UNSTABLE_WINDOW_MS = "unstable"
#define UNSTABLE_WINDOW_MS  60000UL

// Called once per accepted packet by espnow_rx_task (the ONLY place levels change, so the Serial
// "level changed" lines appear once, not once per web request).
//   lightRaw : averaged raw ADC (-1 if no sensor)      distMin : this packet's smallest echo (-1 = none)
//   flags    : SensorFlags of the node
void updateLevels(const Config &c, float t, float h, float lightRaw, float distMin, uint8_t flags, uint32_t now_ms);
void levelsNodeOffline();                               // node timed out: environment/room become unknown

// Read-only getters (any task)
const char *tempLevelNow();    // normal | caution | warning | danger
const char *humLevelNow();     // dry | ok | humid | danger
const char *lightLevelNow();   // ok | dark | bright
// 0..100 % of the calibrated range (works for either polarity: whichever of dark/bright ADC is larger).
// Returns -1 when raw < 0 (sensor not wired).
float lightPct(float raw, const Config &c);
