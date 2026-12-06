#pragma once
#include <Arduino.h>
#include "shared_types.h"

// What the ESP-NOW callback hands to espnow_rx_task (the callback itself never blocks or parses).
struct RxMsg { uint8_t mac[6]; uint8_t len; uint8_t data[ESPNOW_MAX_MSG]; };

void espnow_rx_task(void *pvParameters);
void espnowReinit();                    // must be called after EVERY WiFi.mode() change (AP <-> STA)

// Gateway -> node
bool nodeKnown();
bool nodeSendCmd(uint8_t cmd, uint32_t arg);

// Firmware relay to the node (stop-and-wait over ESP-NOW, T14 node side). Call in this order from one task.
bool nodeOtaBegin(uint32_t size);
bool nodeOtaWrite(const uint8_t *data, size_t len);
bool nodeOtaEnd();                      // sends the CRC32 of everything written; true = node verified + will reboot
