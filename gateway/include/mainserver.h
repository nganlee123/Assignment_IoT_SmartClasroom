#ifndef ___MAIN_SERVER__
#define ___MAIN_SERVER__
#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include "global.h"

#define LED1_PIN 48
#define BOOT_PIN 0

void startAP();
void setupServer();
void connectToWiFi();

// Manual LED control (web / CoreIOT RPC). LED2 is requested here and confirmed by the node.
bool setLedManual(int id, bool on);
bool getLedStatus(int id);
bool led2Available();

void main_server_task(void *pvParameters);

#endif
