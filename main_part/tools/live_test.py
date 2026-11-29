"""HW3 live test: N real-time gestures on the Pico, with accuracy statistics.

Pairs with hw3/firmware (flash its main.uf2 first).

    python tools/live_test.py --ping          # connection check
    python tools/live_test.py                 # 52 trials, 13 per class
    python tools/live_test.py -n 15           # 15 per class
    python tools/live_test.py --stats results/live_test.csv   # re-print stats

For each trial the script says which gesture to draw, waits for Enter, sends
a trigger to the Pico (LED blue 1 s, green 2.1 s = draw the gesture), reads the
RESULT line and logs expected / predicted. Every trial is appended to
results/live_test.csv right away, so a crash loses nothing. Type r at the
prompt to skip a trial where you made a mistake (not counted), q to quit.
"""

import argparse
import csv
import random
import sys
import time
from pathlib import Path

import serial

CLASSES = ["negative", "ring", "slope", "wing"]
OUT = Path(__file__).resolve().parent.parent / "results" / "live_test.csv"
FIELDS = ["trial", "expected", "predicted", "correct",
          "p_negative", "p_ring", "p_slope", "p_wing", "pre_ms", "inf_ms"]


def open_port(port):
    ser = serial.Serial(port, 115200, timeout=0.5)
    time.sleep(0.3)
    ser.reset_input_buffer()
    return ser


def ping(ser):
    ser.reset_input_buffer()
    ser.write(b"p")
    end = time.time() + 2
    while time.time() < end:
        if ser.readline().decode(errors="replace").strip() == "PONG":
            return True
    return False


def run_trial(ser):
    """Send the trigger, return the parsed RESULT fields or None on timeout."""
    ser.reset_input_buffer()
    ser.write(b"g")
    end = time.time() + 10
    while time.time() < end:
        line = ser.readline().decode(errors="replace").strip()
        if line.startswith("RESULT"):
            f = line.split()
            return f[1], [float(x) for x in f[2:6]], float(f[6]), float(f[7])
    return None


def stats(rows):
    n = len(rows)
    ok = sum(r["correct"] == "1" for r in rows)
    print(f"\nOverall: {ok}/{n} correct = {100 * ok / n:.1f} %")
    print("\nPer class (expected -> correct / tries):")
    worst, worst_acc = None, 2
    for c in CLASSES:
        sub = [r for r in rows if r["expected"] == c]
        if not sub:
            continue
        k = sum(r["correct"] == "1" for r in sub)
        acc = k / len(sub)
        print(f"  {c:9s} {k:3d}/{len(sub):3d}  {100 * acc:5.1f} %")
        if acc < worst_acc:
            worst, worst_acc = c, acc
    print(f"Worst predicted pattern: {worst} ({100 * worst_acc:.1f} %)")
    print("\nConfusion matrix (rows expected, columns predicted):")
    print("  " + " " * 9 + "".join(f"{c:>10s}" for c in CLASSES))
    for e in CLASSES:
        cnt = [sum(r["expected"] == e and r["predicted"] == p for r in rows) for p in CLASSES]
        print(f"  {e:9s}" + "".join(f"{x:10d}" for x in cnt))
    pre = sum(float(r["pre_ms"]) for r in rows) / n
    inf = sum(float(r["inf_ms"]) for r in rows) / n
    print(f"\nAverage on the Pico: preprocessing {pre:.1f} ms, inference {inf:.2f} ms")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("-n", type=int, default=13, help="trials per class")
    ap.add_argument("--port", default="/dev/ttyACM0")
    ap.add_argument("--ping", action="store_true")
    ap.add_argument("--stats", metavar="CSV", help="only print statistics of a CSV")
    ap.add_argument("--only", choices=CLASSES, help="practice: only this class")
    ap.add_argument("--out", help="log file (default results/live_test.csv)")
    ap.add_argument("--seed", type=int, default=1)
    args = ap.parse_args()

    if args.stats:
        with open(args.stats) as f:
            stats(list(csv.DictReader(f)))
        return

    ser = open_port(args.port)
    if args.ping:
        print("Pico answers" if ping(ser) else "no answer from the Pico")
        return
    if not ping(ser):
        sys.exit("no answer from the Pico (is hw3/firmware/build/main.uf2 flashed?)")

    # Balanced schedule in random order, so the user cannot anticipate it.
    plan = [c for c in (CLASSES if not args.only else [args.only]) for _ in range(args.n)]
    random.Random(args.seed).shuffle(plan)

    out = Path(args.out) if args.out else OUT
    out.parent.mkdir(exist_ok=True)
    new = not out.exists()
    rows = []
    with open(out, "a", newline="") as f:
        w = csv.DictWriter(f, FIELDS)
        if new:
            w.writeheader()
        i = 0
        while i < len(plan):
            exp = plan[i]
            ans = input(f"\nTrial {i + 1}/{len(plan)}: draw  >>> {exp.upper()} <<<  "
                        f"(Enter = go, r = skip, q = quit) ").strip().lower()
            if ans == "q":
                break
            if ans == "r":
                plan.append(plan.pop(i))   # try this class again later
                continue
            res = run_trial(ser)
            if res is None:
                print("  no result from the Pico, try again")
                continue
            pred, probs, pre, inf = res
            ok = pred == exp
            print(f"  predicted {pred:9s} {'OK' if ok else 'WRONG'}   "
                  f"({', '.join(f'{p:.2f}' for p in probs)})")
            row = dict(trial=i + 1, expected=exp, predicted=pred, correct=int(ok),
                       p_negative=probs[0], p_ring=probs[1], p_slope=probs[2],
                       p_wing=probs[3], pre_ms=pre, inf_ms=inf)
            w.writerow(row)
            f.flush()
            rows.append({k: str(v) for k, v in row.items()})
            i += 1

    if rows:
        stats(rows)


if __name__ == "__main__":
    main()
