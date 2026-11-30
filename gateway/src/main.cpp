// Gateway: LAB4 web server (AP -> STA -> AP) + ESP-NOW receiver + TinyML + CoreIOT.
#include <Arduino.h>
#include "global.h"
#include "mainserver.h"
#include "shared_types.h"
#include "tinyml.h"

void internet_task(void *pvParameters);   // internet_task.cpp
void espnow_rx_task(void *pvParameters);  // espnow_rx.cpp

void setup()
{
  Serial.begin(115200);

  // 1) create every shared object BEFORE any task can touch it (a NULL handle = assert + reboot)
  xBinarySemaphoreInternet = xSemaphoreCreateBinary();
  xSensorMutex = xSemaphoreCreateMutex();
  qSensor = xQueueCreate(10, sizeof(SensorPacket));

  // 2) tasks. main_server needs a big stack: it builds large String pages.
  xTaskCreate(main_server_task, "server",   8192, NULL, 2, NULL);
  xTaskCreate(espnow_rx_task,   "espnow",   4096, NULL, 3, NULL);
  xTaskCreate(internet_task,    "internet", 6144, NULL, 1, NULL);
  xTaskCreate(tiny_ml_task,     "tinyml",   8192, NULL, 1, NULL);
}

void loop() { vTaskDelay(pdMS_TO_TICKS(1000)); }
