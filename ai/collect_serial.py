"""Collect labelled training data from the gateway's Serial output.

The gateway prints one line per sample:  CSV,<temp>,<hum>,<light_pct>,<dist>   (the 10-sample averages and
the calibrated light percentage, i.e. exactly what the model sees at inference time).

Usage:  python collect_serial.py COM11 Normal 200
        python collect_serial.py /dev/ttyACM0 Hot 200 --skip 10

Rules for data that train.py can evaluate honestly:
  * Use label names WITHOUT spaces: Normal, Hot, LowLight, HighHumidity, Abnormal.
  * Record every class in at least 3 SEPARATE sessions (run the script again later, ideally on another
    day / other room conditions). Samples inside one session are strongly correlated: the gateway averages
    10 packets, so 200 samples are only ~20 independent ones. train.py splits by session for that reason.
  * The first --skip samples (default 10 = one full averaging window) of every session are thrown away:
    they still contain the previous condition, which would put wrong labels in the file.
  * Create each class by really producing the condition (hair dryer far away for Hot, covering the light
    sensor for LowLight, breathing/steam for HighHumidity, waving a hand in front of the distance sensor for
    Abnormal). Close the Serial Monitor first: only one program can open the port.
Output: data/sensor_data.csv  (header: temp,hum,light,dist,label,session)
"""
import argparse, csv, os, time
import serial   # pip install pyserial

ap = argparse.ArgumentParser()
ap.add_argument("port"); ap.add_argument("label"); ap.add_argument("n", type=int)
ap.add_argument("--skip", type=int, default=10, help="warm-up samples to discard at the start of the session")
ap.add_argument("--out", default="data/sensor_data.csv")
a = ap.parse_args()

if " " in a.label:
    raise SystemExit("label must not contain spaces (use LowLight, HighHumidity ...)")

session = f"{a.label}-{time.strftime('%Y%m%d%H%M%S')}"
os.makedirs(os.path.dirname(a.out) or ".", exist_ok=True)
new = not os.path.exists(a.out)
ser = serial.Serial(a.port, 115200, timeout=5)
got = skipped = 0
with open(a.out, "a", newline="") as f:
    w = csv.writer(f)
    if new:
        w.writerow(["temp", "hum", "light", "dist", "label", "session"])
    while got < a.n:
        line = ser.readline().decode(errors="ignore").strip()
        if not line.startswith("CSV,"):
            continue
        parts = line.split(",")[1:]
        if len(parts) != 4:
            continue
        if skipped < a.skip:
            skipped += 1
            print(f"warm-up {skipped}/{a.skip}: {parts}")
            continue
        w.writerow(parts + [a.label, session])
        f.flush()
        got += 1
        print(f"{got}/{a.n} {a.label}: {parts}")
print("done ->", a.out, "session", session)
