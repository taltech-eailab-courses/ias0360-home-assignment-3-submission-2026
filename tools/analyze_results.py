#!/usr/bin/env python3
"""Validate and summarize the 100 live H3 digit attempts."""
import argparse
from collections import Counter
import csv
import json
from pathlib import Path
import statistics

COLUMNS = (
    "attempt", "expected_digit", "predicted_digit", "correct",
    "inference_us", "inference_error",
)


def summarize(path):
    counts = [Counter() for _ in range(10)]
    durations = []
    with path.open(encoding="utf-8-sig", newline="") as stream:
        table = csv.DictReader(stream)
        if table.fieldnames != list(COLUMNS):
            raise ValueError("unexpected results.csv header")
        rows = list(table)
    if len(rows) != 100:
        raise ValueError(f"expected 100 attempts, found {len(rows)}")
    for sample, row in enumerate(rows, start=1):
        if set(row) != set(COLUMNS):
            raise ValueError(f"invalid CSV fields at attempt {sample}")
        number, expected, predicted, correct, micros, error = (
            int(row[column]) for column in COLUMNS
        )
        if (
            number != sample
            or expected != (sample - 1) % 10
            or not -1 <= predicted <= 9
            or correct != int(expected == predicted)
            or error != int(predicted == -1)
            or micros < 0
        ):
            raise ValueError(f"inconsistent record at attempt {sample}")
        counts[expected][predicted] += 1
        if not error:
            durations.append(micros)
    hits = [bucket[label] for label, bucket in enumerate(counts)]
    confusions = Counter({
        (expected, predicted): count
        for expected, bucket in enumerate(counts)
        for predicted, count in bucket.items()
        if predicted != expected and predicted >= 0
    })
    latency = None
    if durations:
        latency = {
            "count": len(durations),
            "mean": statistics.mean(durations),
            "median": statistics.median(durations),
            "min": min(durations),
            "max": max(durations),
        }
    return {
        "attempts": 100,
        "correct": sum(hits),
        "accuracy_percent": float(sum(hits)),
        "per_digit": [
            {
                "digit": label,
                "correct": hits[label],
                "attempts": sum(bucket.values()),
                "predictions": dict(sorted(bucket.items())),
            }
            for label, bucket in enumerate(counts)
        ],
        "worst_digits": [label for label, hit in enumerate(hits) if hit == min(hits)],
        "confusions": [
            {"expected": expected, "predicted": predicted, "count": count}
            for (expected, predicted), count in confusions.most_common()
        ],
        "inference_errors": 100 - len(durations),
        "inference_latency_us": latency,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("results_csv", type=Path)
    args = parser.parse_args()
    try:
        print(json.dumps(summarize(args.results_csv), indent=2))
    except (OSError, TypeError, ValueError) as error:
        parser.exit(1, f"Invalid measurement: {error}\n")


if __name__ == "__main__":
    main()
