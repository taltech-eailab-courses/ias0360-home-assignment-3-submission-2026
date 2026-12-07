#!/usr/bin/env python3
"""
Combined runner for Homework 3 log and model evaluations.
Executes Sub-Application 1 (MNIST + Pico 2 W digit log evaluation) and
Sub-Application 2 (Wi-Fi OCR chunk/sleep benchmark), then writes a consolidated
REPORT_TABLES.md inside homework3/results/.
"""

from pathlib import Path

import evaluate_sub1_digits
import evaluate_sub2_ocr

SCRIPT_DIR = Path(__file__).resolve().parent
RESULTS_DIR = SCRIPT_DIR / "results"


def main():
    RESULTS_DIR.mkdir(parents=True, exist_ok=True)

    sub1 = evaluate_sub1_digits.run_evaluation()
    sub2 = evaluate_sub2_ocr.run_evaluation()

    report_md = "\n".join([
        "# Homework 3 Evaluation & Benchmark Tables",
        "",
        "## Sub-Application 1: Digit Recognition (MNIST Validation Split vs. Real-Time Pico 2 W Data)",
        "",
        sub1["comparison_md"],
        sub1["mnist_cm_md"],
        sub1["rt_cm_md"],
        "## Sub-Application 2: Cloud OCR Transmission Benchmark",
        "",
        sub2["summary_md"],
    ])

    report_path = RESULTS_DIR / "REPORT_TABLES.md"
    with open(report_path, "w") as f:
        f.write(report_md)

    print(f"\n[Done] Consolidated report tables written to '{report_path}'.")
    print("\n" + report_md)


if __name__ == "__main__":
    main()
