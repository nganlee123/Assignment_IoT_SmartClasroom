# Evidence checklist (save while you build, not at the end)

| Code | What the grader needs to see | Where to capture |
|---|---|---|
| T06 ESP-NOW | Serial log of both boards, packet-loss % (`[STAT]` lines over >= 10 min), unplug test | sensor_node + gateway Serial |
| T07 Web server | screenshots: dashboard "(TB cua 10)", level colours, LED buttons, AP and STA modes | browser |
| T11 CoreIOT dashboard | screenshot of all widgets + device online | CoreIOT |
| T12 RuleChain | rule chain diagram + alarm triggered by a real condition | CoreIOT |
| T13 Notification | received message + time delta | email/phone |
| T04/T05 TinyML | `ai/report.txt` (accuracy, confusion matrix), threshold-rule baseline, `[AI] ... in N us`, arena bytes | ai/, Serial |
| T14 OTA | version before/after, failed-update recovery | Serial + CoreIOT |
| N06 dashboard | `events.csv` with timestamps and values | dashboard/ |

Measurements for section 4 of the report: sensor error (vs. a reference thermometer), ESP-NOW latency
and loss, model accuracy, notification delay, OTA result.

Each member needs their own commits, and must be able to explain their part.
