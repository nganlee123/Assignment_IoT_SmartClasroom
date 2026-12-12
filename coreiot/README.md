# CoreIOT setup (T11 dashboard, T12 RuleChain, T13 notification, T14 OTA)

Host / port / topics below follow the ThingsBoard API that CoreIOT exposes; confirm them on your course's CoreIOT
page before relying on them. Not verified against a live CoreIOT account yet.

## 1. Device
1. Create a device, copy its **access token** into `gateway/include/secrets.h` (never commit it).
2. MQTT: host `app.coreiot.io`, port `1883`, username = token, password empty.
3. Topics used: telemetry `v1/devices/me/telemetry`, attributes `v1/devices/me/attributes`, RPC
   `v1/devices/me/rpc/request/+`, firmware chunks `v2/fw/response/+/chunk/+`.

## 2. Telemetry keys sent every 10 s
Always: `node_online, alerts_enabled, auto_mode, room, env, ai, fw_version, rssi (gateway<->router), loss_pct`,
and when known `link_rssi (node<->gateway, ESP-NOW), node_fw`.

Only while the node is online (otherwise absent, so a dashboard never shows stale data as fresh):
`temperature, humidity, temp_level, hum_level, light_level`, plus `light` and `light_pct` when the light sensor is wired
and `distance` when an echo exists.
`alert` (`temp_danger` | `hum_danger`) is sent **once**, when a level enters "danger".

`room`: `active | empty | idle_long | unstable | no_sensor | node_offline`. `env`: `good | attention | poor | unknown`.

## 3. Dashboard (T11)
- Value cards/gauges: temperature, humidity, light_pct, distance.
- 3 time-series charts: temperature, humidity, light_pct.
- State widgets: `room`, `env`, `ai`, `node_online`, and device Active/Inactive (connection status).
- Control widgets (RPC, section 7): auto mode, alerts, LED, thresholds.
- Screenshot each widget for the report.

## 4. Thresholds as shared attributes
The gateway requests these **shared attributes** on every connect, applies them (validated, stored in NVS) and echoes the
effective values back as client attributes, so CoreIOT and the gateway web page always agree:

`t_cold, t_caution, t_warning, t_danger, h_dry, h_humid, h_danger, light_low_pct, light_high_pct, light_dark_adc,
light_bright_adc, dist_base_cm, dist_margin_cm, dist_fixed_cm, idle_min, alerts_enabled, auto_mode`

Defaults (from the specification, F03/F04): temperature good 22..28, alert above 30, danger 35; humidity good 40..70,
danger 85; light "dark" below 20 % of the calibrated range. A value that is out of range or breaks the ordering
(e.g. `t_caution >= t_warning`) is rejected as a whole.
Set the same keys as shared attributes of the device and let the RuleChain read them with an
**originator attributes** node (shared attributes arrive in `metadata` as strings with the prefix `shared_`, e.g.
`Number(metadata.shared_t_warning)`; check the prefix in your CoreIOT version), so there is one source of truth.

## 5. RuleChain (T12) - suggested rules
Put `msg.alerts_enabled !== false &&` in front of every filter so the "alerts" switch (web page or RPC) also mutes the
RuleChain; before this it only silenced the `alert` key.

| Rule | Script filter | Action |
|---|---|---|
| Temperature too high | `msg.temperature > Number(metadata.shared_t_warning)` | create alarm `TEMP_HIGH` |
| Too dry | `msg.humidity < 35` (spec F04; `h_dry` = 40 is the *attention* limit of the environment state, a different, milder threshold) | create alarm `HUM_LOW` |
| Too dark | `msg.light_pct !== undefined && msg.light_pct < Number(metadata.shared_light_low_pct)` | create alarm `LOW_LIGHT` |
| Danger event | `msg.alert !== undefined` | alarm + notification |
| Room idle for long | `msg.room == 'idle_long'` | save event |
| Node lost | `msg.node_online === false` | alarm `NODE_OFFLINE` |

