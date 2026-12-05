#ifndef ___MAIN_SERVER__
#define ___MAIN_SERVER__
#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include "global.h"

#define LED1_PIN 48
#define LED2_PIN 41
#define BOOT_PIN 0

void startAP();
void setupServer();
void connectToWiFi();

// Manual LED control (web / CoreIOT RPC). Returns false while auto mode owns the LEDs.
bool setLedManual(int id, bool on);

void main_server_task(void *pvParameters);

#endif
