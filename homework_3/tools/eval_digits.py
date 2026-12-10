#!/usr/bin/env python3
"""Log Pico digit predictions with true labels, then print statistics."""
import csv, re, sys, time
import serial

PORT, BAUD, OUT = "/dev/ttyACM0", 115200, "digit_results.csv"
pred_re = re.compile(r"PRED,(-?\d+),latency_us,(\d+)")

rows = []
print("Draw a digit, press ENTER on the Pico, then type the TRUE digit here.")
print("Empty line = discard (bad touch). q = finish.\n")

ser = None
while True:
    try:
        if ser is None:
            ser = serial.Serial(PORT, BAUD, timeout=1)
        line = ser.readline().decode(errors="ignore").strip()
    except (serial.SerialException, OSError):
        ser = None; time.sleep(1); continue
    m = pred_re.search(line)
    if not m:
        continue
    pred, lat = int(m.group(1)), int(m.group(2))
    ans = input(f"[{len(rows)+1}] predicted {pred} -> true digit? ").strip().lower()
    if ans == "q":
        break
    if ans.isdigit() and 0 <= int(ans) <= 9:
        rows.append((int(ans), pred, lat))
    else:
        print("   discarded")

with open(OUT, "w", newline="") as f:
    w = csv.writer(f); w.writerow(["true", "pred", "latency_us"]); w.writerows(rows)

n = len(rows)
if n == 0:
    sys.exit("No samples.")
correct = sum(t == p for t, p, _ in rows)
print(f"\nOverall: {correct}/{n} correct ({100*correct/n:.1f}%)")
print(f"Mean latency: {sum(l for *_, l in rows)/n/1000:.1f} ms\n")
print("digit  attempts  correct  accuracy")
worst = None
for d in range(10):
    a = [r for r in rows if r[0] == d]
    c = sum(1 for r in a if r[1] == d)
    acc = c / len(a) if a else None
    print(f"  {d}      {len(a):3d}      {c:3d}    {'-' if acc is None else f'{100*acc:5.1f}%'}")
    if acc is not None and (worst is None or acc < worst[1]):
        worst = (d, acc)
if worst:
    print(f"\nWorst class: {worst[0]} ({100*worst[1]:.0f}% correct)")
print("\nConfusion matrix (rows = true, cols = predicted):")
print("     " + " ".join(f"{p:3d}" for p in range(10)))
for t in range(10):
    print(f"  {t}: " + " ".join(f"{sum(1 for r in rows if r[0]==t and r[1]==p):3d}" for p in range(10)))
print(f"\nSaved to {OUT}")