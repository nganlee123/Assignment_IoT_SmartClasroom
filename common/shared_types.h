// Shared by sensor_node and gateway (both projects add "-I ../common" in platformio.ini).
// Both boards MUST be built from the same copy of this file, otherwise sizeof() differs and the
// receiver silently drops every packet (length check per message type).
//
// Every ESP-NOW frame starts with a 1-byte `type`. Protocol version 2.
#pragma once
#include <stdint.h>

#define PROTO_VER 2

// Pairing key: a node is only accepted by the gateway if its PairPacket carries this key.
// Change it per team (the lab is a shared radio space). It authenticates pairing only: payloads
// are NOT encrypted (see docs/CHANGES.md, "Gioi han").
#ifndef ESPNOW_PAIR_KEY
#define ESPNOW_PAIR_KEY 0x5C1A0001UL
#endif

#define OTA_CHUNK_BYTES 200   // payload per ESP-NOW OTA frame (frame limit is 250 bytes)

enum MsgType : uint8_t {
  MSG_SENSOR    = 1,   // node -> gateway : one sample window
  MSG_PAIR_REQ  = 2,   // node -> broadcast : "who is my gateway?" (sent on every channel in turn)
  MSG_PAIR_ACK  = 3,   // gateway -> node : unicast reply, source MAC = the gateway MAC to use
  MSG_NACK      = 4,   // gateway -> broadcast : "node <mac>, I do not know you, pair again"
  MSG_CMD       = 5,   // gateway -> node
  MSG_OTA_BEGIN = 6,   // gateway -> node : relay of a firmware image (stop-and-wait)
  MSG_OTA_DATA  = 7,
  MSG_OTA_END   = 8,
  MSG_OTA_ACK   = 9    // node -> gateway
};

enum SensorFlags : uint8_t {
  FLAG_LIGHT = 1,      // light sensor is wired (LIGHT_PIN >= 0)
  FLAG_DIST  = 2,      // distance sensor is wired (TRIG_PIN/ECHO_PIN >= 0)
  FLAG_LED2 = 4,       // node firmware supports the room light
  FLAG_LED2_ON = 8    // last state applied by the node
};

enum NodeCmd : uint8_t { CMD_SET_PERIOD = 1, CMD_REBOOT = 2, CMD_SET_LED2 = 3 };

#pragma pack(push, 1)
typedef struct {
  uint8_t  type;       // MSG_SENSOR
  uint8_t  ver;        // PROTO_VER
  uint8_t  flags;      // SensorFlags
  uint8_t  n_valid;    // how many distance samples of the window had a valid echo
  uint32_t seq;        // +1 per packet; the gateway uses gaps to count lost packets
  uint32_t ts_ms;      // millis() on the node
  float    temp;       // degC   (DHT20, EMA-filtered on the node)
  float    hum;        // %RH    (DHT20, EMA-filtered on the node)
  float    light;      // raw ADC 0..4095, -1 if not wired
  float    dist;       // cm, median of the window's valid readings, -1 = no echo / not wired
  float    dist_min;   // cm, smallest valid reading of the window (used for presence), -1 = none
  uint16_t fw;         // node firmware version, e.g. 100 = 1.0.0
} SensorPacket;

typedef struct {       // MSG_PAIR_REQ and MSG_PAIR_ACK
  uint8_t  type;
  uint8_t  ver;
  uint32_t key;        // ESPNOW_PAIR_KEY
  uint8_t  channel;    // ACK: Wi-Fi channel the gateway is on
  uint16_t fw;         // REQ: node firmware version
} PairPacket;

typedef struct {       // MSG_NACK
  uint8_t type;
  uint8_t ver;
  uint8_t mac[6];      // the node that must pair again
} NackPacket;

typedef struct {       // MSG_CMD (gateway -> node)
  uint8_t  type;
  uint8_t  cmd;        // NodeCmd
  uint32_t arg;        // CMD_SET_PERIOD: milliseconds (1000..60000); CMD_SET_LED2: 0 or 1
} CmdPacket;

typedef struct { uint8_t type; uint32_t size; } OtaBeginPacket;
typedef struct { uint8_t type; uint32_t offset; uint8_t len; uint8_t data[OTA_CHUNK_BYTES]; } OtaDataPacket;
typedef struct { uint8_t type; uint32_t crc; } OtaEndPacket;                 // CRC32 of the whole image
typedef struct { uint8_t type; uint32_t next; uint8_t status; } OtaAckPacket; // next = next expected offset; status 0 = ok
#pragma pack(pop)

static_assert(sizeof(SensorPacket) == 34, "SensorPacket layout changed: rebuild BOTH boards and bump PROTO_VER");
static_assert(sizeof(OtaDataPacket) == 206, "OtaDataPacket must fit one ESP-NOW frame (250 bytes)");

#define OTA_DATA_HEADER 6                                  // type + offset + len
#define ESPNOW_MAX_MSG  sizeof(OtaDataPacket)              // largest frame we ever handle
