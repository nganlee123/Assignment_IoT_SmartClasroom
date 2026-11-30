"""Collect labelled training data from the gateway's Serial output.

The gateway prints one line per sample:  CSV,<temp>,<hum>,<light>,<dist>   (averaged values, i.e.
exactly what the model sees at inference time).

Usage:  python3 collect_serial.py COM11 Normal 200
        python3 collect_serial.py /dev/ttyACM0 Hot 200
Create each class by really producing the condition (hair dryer far away for Hot, covering the
light sensor for LowLight, breathing/steam for HighHumidity, waving a hand for Abnormal).
Close Serial Monitor first: only one program can open the port.
"""
import csv, os, sys
import serial   # pip install pyserial

port, label, n = sys.argv[1], sys.argv[2], int(sys.argv[3])
path = "data/sensor_data.csv"
new = not os.path.exists(path)
ser = serial.Serial(port, 115200, timeout=5)
got = 0
with open(path, "a", newline="") as f:
    w = csv.writer(f)
    if new:
        w.writerow(["temp", "hum", "light", "dist", "label"])
    while got < n:
        line = ser.readline().decode(errors="ignore").strip()
        if not line.startswith("CSV,"):
            continue
        parts = line.split(",")[1:]
        if len(parts) != 4:
            continue
        w.writerow(parts + [label])
        got += 1
        print(f"{got}/{n} {label}: {parts}")
print("done ->", path)
