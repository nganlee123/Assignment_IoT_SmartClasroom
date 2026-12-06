// Gateway: LAB4 web server (AP -> STA -> AP) + ESP-NOW receiver + TinyML + CoreIOT + OTA.
#include <Arduino.h>
#include <Preferences.h>      // used by config/espnow/ota; listed here so PlatformIO's LDF finds the library
#include <Update.h>
#include "global.h"
#include "mainserver.h"
#include "shared_types.h"
#include "espnow_rx.h"
#include "config.h"
#include "tinyml.h"
#include "ota_guard.h"
#include "version.h"
#include "events.h"

void internet_task(void *pvParameters);   // internet_task.cpp

void setup()
{
  Serial.begin(115200);
  Serial.printf("\n[GW] %s %s\n", FW_TITLE, FW_VERSION);
  otaGuardBoot();                         // after a bad OTA: counts boots, may roll back to the previous image

  // 1) create every shared object BEFORE any task can touch it (a NULL handle = assert + reboot)
  xBinarySemaphoreInternet = xSemaphoreCreateBinary();
  xSensorMutex = xSemaphoreCreateMutex();
  qRx = xQueueCreate(12, sizeof(RxMsg));
  eventsInit();
  cfgInit();                              // thresholds / switches from NVS (needs its own mutex first)

  // 2) tasks. main_server needs a big stack: it handles uploads and builds JSON.
  xTaskCreate(main_server_task, "server",   8192, NULL, 2, NULL);
  xTaskCreate(espnow_rx_task,   "espnow",   6144, NULL, 3, NULL);
  xTaskCreate(internet_task,    "internet", 8192, NULL, 1, NULL);
  xTaskCreate(tiny_ml_task,     "tinyml",   8192, NULL, 1, NULL);
}

void loop()
{
  // A freshly flashed image is confirmed once it has run 60 s: otherwise 3 reboots roll it back.
  static bool confirmed = false;
  if (!confirmed && millis() > 60000) { otaGuardConfirm(); confirmed = true; }
  vTaskDelay(pdMS_TO_TICKS(1000));
}
