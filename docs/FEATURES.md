# Feature list and technology mapping (Bang 1.1 / Bang 2.1 of the report)

| Code | Feature (specific, verifiable) | Device | Priority | Technology |
|---|---|---|---|---|
| F01 | Measure temperature, humidity (DHT20) and light (photoresistor, shown as 0..100 % of a calibrated range) every 2 s; 10-sample averages every 2 s on the gateway; sent to CoreIOT every 10 s; dashboard with current values, 3 charts, and environment state good / attention / poor | Node, Gateway, CoreIOT | Mandatory | T06, T11 |
| F02 | Detect presence in one zone with the ultrasonic sensor (8 samples per 2 s window, smallest echo vs. a calibrated empty-room distance); room state active / empty / idle_long / unstable; "no echo" is never read as "far away". Not a people counter | Node, Gateway | Mandatory | T06 |
| F03 | Classify the environment from temperature, humidity, light with hysteresis; thresholds editable at runtime (web, CoreIOT attributes, RPC) and stored in NVS | Gateway | Mandatory | T07, T11 |
| F04 | RuleChain alarms: temperature > 30, humidity < 35, too dark, danger events, long idle room, node offline; notification on alarm | CoreIOT | Mandatory | T12, T13 |
| F05 | TinyML classifier on the gateway; inputs: temperature, humidity, light % (10-sample averages); outputs: Normal, Hot, LowLight, HighHumidity, compared with the threshold rule on a session-held-out test set. The pipeline can be tried on synthetic data (`ai/gen_synthetic.py`, `ai/cv_eval.py`), but only results on real recordings may be reported | Gateway | Extension | T04, T05 |
| F06 | Local web server: live data, auto mode on/off, alerts on/off, thresholds, calibration (dark / bright / empty-room distance, with a reset and a "calibrated?" indicator), Wi-Fi setup page that shows the result (connected + STA IP + `smartclassroom.local`, or the reason for the failure) | Gateway | Mandatory | T07 |
| F07 | OTA: gateway from CoreIOT (checksum, version report, boot-count rollback) and from the web page; sensor node via the gateway over ESP-NOW | Gateway, Node | Extension | T14 |
| F08 | Own dashboard on the PC: live charts, events detected and recorded by the gateway, node-offline banner, CSV export | PC | Extension | N06 |
| F09 | Automatic pairing of the node (no MAC copied), 2 s re-pairing after a channel change, node-offline detection | Node, Gateway | Mandatory | T06 |

Not claimed on purpose: T01 (DHT20 is read over I2C by Arduino code, not through Tasmota), T08-T10, T15 (the gateway is an ESP32,
not a PC/Raspberry Pi).
Expected technology points: T04+T05 2.0, T06 1.5, T07 1.0, T11+T12 2.0, T13 0.5, T14 2.0 = 9.0, capped at 8; N06 +1.
A point only counts with evidence (see `EVIDENCE.md`).
