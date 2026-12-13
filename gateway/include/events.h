#pragma once
// Event log kept on the gateway (N06 "detect + record"): the dashboard no longer has to be open to
// catch events. Ring buffer of the last 48 events in RAM, served as JSON at GET /events.
// Each event carries the sensor averages at that moment. The gateway has no RTC, so events carry the
// uptime in ms; the dashboard converts it to wall-clock time.
#include <Arduino.h>

void eventsInit();                                     // once in setup()
void eventLog(const char *type, const char *detail);   // type: temp|hum|light|env|room|ai|node|pair  (never call with xSensorMutex held)
String eventsJson();                                   // {"uptime_ms":..,"events":[{"id","ms","type","detail","t","h","l","d"}...]}
