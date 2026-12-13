#include "ota.h"
#include "version.h"
#include "global.h"
#include "ota_guard.h"
#include <Update.h>
#include <Preferences.h>
#include <mbedtls/sha256.h>
#include <mbedtls/version.h>

#define TOPIC_TELEMETRY "v1/devices/me/telemetry"

// mbedtls 3 renamed the *_ret functions
#if MBEDTLS_VERSION_MAJOR >= 3
#define SHA_STARTS(c) mbedtls_sha256_starts(c, 0)
#define SHA_UPDATE(c, d, n) mbedtls_sha256_update(c, d, n)
#define SHA_FINISH(c, o) mbedtls_sha256_finish(c, o)
#else
#define SHA_STARTS(c) mbedtls_sha256_starts_ret(c, 0)
#define SHA_UPDATE(c, d, n) mbedtls_sha256_update_ret(c, d, n)
#define SHA_FINISH(c, o) mbedtls_sha256_finish_ret(c, o)
#endif

static struct { String title, version, checksum, algo; uint32_t size = 0; } s_fw;
static String s_tried;                         // last version we attempted: never retry the same one in a loop
static bool s_pending = false;

static uint8_t s_buf[OTA_MQTT_CHUNK];
static volatile int s_bufIdx = -1;
static volatile unsigned s_bufLen = 0;
static volatile bool s_bufReady = false;

static void state(PubSubClient &m, const char *st, const char *err = NULL, int progress = -1)
{
  JsonDocument d;
  d["fw_state"] = st;
  if (err) d["fw_error"] = err;
  if (progress >= 0) d["fw_progress"] = progress;
  char b[160]; serializeJson(d, b, sizeof(b));
  m.publish(TOPIC_TELEMETRY, b);
  Serial.printf("[OTA] %s%s%s\n", st, err ? " : " : "", err ? err : "");
}

static void fail(PubSubClient &m, const char *why)
{
  Update.abort();
  state(m, "FAILED", why);
}

void otaOnConnected(PubSubClient &m)
{
  JsonDocument d;
  d["current_fw_title"] = FW_TITLE;
  d["current_fw_version"] = FW_VERSION;

  Preferences p; p.begin("ota", false);
  String target = p.getString("target", "");
  if (target.length()) {                                     // we rebooted because of an OTA
    if (target == FW_VERSION) { d["fw_state"] = "UPDATED"; Serial.printf("[OTA] UPDATED to %s\n", FW_VERSION); }
    else { d["fw_state"] = "FAILED"; d["fw_error"] = "booted a different version than requested (rolled back?)"; }
    p.remove("target");
  }
  p.end();
  char b[256]; serializeJson(d, b, sizeof(b));
  m.publish(TOPIC_TELEMETRY, b);
}

void otaOnAttributes(JsonObjectConst a)
{
  if (a["fw_title"].is<const char *>())              s_fw.title    = a["fw_title"].as<const char *>();
  if (a["fw_version"].is<const char *>())            s_fw.version  = a["fw_version"].as<const char *>();
  if (a["fw_checksum"].is<const char *>())           s_fw.checksum = a["fw_checksum"].as<const char *>();
  if (a["fw_checksum_algorithm"].is<const char *>()) s_fw.algo     = a["fw_checksum_algorithm"].as<const char *>();
  if (a["fw_size"].is<uint32_t>())                   s_fw.size     = a["fw_size"].as<uint32_t>();

  if (s_fw.title.length() && s_fw.version.length() && s_fw.size && s_fw.checksum.length()) {
    if (s_fw.title != FW_TITLE) { Serial.printf("[OTA] package '%s' is not for this device ('%s')\n", s_fw.title.c_str(), FW_TITLE); return; }
    if (s_fw.version != FW_VERSION && s_fw.version != s_tried) {
      s_pending = true;
      Serial.printf("[OTA] new firmware offered: %s (%lu bytes), running %s\n", s_fw.version.c_str(), (unsigned long)s_fw.size, FW_VERSION);
    }
  }
}

bool otaPending() { return s_pending; }

void otaOnChunk(int index, const uint8_t *data, unsigned len)
{
  if (len > sizeof(s_buf)) return;
  memcpy(s_buf, data, len);                  // the MQTT buffer is only valid during the callback
  s_bufLen = len; s_bufIdx = index; s_bufReady = true;
}

static bool fetchChunk(PubSubClient &m, uint32_t idx, unsigned expect)
{
  char topic[64], payload[12];
  snprintf(topic, sizeof(topic), "v2/fw/request/1/chunk/%lu", (unsigned long)idx);
  snprintf(payload, sizeof(payload), "%u", (unsigned)OTA_MQTT_CHUNK);
  for (int attempt = 0; attempt < 3; attempt++) {
    s_bufReady = false;
    m.publish(topic, payload);
    uint32_t t0 = millis();
    while (!s_bufReady && millis() - t0 < 8000) { m.loop(); vTaskDelay(pdMS_TO_TICKS(2)); }
    if (s_bufReady && s_bufIdx == (int)idx && s_bufLen == expect) return true;
  }
  return false;
}

void otaRun(PubSubClient &m)
{
  s_pending = false;
  s_tried = s_fw.version;
  String algo = s_fw.algo.length() ? s_fw.algo : String("SHA256");
  algo.toUpperCase();
  if (algo != "SHA256") { state(m, "FAILED", "unsupported checksum algorithm (create the package with SHA256)"); return; }

  state(m, "DOWNLOADING", NULL, 0);
  if (!Update.begin(s_fw.size)) { fail(m, "Update.begin failed: image bigger than the OTA slot?"); return; }

  mbedtls_sha256_context sha; mbedtls_sha256_init(&sha); SHA_STARTS(&sha);
  const uint32_t chunks = (s_fw.size + OTA_MQTT_CHUNK - 1) / OTA_MQTT_CHUNK;
  int lastPct = 0;
  for (uint32_t i = 0; i < chunks; i++) {
    unsigned expect = (i == chunks - 1) ? (s_fw.size - i * OTA_MQTT_CHUNK) : OTA_MQTT_CHUNK;
    if (!fetchChunk(m, i, expect)) { mbedtls_sha256_free(&sha); fail(m, "chunk download timeout"); return; }
    if (Update.write(s_buf, expect) != expect) { mbedtls_sha256_free(&sha); fail(m, "flash write failed"); return; }
    SHA_UPDATE(&sha, s_buf, expect);
    int pct = (int)((i + 1) * 100 / chunks);
    if (pct >= lastPct + 10) { lastPct = pct; state(m, "DOWNLOADING", NULL, pct); }
  }
  uint8_t dig[32]; SHA_FINISH(&sha, dig); mbedtls_sha256_free(&sha);
  state(m, "DOWNLOADED", NULL, 100);

  char hex[65];
  for (int i = 0; i < 32; i++) sprintf(hex + 2 * i, "%02x", dig[i]);
  String want = s_fw.checksum; want.toLowerCase();
  if (want != String(hex)) { fail(m, "SHA256 mismatch"); return; }
  state(m, "VERIFIED");

  if (!Update.end(true)) { fail(m, Update.errorString()); return; }
  Preferences p; p.begin("ota", false); p.putString("target", s_fw.version); p.end();
  otaGuardArm();                              // 3 unconfirmed boots of the new image -> automatic rollback
  state(m, "UPDATING");
  m.loop(); delay(500);
  ESP.restart();
}
