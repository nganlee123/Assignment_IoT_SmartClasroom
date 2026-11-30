#ifndef __GLOBAL_H__
#define __GLOBAL_H__
#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/queue.h>

// Moving averages of the last 10 samples (written by addSample() under xSensorMutex).
// Kept under the LAB names so tinyml.cpp keeps working.
extern float glob_temperature;
extern float glob_humidity;
extern float glob_light;      // raw ADC average, -1 if no sensor
extern float glob_dist;       // cm average, -1 if no echo / no sensor

// AP credentials of the gateway itself (LAB4)
extern String ssid;
extern String password;
// Router credentials from /settings (LAB4)
extern String wifi_ssid;
extern String wifi_password;

extern bool isWifiConnected;
extern SemaphoreHandle_t xBinarySemaphoreInternet;   // "Internet ready"
extern SemaphoreHandle_t xSensorMutex;               // protects ring buffers + shared state
extern QueueHandle_t     qSensor;                    // SensorPacket from the ESP-NOW callback

// State shown on the web page / sent to CoreIOT. Always read it through the snapshot.
struct SnapshotShared {
  float light, dist;
  String room, env, ai;
  bool cloud;
};
SnapshotShared getSharedSnapshot();
void setRoom(const char *s);
void setEnv(const char *s);
void setAi(const char *s);
void setCloud(bool on);

#endif
