"""Train the classroom classifier and export it for the gateway (replaces TFL_For_MCU.py).

Input : data/sensor_data.csv  (header: temp,hum,light,dist,label,session)  <- made by collect_serial.py
Output: ../gateway/include/classroom_model.h  (const unsigned char classroom_model_tflite[])
        ../gateway/include/model_meta.h       (NUM_FEATURES, NUM_CLASSES, LABELS, MEAN, STD)
        report.txt                            (split used, accuracy, confusion matrix, threshold baseline)

Run:  python train.py
Needs: pip install tensorflow pandas scikit-learn numpy

Why the split matters: the gateway feeds the model 10-packet moving averages, so neighbouring rows are almost
identical. A random row split would put near-copies of every test row in the training set and report an
accuracy that means nothing. This script therefore
  * holds out whole SESSIONS when every class has >= 3 of them, otherwise
  * cuts each session in time order: first 70 % train, a gap of AVG_N rows, the rest test;
  * computes MEAN/STD from the training part only.
"""
import json
import re
import numpy as np
import pandas as pd

CSV = "data/sensor_data_synthetic.csv"
OUT_DIR = "../gateway/include"
FEATURES = ["temp", "hum", "light", "dist"]     # light = calibrated percentage printed by the gateway
SEED = 1
AVG_N = 10                                      # gateway averaging window (gateway/include/sensor_avg.h)

# Threshold-rule baseline: same defaults as gateway/src/config.cpp
T_WARNING, H_HUMID, LIGHT_LOW_PCT = 30.0, 70.0, 20.0


def norm(label):
    return re.sub(r"[^a-z]", "", label.lower())


def split(df):
    """returns (train_idx, test_idx, description)"""
    if "session" not in df.columns:
        df = df.assign(session=df["label"])
    nsess = df.groupby("label")["session"].nunique()
    train, test = [], []
    if nsess.min() >= 3:
        for lab, g in df.groupby("label"):
            sess = sorted(g["session"].unique())
            k = max(1, int(round(0.25 * len(sess))))
            held = set(sess[-k:])
            for s, gs in g.groupby("session"):
                (test if s in held else train).extend(gs.index.tolist())
        return train, test, f"session hold-out (>=3 sessions per class; test = last 25 % of sessions of each class)"
    for _, gs in df.groupby("session"):
        idx = gs.index.tolist()
        n = len(idx)
        a = int(n * 0.7)
        train.extend(idx[:a])
        test.extend(idx[a + AVG_N:])
    return train, test, ("blocked time split per session (70 % train | gap of %d rows | test). "
                         "Record >= 3 sessions per class to get the stronger session hold-out." % AVG_N)


