"""Sinh du lieu GIA de test pipeline (train.py) khi chua co du lieu that.
KHONG dung ket qua tren file nay de bao cao do chinh xac.

Chay:  python gen_synthetic.py            -> data/sensor_data_synthetic.csv
Test:  copy file do thanh data/sensor_data.csv (nho backup du lieu that truoc!)
"""
import numpy as np, pandas as pd, time

rng = np.random.default_rng(0)
SESSIONS_PER_CLASS = 5      # >=3 de train.py dung session hold-out
ROWS = 200                  # moi session

def smooth(x, n=10):        # mo phong trung binh truot 10 goi cua gateway
    return np.convolve(x, np.ones(n) / n, mode="same")

def session(label):
    # moi session co "do lech nen" khac nhau (ngay/phong khac nhau)
    t0 = rng.normal(28, 1.2); h0 = rng.normal(60, 4); l0 = rng.normal(60, 10); d0 = rng.normal(150, 20)
    if label == "Hot":          t0 = rng.uniform(31, 37)
    if label == "HighHumidity": h0 = rng.uniform(72, 88)
    if label == "LowLight":     l0 = rng.uniform(1, 15)
    n = ROWS + 20
    temp = smooth(t0 + np.cumsum(rng.normal(0, .05, n)) + rng.normal(0, .3, n))
    hum  = smooth(h0 + np.cumsum(rng.normal(0, .1, n)) + rng.normal(0, 1.0, n))
    lig  = smooth(l0 + rng.normal(0, 3, n))
    dist = smooth(d0 + rng.normal(0, 8, n))
    if label == "Abnormal":     # vat the di chuyen lien tuc truoc cam bien khoang cach
        dist = smooth(rng.choice([8, 25, 60, 150, 200], n) + rng.normal(0, 5, n), 10)
    s = slice(10, 10 + ROWS)     # bo vung bien cua convolve
    return pd.DataFrame({"temp": temp[s].round(1), "hum": hum[s].round(1),
                         "light": np.clip(lig[s], 0, 100).round(1), "dist": np.clip(dist[s], 2, 400).round(1)})

rows = []
for lab in ["Normal", "Hot", "HighHumidity", "LowLight", "Abnormal"]:
    for k in range(SESSIONS_PER_CLASS):
        d = session(lab); d["label"] = lab; d["session"] = f"{lab}-SYN{k:02d}"
        rows.append(d)
df = pd.concat(rows, ignore_index=True)
df.to_csv("data/sensor_data_synthetic.csv", index=False)
print(df.groupby("label").size())