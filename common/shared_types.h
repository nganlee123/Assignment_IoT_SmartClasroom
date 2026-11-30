// Shared by sensor_node and gateway (both projects add "-I ../common" in platformio.ini).
// Both boards MUST be built from the same copy of this file, otherwise sizeof() differs
// and the gateway silently drops every packet (len != sizeof(SensorPacket)).
#pragma once
#include <stdint.h>

#pragma pack(push, 1)
typedef struct {
  uint32_t seq;      // +1 per packet; the gateway uses gaps to count lost packets
  uint32_t ts_ms;    // millis() on the sensor node
  float temp;        // degC   (DHT20, EMA-filtered on the node)
  float hum;         // %RH    (DHT20, EMA-filtered on the node)
  float light;       // raw ADC (0..4095) or -1 if the sensor is not wired
  float dist;        // cm, or -1 if no echo / sensor not wired
} SensorPacket;

// Gateway -> sensor node (reserved for later: OTA trigger, sample period...)
typedef struct {
  uint8_t cmd;       // 1 = start OTA, 2 = set period
  uint32_t arg;
} CmdPacket;
#pragma pack(pop)
