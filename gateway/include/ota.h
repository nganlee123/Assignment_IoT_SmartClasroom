#pragma once
// T14 - OTA for the gateway through CoreIOT (ThingsBoard MQTT firmware protocol), plus helpers.
//
// Flow (all on the MQTT connection owned by internet_task):
//   1. CoreIOT pushes shared attributes fw_title / fw_version / fw_size / fw_checksum(_algorithm)
//      (also requested on every connect).                                      -> otaOnAttributes()
//   2. If title matches and the version differs from FW_VERSION, otaPending() becomes true.
//   3. internet_task calls otaRun(): downloads the image in 4 KB chunks
//        publish  v2/fw/request/<id>/chunk/<n>   payload "<chunk size>"
//        receive  v2/fw/response/<id>/chunk/<n>  payload = bytes             -> otaOnChunk()
//      writes it with Update, verifies SHA-256, arms the boot-count rollback guard and reboots.
//   4. After the reboot otaOnConnected() reports current_fw_version + fw_state UPDATED (or FAILED).
// Progress is visible on the device's telemetry as fw_state: DOWNLOADING, DOWNLOADED, VERIFIED, UPDATING,
// UPDATED, FAILED (+ fw_error).
#include <PubSubClient.h>
#include <ArduinoJson.h>

#define OTA_MQTT_CHUNK 4096

void otaOnConnected(PubSubClient &mqtt);
void otaOnAttributes(JsonObjectConst attrs);
void otaOnChunk(int index, const uint8_t *data, unsigned len);
bool otaPending();
void otaRun(PubSubClient &mqtt);
