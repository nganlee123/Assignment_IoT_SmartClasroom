"""Danh gia 'that' hon: Leave-One-Session-Out cross-validation (khong can TensorFlow).
Moi lan giu 1 session de test, huan luyen tren cac session con lai -> lap cho tat ca session.
Chay:  python cv_eval.py            (doc data/sensor_data.csv)
"""
import sys, numpy as np, pandas as pd
from sklearn.neural_network import MLPClassifier
from sklearn.preprocessing import StandardScaler
from sklearn.metrics import confusion_matrix, classification_report, accuracy_score

CSV = sys.argv[1] if len(sys.argv) > 1 else "data/sensor_data_synthetic.csv"
F = ["temp", "hum", "light", "dist"]
df = pd.read_csv(CSV)
X, y, g = df[F].values, df["label"].values, df["session"].values
labels = sorted(df.label.unique())
# Moi fold: giu lai session thu k cua MOI lop lam test (dam bao lop nao cung co mat o train va test)
by_class = {l: sorted(set(g[y == l])) for l in labels}
nfold = min(len(v) for v in by_class.values())
if nfold < 2:
    raise SystemExit("Can >= 2 session moi lop (khuyen nghi >= 3)")
pred = np.empty(len(y), dtype=object)
for k in range(nfold):
    held = {by_class[l][k] for l in labels}
    te = np.isin(g, list(held)); tr = ~te
    sc = StandardScaler().fit(X[tr])
    m = MLPClassifier((16, 8), max_iter=800, random_state=1).fit(sc.transform(X[tr]), y[tr])
    pred[te] = m.predict(sc.transform(X[te]))
print(f"{nfold}-fold, moi fold giu 1 session/lop. accuracy = {accuracy_score(y, pred):.3f}")
print(confusion_matrix(y, pred, labels=labels)); print(labels)
print(classification_report(y, pred, labels=labels, zero_division=0))