Notes: `light_pct` is absent when the sensor is not wired (no false "too dark"); `idle_long`/`ai` arrive on every
telemetry message, so use alarms (they update instead of duplicating) and notify on alarm *creation*, not per message.
Export the finished RuleChain and dashboard as JSON into this folder (`coreiot/*.json`) for the report: none are exported yet.

## 6. Notification (T13)
Email/Telegram/SMS from the alarm. Record: time the condition was created -> time the notification
arrived (the "thoi gian gui notification" row in the report's measurement section).

## 7. RPC from CoreIOT to the gateway
| method | params | effect |
|---|---|---|
| `setAlerts` | `true`/`false` | alerts on/off |
| `setAutoMode` | `true`/`false` | LEDs follow room/environment, or manual |
| `setConfig` | `{ "t_warning": 31, ... }` | change thresholds (same keys as section 4) |
| `getConfig` | - | returns the effective configuration |
| `getLedStatus` | - | returns boolean `led1`, `led2`, and `led2_available`. LED2 reflects the last state reported by the Sensor Node while online. |
| `setLed` | `{ "led": 1, "state": true }` | manual mode only. With `led: 2`, a successful reply queues the request for the Sensor Node. |
| `calibrate` | `"dark"`, `"bright"`, `"distance"`, `"reset_light"` | the first three use the current 10-sample average; `reset_light` restores the factory light range (0..4095) |
| `nodeSetPeriod` | milliseconds (1000..60000) | sampling period of the sensor node |
| `nodeReboot`, `reboot` | - | restart node / gateway |

For live status in a Switch Control widget, select **Subscribe to attribute updates**
and use `led1` or `led2` as the attribute key. Parse the boolean with `return data === true;`.
The Gateway publishes both client attributes when either LED state or LED2 availability changes.
Use `setLed` for updates. The `getLedStatus` RPC can also read both states on demand.

LED2 is the OhStem 4 LED RGB module on the Sensor Node. Connect its input signal to
Yolo UNO A3 (GPIO4, the default `LED2_RGB_PIN`), VCC to 3.3 V, and GND to GND.
The Gateway forwards LED2 commands over ESP-NOW and reads the applied state from the
node's next sensor packet. Flash both boards before configuring the dashboard.

## 8. OTA (T14)
1. In CoreIOT: **OTA packages** -> add package: title **`smart-classroom-gw`** (must equal `FW_TITLE` in
   `gateway/include/version.h`), a version different from `FW_VERSION`, type Firmware, upload
   `gateway/.pio/build/yolouno_gateway/firmware.bin`, checksum algorithm **SHA256**.
   Other algorithms are rejected by the gateway (it will not flash what it cannot verify).
2. Device profile (or the device) -> assign the package. The gateway sees the shared attributes
   `fw_title/fw_version/fw_size/fw_checksum`, downloads the image in 4 KB chunks over MQTT and reports `fw_state`
   `DOWNLOADING -> DOWNLOADED -> VERIFIED -> UPDATING -> UPDATED` (or `FAILED` + `fw_error`), plus `fw_progress`.
3. After the reboot it publishes `current_fw_title` / `current_fw_version` and `UPDATED`.
4. Safety: the image is only flashed after the SHA256 matches. The new image must run 60 s to be confirmed; if it
   crashes before that, the third boot returns to the previous image automatically (`[OTA] ... rolling back`).
5. The sensor node has no internet link. Upload its `firmware.bin` on the gateway web page ("Nap cho NODE"): the
   gateway relays it over ESP-NOW, the node verifies a CRC32 and the image hash, then reboots. The node's firmware
   version appears as `node_fw` in telemetry.
Evidence to capture: version before/after (Serial + `fw_version`), the `fw_state` sequence, a deliberately failed update
(wrong checksum -> `FAILED`, old firmware keeps running).
