"""Turn saved Serial logs into the numbers for chapter 4 of the report (Bang 4.1).

Save the Serial Monitor output of each board to a text file (PlatformIO: `pio device monitor | tee node.log`,
or copy from the IDE), then:

    python tools/parse_logs.py node.log gateway.log

Understands:
  [LAT]  (sensor node)  ESP-NOW delivery time (send -> MAC ACK) and loss seen by the sender
  [STAT] (gateway)      packets received / lost by sequence gap, RSSI of the node link
  [AI]   (gateway)      TinyML label, probability and inference time
  [MQTT] (gateway)      telemetry messages sent / failed
Output is a Markdown table you can paste into the report.
"""
import re
import sys
from collections import Counter

LAT = re.compile(r"\[LAT\] sent=(\d+) ok=(\d+) fail=(\d+) loss=([\d.]+)% delivery_us avg=([\d.]+) min=(\d+) max=(\d+)")
STAT = re.compile(r"\[STAT\] node=(\w+) received=(\d+) lost=(\d+) loss=([\d.]+)% rssi=(-?\d+)")
AI = re.compile(r"\[AI\] (\S+) \(p=([\d.]+)\) in (\d+) us")
MQTT = re.compile(r"\[MQTT\] (sent|FAILED)")


def stats(v):
    return (len(v), sum(v) / len(v), min(v), max(v)) if v else (0, 0, 0, 0)


def main(paths):
    sys.stdout.reconfigure(encoding="utf-8")     # Windows consoles default to cp1252
    lat_last, stat_last = None, None
    lat_avg, lat_min, lat_max, rssi = [], [], [], []
    ai_us, ai_lab = [], Counter()
    mq = Counter()
    for p in paths:
        for line in open(p, encoding="utf-8", errors="ignore"):
            m = LAT.search(line)
            if m:
                lat_last = [float(x) for x in m.groups()]
                lat_avg.append(lat_last[4]); lat_min.append(lat_last[5]); lat_max.append(lat_last[6])
            m = STAT.search(line)
            if m:
                stat_last = m.groups()
                if m.group(5) != "0": rssi.append(int(m.group(5)))
            m = AI.search(line)
            if m:
                ai_lab[m.group(1)] += 1; ai_us.append(int(m.group(3)))
            m = MQTT.search(line)
            if m: mq[m.group(1)] += 1

    print("| Chỉ số | Số mẫu | Trung bình | Min | Max |")
    print("|---|---|---|---|---|")
    if lat_last:
        sent, ok, fail, loss = lat_last[:4]
        print(f"| Tỉ lệ mất gói ESP-NOW, phía node (%) | {int(sent)} gói | {loss:.1f} | | |")
        print(f"| Thời gian chuyển ESP-NOW (µs) | {int(ok)} gói | {sum(lat_avg)/len(lat_avg):.0f} | {min(lat_min):.0f} | {max(lat_max):.0f} |")
    if stat_last:
        print(f"| Tỉ lệ mất gói, phía gateway (%) | {int(stat_last[1]) + int(stat_last[2])} gói | {stat_last[3]} | | |")
    if rssi:
        n, a, lo, hi = stats(rssi)
        print(f"| RSSI node→gateway (dBm) | {n} | {a:.0f} | {lo} | {hi} |")
    if ai_us:
        n, a, lo, hi = stats(ai_us)
        print(f"| Thời gian suy luận TinyML (µs) | {n} | {a:.0f} | {lo} | {hi} |")
        print()
        print("AI labels:", dict(ai_lab))
    if mq:
        print()
        print("MQTT telemetry:", dict(mq))
    if not (lat_last or stat_last or ai_us or mq):
        print("| (no [LAT]/[STAT]/[AI]/[MQTT] lines found) | | | | |")


if __name__ == "__main__":
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    main(sys.argv[1:])