def main():
    import tensorflow as tf
    from sklearn.metrics import confusion_matrix, classification_report

    df = pd.read_csv(CSV)
    cols = FEATURES + ["label"]
    assert list(df.columns[:5]) == cols, f"unexpected columns: {list(df.columns)}"
    labels = sorted(df["label"].unique())
    lab2id = {l: i for i, l in enumerate(labels)}
    print("classes:", lab2id)
    counts = df["label"].value_counts()
    print(counts.to_string())
    if any(" " in l for l in labels):
        print("WARNING: labels with spaces; use LowLight / HighHumidity (the web page and RuleChain compare strings).")
    if counts.min() < 50:
        print("WARNING: fewer than 50 samples in some class; accuracy will not be meaningful.")
    print(f"effective independent samples per class ~ rows / {AVG_N}: " +
          ", ".join(f"{l}={int(c / AVG_N)}" for l, c in counts.items()))

    tr, te, how = split(df)
    print("split:", how, f"-> train {len(tr)}, test {len(te)} rows")
    if len(te) < 20:
        raise SystemExit("not enough rows in the test part; collect more data (see collect_serial.py)")

    X = df[FEATURES].values.astype("float32")
    y = df["label"].map(lab2id).values
    mean = X[tr].mean(axis=0)
    std = X[tr].std(axis=0) + 1e-6                 # training part only: no information from the test part
    Xn = (X - mean) / std
    Xtr, ytr, Xte, yte = Xn[tr], y[tr], Xn[te], y[te]

    tf.keras.utils.set_random_seed(SEED)
    model = tf.keras.Sequential([
        tf.keras.layers.Input(shape=(len(FEATURES),)),
        tf.keras.layers.Dense(16, activation="relu"),
        tf.keras.layers.Dense(8, activation="relu"),
        tf.keras.layers.Dense(len(labels), activation="softmax"),
    ])
    model.compile(loss="sparse_categorical_crossentropy", optimizer="adam", metrics=["accuracy"])
    model.fit(Xtr, ytr, epochs=100, batch_size=16, verbose=0)        # test part is never used while training

    pred = model.predict(Xte, verbose=0).argmax(axis=1)
    acc = float((pred == yte).mean())
    rng = range(len(labels))
    cm = confusion_matrix(yte, pred, labels=rng)
    rep = classification_report(yte, pred, labels=rng, target_names=labels, zero_division=0)
    print(f"test accuracy = {acc:.3f}\n{cm}\n{rep}")

    # --- baseline: fixed-threshold rule on the SAME test rows, over all classes present ---
    baseline = ""
    names = {norm(l): l for l in labels}
    if set(names) <= {"normal", "hot", "highhumidity", "lowlight", "abnormal"} and "normal" in names:
        def rule(row):
            t, h, l, d = row
            if t >= T_WARNING and "hot" in names: return "hot"
            if h >= H_HUMID and "highhumidity" in names: return "highhumidity"
            if 0 <= l < LIGHT_LOW_PCT and "lowlight" in names: return "lowlight"
            return "normal"                         # a threshold rule has no notion of "abnormal"
        raw_te = X[te]
        rp = np.array([lab2id[names[rule(r)]] for r in raw_te])
        bacc = float((rp == yte).mean())
        baseline = (f"threshold-rule accuracy on the same test rows = {bacc:.3f}  "
                    f"(rule: temp>={T_WARNING} -> Hot, hum>={H_HUMID} -> HighHumidity, light<{LIGHT_LOW_PCT}% -> LowLight, else Normal"
                    f"{'; cannot detect Abnormal' if 'abnormal' in names else ''})")
        print(baseline)
    else:
        baseline = "baseline skipped: label names not in {Normal, Hot, HighHumidity, LowLight, Abnormal}"
        print(baseline)

    # --- export: fully float32 model (no quantisation) so tinyml.cpp can use input->data.f ---
    tfl = tf.lite.TFLiteConverter.from_keras_model(model).convert()
    open("classroom_model.tflite", "wb").write(tfl)
    print("tflite size:", len(tfl), "bytes")

    with open(f"{OUT_DIR}/classroom_model.h", "w") as f:
        f.write("// generated by ai/train.py: do not edit\nalignas(8) const unsigned char classroom_model_tflite[] = {\n")
        f.write(",".join(f"0x{b:02x}" for b in tfl))
        f.write("\n};\n")

    with open(f"{OUT_DIR}/model_meta.h", "w") as f:
        f.write("// generated by ai/train.py: do not edit\n#pragma once\n")
        f.write(f"#define NUM_FEATURES {len(FEATURES)}\n#define NUM_CLASSES {len(labels)}\n")
        f.write("static const char *LABELS[NUM_CLASSES] = {" + ", ".join(json.dumps(l) for l in labels) + "};\n")
        f.write("static const float MEAN[NUM_FEATURES] = {" + ", ".join(f"{v:.6f}f" for v in mean) + "};\n")
        f.write("static const float STD[NUM_FEATURES]  = {" + ", ".join(f"{v:.6f}f" for v in std) + "};\n")

    with open("report.txt", "w") as f:
        f.write(f"classes: {lab2id}\nsplit: {how}\ntrain rows: {len(tr)}, test rows: {len(te)}\n"
                f"test accuracy: {acc:.4f}\nconfusion matrix (rows=true):\n{cm}\n{rep}\n{baseline}\n")
    print("wrote model + meta + report.txt")


if __name__ == "__main__":
    main()
