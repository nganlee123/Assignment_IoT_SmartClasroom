#pragma once
// Runtime configuration: thresholds, calibration and switches.
// One source of truth for the web page, the CoreIOT shared attributes / RPC and the levels logic.
// Persisted in NVS (survives reboot). Defaults follow the project specification (F03/F04).
#include <Arduino.h>
#include <ArduinoJson.h>

struct Config {
  uint32_t magic;
  // temperature (degC): normal < t_caution <= caution < t_warning <= warning < t_danger <= danger
  float t_cold;          // below this the room is "too cold" (environment: attention)
  float t_caution;       // spec: good range is 22..28 degC
  float t_warning;       // spec F04: alert when temperature > 30
  float t_danger;        // environment "poor" + firmware alert "temp_danger"
  // humidity (%RH): dry < h_dry <= ok < h_humid <= humid < h_danger <= danger
  float h_dry;           // spec: good range is 40..70 %
  float h_humid;
  float h_danger;
  // light as 0..100 % of the calibrated range (photoresistor module: no lux)
  float light_low_pct;   // below: "dark"   (spec F04: "thieu sang")
  float light_high_pct;  // above: "bright"
  float light_dark_adc;  // raw ADC measured with the sensor covered     (calibration)
  float light_bright_adc;// raw ADC measured under normal/bright light   (calibration)
  // presence from the ultrasonic sensor
  float dist_base_cm;    // empty-room distance (0 = not calibrated -> use dist_fixed_cm)
  float dist_margin_cm;  // present when distance < base - margin
  float dist_fixed_cm;   // fallback threshold when not calibrated
  uint16_t idle_min;     // minutes without presence before the room is "idle_long"
  uint8_t alerts_enabled;
  uint8_t auto_mode;     // 1: LEDs follow room/environment state, 0: LEDs are manual
};

void   cfgInit();                                    // call once in setup(), before any task
Config cfgGet();                                     // thread-safe snapshot
// Applies the keys present in `j` (unknown keys ignored). Returns the number of keys applied,
// or -1 if a value is out of range / the combination is inconsistent (nothing is changed then).
int    cfgApply(JsonObjectConst j, bool persist = true);
void   cfgToJson(const Config &c, JsonObject out);
void   cfgReset();
bool   cfgConsumeDirty();                            // true once after every change (publish to CoreIOT)

// Calibration helpers (use the current 10-sample averages). Return false when no valid reading exists.
bool   cfgCalibLight(bool bright);
bool   cfgCalibDistance();
bool   cfgResetLightCalib();            // back to the factory range 0..4095 (higher ADC = brighter)
