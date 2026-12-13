// Boot-count rollback for OTA, shared by both boards.
//
//   otaGuardBoot()    first call in setup(): while a freshly flashed image is "pending", count boots;
//                     after 3 boots without confirmation, boot the previous image again.
//   otaGuardArm()     call right after a successful Update.end(true), before restarting.
//   otaGuardConfirm() call once the new firmware proved healthy (still running + working after N s).
//
// Why not the IDF's own app rollback: Arduino-ESP32 ships with CONFIG_APP_ROLLBACK_ENABLE off, so a
// crash-looping image would never be reverted. The NVS counter works with the stock core.
// Needs a partition table with two OTA slots (partitions_ota.csv in both projects).
#pragma once
#include <Arduino.h>
#include <Preferences.h>
#include <esp_ota_ops.h>

#define OTA_GUARD_MAX_BOOTS 3

static inline void otaGuardArm()
{
  Preferences p; p.begin("otaguard", false);
  p.putBool("pend", true); p.putUChar("try", 0);
  p.end();
}

static inline void otaGuardBoot()
{
  Preferences p; p.begin("otaguard", false);
  if (p.getBool("pend", false)) {
    uint8_t tries = p.getUChar("try", 0);
    if (tries >= OTA_GUARD_MAX_BOOTS) {
      Serial.println("[OTA] new firmware never confirmed after 3 boots -> rolling back");
      p.putBool("pend", false); p.putUChar("try", 0); p.end();
      const esp_partition_t *other = esp_ota_get_next_update_partition(NULL);   // = the previous image
      if (other && esp_ota_set_boot_partition(other) == ESP_OK) { delay(200); ESP.restart(); }
      Serial.println("[OTA] rollback impossible (no valid previous image), staying on this one");
      return;
    }
    p.putUChar("try", tries + 1);
    Serial.printf("[OTA] new firmware, boot %u/%u (unconfirmed)\n", tries + 1, OTA_GUARD_MAX_BOOTS);
  }
  p.end();
}

static inline void otaGuardConfirm()
{
  Preferences p; p.begin("otaguard", false);
  if (p.getBool("pend", false)) {
    p.putBool("pend", false); p.putUChar("try", 0);
    Serial.println("[OTA] new firmware confirmed");
  }
  p.end();
  esp_ota_mark_app_valid_cancel_rollback();   // harmless when the IDF rollback feature is off
}
