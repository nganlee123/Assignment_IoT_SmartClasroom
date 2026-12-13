// ESP-NOW callback signatures changed between Arduino-ESP32 cores. These helpers make the same
// source build on core 2.x (IDF 4.4) and core 3.x (IDF 5.x) without guessing version numbers:
//  * send callback: the first parameter type is taken from esp_now_send_cb_t itself;
//  * receive callback: core >= 3.0 passes esp_now_recv_info_t*, core 2.x passes the source MAC.
#pragma once
#include <Arduino.h>
#include <esp_now.h>

template <typename F> struct EspNowSendArg;
template <typename A, typename B> struct EspNowSendArg<void (*)(A, B)> { typedef A type; };
typedef EspNowSendArg<esp_now_send_cb_t>::type EspNowSendInfo;   // use as the 1st parameter of onSent()

#if ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 0, 0)
typedef const esp_now_recv_info_t *EspNowRecvInfo;
static inline const uint8_t *espnowSrcMac(EspNowRecvInfo i) { return i->src_addr; }
#else
typedef const uint8_t *EspNowRecvInfo;
static inline const uint8_t *espnowSrcMac(EspNowRecvInfo m) { return m; }
#endif
