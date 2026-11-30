#pragma once
#include <stdint.h>

// ---- Thresholds: temperature / humidity come from the LAB4 handout table ----
#define T1 30.0f
#define T2 35.0f
#define T3 40.0f
#define H_DRY    30.0f
#define H_HUMID  60.0f
#define H_DANGER 70.0f
#define HYST_T   0.5f    // degC
#define HYST_H   1.0f    // %RH (LAB4 Ex.3)

// ---- TODO calibrate on YOUR kit (values are raw ADC, not lux; check if high = bright or dark) ----
#define LIGHT_LOW   1000.0f
#define LIGHT_HIGH  3000.0f
// ---- presence (one distance sensor = presence in one zone, NOT people counting) ----
#define DIST_PRESENT_CM   100.0f
#define UNSTABLE_CHANGES  6          // state changes within 60 s
#define IDLE_LONG_MS      (10UL * 60UL * 1000UL)

// Called once per new packet by espnow_rx_task (the ONLY place levels change, so the Serial
// "level changed" lines appear once, not once per web request).
void updateLevels(float t, float h, float light, float dist, uint32_t now_ms);

// Read-only getters (any task): "normal|caution|warning|danger" and "dry|ok|humid|danger"
const char *tempLevelNow();
const char *humLevelNow();
