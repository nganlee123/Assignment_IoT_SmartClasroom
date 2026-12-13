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
// Router credentials from /settings (LAB4); also stored in NVS after a successful connection
extern String wifi_ssid;
extern String wifi_password;

extern volatile bool isWifiConnected;
extern SemaphoreHandle_t xBinarySemaphoreInternet;   // "Internet ready"
extern SemaphoreHandle_t xSensorMutex;               // protects ring buffers + shared state
extern QueueHandle_t     qRx;                        // RxMsg from the ESP-NOW callback (espnow_rx.h)

// ---- link to the sensor node (written by espnow_rx_task) ----
#define NODE_TIMEOUT_MS 10000UL                      // 5 missed packets = node offline
extern volatile uint32_t g_lastRxMs;                 // millis() of the last accepted packet, 0 = never
extern volatile uint32_t g_rxCount, g_lostCount;     // accepted / missed (by sequence gaps) packets
extern volatile int8_t   g_linkRssi;                 // dBm of the last frame from the node, 0 = unknown
extern volatile uint8_t  g_nodeFlags;                // SensorFlags reported by the node
extern volatile uint16_t g_nodeFw;                   // node firmware version (100 = 1.0.0)
extern volatile bool     g_nodeOtaBusy;              // firmware relay to the node in progress
bool nodeOnline();

// State shown on the web page / sent to CoreIOT. Always read it through the snapshot.
struct SnapshotShared {
  float light, dist;
  String room, env, ai;
  bool cloud;
  bool nodeOnline;
  uint8_t nodeFlags;
};
SnapshotShared getSharedSnapshot();   // NOTE: never call while already holding xSensorMutex
void setRoom(const char *s);
void setEnv(const char *s);
void setAi(const char *s);
void setCloud(bool on);

#endif
