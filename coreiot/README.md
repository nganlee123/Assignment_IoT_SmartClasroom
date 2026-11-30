# CoreIOT setup (T11 dashboard, T12 RuleChain, T13 notification)

Host / port / topics below follow the ThingsBoard API that CoreIOT exposes; confirm them on your
course's CoreIOT page before relying on them.

## 1. Device
1. Create a device, copy its **access token** into `gateway/include/secrets.h` (never commit it).
2. MQTT: host `app.coreiot.io`, port `1883`, username = token, password empty.
3. Telemetry topic `v1/devices/me/telemetry`; RPC from server `v1/devices/me/rpc/request/+`.

## 2. Telemetry keys sent every 10 s
`temperature, humidity, light, distance, temp_level, hum_level, room, env, ai, rssi`
plus `alert` (`temp_danger` | `hum_danger`) **once** when a level enters "danger".

## 3. Dashboard (T11)
- 4 value cards/gauges: temperature, humidity, light, distance.
- 3 time-series charts: temperature, humidity, light.
- State widgets: `room`, `env`, `ai`, and device Active/Inactive (connection status).
- Screenshot each widget for the report.

## 4. RuleChain (T12) - suggested rules (all thresholds editable as Server Attributes)
| Rule | Script filter | Action |
|---|---|---|
| Temperature too high | `msg.temperature > 30` | create alarm `TEMP_HIGH` |
| Too dry | `msg.humidity < 35` | create alarm `HUM_LOW` |
| Too dark | `msg.light < <calibrated ADC>` | create alarm `LOW_LIGHT` |
| Danger event | `msg.alert != null` | alarm + notification |
| Room idle for long | `msg.room == 'idle_long'` | save event |
| AI abnormal | `msg.ai == 'Abnormal'` | alarm |

## 5. Notification (T13)
Email/Telegram/SMS from the alarm. Record: time the condition was created -> time the notification
arrived (the "thoi gian gui notification" row in the report's measurement section).

## 6. RPC from CoreIOT to the gateway
`{"method":"setAlerts","params":true|false}` toggles alert sending (handled in `internet_task.cpp`).
