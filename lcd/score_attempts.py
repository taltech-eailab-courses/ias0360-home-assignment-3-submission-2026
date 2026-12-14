"""Summarize the Pico trial from expected,predicted,inference_us CSV rows."""
import csv
import statistics
import sys
from pathlib import Path

with Path(sys.argv[1]).open(newline="") as handle:
    rows = [(int(r["expected"]), int(r["predicted"]),
             int(r["inference_us"]) if r["inference_us"].strip() else None)
            for r in csv.DictReader(handle)]
if len(rows) < 50:
    raise SystemExit(f"At least 50 attempts are required. Found {len(rows)}.")
if any(not (0 <= expected <= 9 and -1 <= predicted <= 9 and (us is None or us >= 0))
       for expected, predicted, us in rows):
    raise SystemExit("Invalid digit or duration.")
rates = {}
for digit in range(10):
    attempts = [predicted for expected, predicted, _ in rows if expected == digit]
    if not attempts:
        print(f"Digit {digit}: no attempts")
        continue
    correct = attempts.count(digit)
    rates[digit] = correct / len(attempts)
    print(f"Digit {digit}: {correct}/{len(attempts)} ({rates[digit]:.1%})")
total = sum(expected == predicted for expected, predicted, _ in rows)
print(f"Overall: {total}/{len(rows)} ({total / len(rows):.1%})")
print("Lowest observed recall:", ", ".join(str(d) for d in rates if rates[d] == min(rates.values())))
timings = [us for _, _, us in rows if us is not None]
if timings:
    print(f"Average inference time: {statistics.mean(timings) / 1000:.2f} ms "
          f"({len(timings)} of {len(rows)} attempts timed)")
else:
    print("Inference time: no timings recorded")
