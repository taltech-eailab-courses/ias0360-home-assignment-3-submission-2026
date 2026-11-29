"""Live accuracy test for gesture_recognition_test.

Tells which gesture to perform next, reads the prediction from the serial
console and writes docs/live_results.csv plus a summary.

usage: python3 tools/live_stats.py [/dev/ttyACM0] [rounds]
"""
import csv
import os
import random
import sys
import termios

LABELS = ["Negative (Static)", "Ring (Circle)", "Slope (L-shape)", "Wing (W-shape)"]
NAMES = ["negative", "ring", "slope", "wing"]

port = sys.argv[1] if len(sys.argv) > 1 else "/dev/ttyACM0"
rounds = int(sys.argv[2]) if len(sys.argv) > 2 else 13

order = []
for _ in range(rounds):
    order += random.sample(range(4), 4)

fd = os.open(port, os.O_RDWR | os.O_NOCTTY)
attrs = termios.tcgetattr(fd)
attrs[3] &= ~(termios.ECHO | termios.ICANON)
termios.tcsetattr(fd, termios.TCSANOW, attrs)
serial = os.fdopen(fd, "r", errors="replace")

results = []
print(f"{len(order)} gestures. Hold the board screen down, draw in a vertical plane.")
print(f"\n[1/{len(order)}] NEXT: {NAMES[order[0]].upper()}")
for line in serial:
    line = line.strip()
    if line.startswith("Perform a gesture"):
        print("  GO!")
    if not line.startswith("Gesture: "):
        continue
    label = line[len("Gesture: "):]
    if label not in LABELS:
        continue
    expected, predicted = order[len(results)], LABELS.index(label)
    results.append((expected, predicted))
    print(f"  expected {NAMES[expected]:8} predicted {NAMES[predicted]:8} {'ok' if expected == predicted else 'WRONG'}")
    if len(results) == len(order):
        break
    print(f"\n[{len(results) + 1}/{len(order)}] NEXT: {NAMES[order[len(results)]].upper()}")

os.makedirs("docs", exist_ok=True)
with open("docs/live_results.csv", "w", newline="") as f:
    writer = csv.writer(f)
    writer.writerow(["attempt", "expected", "predicted"])
    for i, (e, p) in enumerate(results, 1):
        writer.writerow([i, NAMES[e], NAMES[p]])

correct = sum(e == p for e, p in results)
print(f"\nCorrect: {correct}/{len(results)} = {100 * correct / len(results):.1f} %")
print("class      correct/total")
for c in range(4):
    total = sum(e == c for e, _ in results)
    ok = sum(e == c and p == c for e, p in results)
    print(f"{NAMES[c]:10} {ok}/{total}")
print("confusion matrix (rows = expected, columns = predicted)")
print(" " * 10 + "".join(f"{n:>9}" for n in NAMES))
for c in range(4):
    print(f"{NAMES[c]:10}" + "".join(f"{sum(e == c and p == q for e, p in results):9}" for q in range(4)))
