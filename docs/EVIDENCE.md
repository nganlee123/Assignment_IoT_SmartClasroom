# Evidence checklist (save while you build, not at the end)

| Code | What the grader needs to see | Where to capture |
|---|---|---|
| T06 ESP-NOW | Serial log of both boards: `[PAIR]`, `[TX]`/`[RX]`, `[LAT]` (loss + delivery time) and `[STAT]` over >= 10 min; unplug test (`[NODE] OFFLINE` / `online`); AP <-> router switch and the node re-pairing | sensor_node + gateway Serial |
| T07 Web server | screenshots: live data "(TB cua 10)", level colours, auto mode / alerts / LED buttons, threshold form + a rejected value, calibration (both points set, and the reset button), Wi-Fi setup page showing success with the STA IP and a failure with its reason, AP and STA modes | browser |
| T11 CoreIOT dashboard | screenshot of all widgets + device online + control widgets working (RPC) | CoreIOT |
| T12 RuleChain | rule chain diagram + alarm triggered by a real condition + `alerts_enabled=false` muting it | CoreIOT |
| T13 Notification | received message + time delta | email/phone |
| T04/T05 TinyML | `ai/report.txt` **made from real recordings** (the committed one comes from synthetic data and must not be used as a result): split used, accuracy, confusion matrix, threshold-rule baseline; optionally `ai/cv_eval.py` output; the class counts per session, `[AI] ... in N us`, arena bytes | ai/, Serial |
| T14 OTA | CoreIOT package + `fw_state` sequence, version before/after, a failed update (bad checksum) keeping the old firmware, node update via the gateway | Serial + CoreIOT + web |
| N06 dashboard | `events.csv` with timestamps and values, including events recorded while the page was closed, node offline banner | dashboard/ |

Measurements for section 4 of the report (`python tools/parse_logs.py node.log gateway.log` builds the table):
sensor error (vs. a reference thermometer / lux app), ESP-NOW delivery time and loss (`[LAT]`, `[STAT]`), link RSSI,
model accuracy and inference time, notification delay, OTA duration and result, re-pairing time after a channel change,
time for a temperature step to reach the dashboard (end-to-end latency).

Each member needs their own commits, must be able to explain their part, and the report must state which parts were
written with AI assistance (see the assignment notice, section 6).
