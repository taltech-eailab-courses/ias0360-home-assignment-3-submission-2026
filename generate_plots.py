#!/usr/bin/env python3
"""
Generate publication-quality vector figures for the Homework 3 IEEE report
from the verified evaluation CSVs under homework3/results/.
"""

import csv
from pathlib import Path

import matplotlib.pyplot as plt
import numpy as np

SCRIPT_DIR = Path(__file__).resolve().parent
RESULTS_DIR = SCRIPT_DIR / "results"
FIG_DIR = RESULTS_DIR / "figures"


def load_sub1_comparison():
    digits, mnist_acc, rt_acc = [], [], []
    with open(RESULTS_DIR / "sub1_digits" / "mnist_vs_realtime_comparison.csv", "r") as f:
        reader = csv.DictReader(f)
        for row in reader:
            if row["Digit (Class)"].isdigit():
                digits.append(int(row["Digit (Class)"]))
                mnist_acc.append(float(row["MNIST Validation Split (%)"]))
                rt_acc.append(float(row["Real-Time Collected Data (%)"]))
    return np.array(digits), np.array(mnist_acc), np.array(rt_acc)


def load_sub2_benchmark():
    data = {}
    with open(RESULTS_DIR / "sub2_ocr" / "ocr_benchmark_summary.csv", "r") as f:
        reader = csv.DictReader(f)
        for row in reader:
            c = int(row["Chunk Size (B)"])
            s = int(row["Sleep Time (ms)"])
            data[(c, s)] = (float(row["Avg Time (ms)"]), float(row["Std Dev (ms)"]))
    return data


def main():
    FIG_DIR.mkdir(parents=True, exist_ok=True)
    plt.rcParams.update({
        "font.family": "serif",
        "font.size": 8.5,
        "axes.titlesize": 9.5,
        "axes.labelsize": 8.5,
        "xtick.labelsize": 8,
        "ytick.labelsize": 8,
        "legend.fontsize": 7.5,
    })

    digits, mnist_acc, rt_acc = load_sub1_comparison()
    ocr_data = load_sub2_benchmark()

    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(7.1, 2.55), dpi=300)

    # Panel (a): Sub-App 1 per-digit accuracy
    w = 0.36
    x = np.arange(len(digits))
    ax1.bar(x - w / 2, mnist_acc, width=w, color="#1f4e79", label="MNIST Validation (N=10,000)")
    ax1.bar(x + w / 2, rt_acc, width=w, color="#c55a11", label="Real-Time Pico 2 W (N=60)")
    ax1.set_xticks(x)
    ax1.set_xticklabels([str(d) for d in digits])
    ax1.set_xlabel("Digit Class")
    ax1.set_ylabel("Accuracy (%)")
    ax1.set_ylim(0, 112)
    ax1.set_title("(a) Sub-App 1: Per-Digit Accuracy")
    ax1.grid(axis="y", linestyle="--", alpha=0.4)
    ax1.legend(loc="upper right", frameon=True)

    # Panel (b): Sub-App 2 OCR benchmark latency
    chunks = [256, 512, 1024, 2048]
    sleeps = [0, 50, 100]
    colors = {0: "#2e75b6", 50: "#ed7d31", 100: "#70ad47"}
    x2 = np.arange(len(chunks))
    w2 = 0.25
    for idx, s in enumerate(sleeps):
        means = [ocr_data[(c, s)][0] / 1000.0 for c in chunks]
        stds = [ocr_data[(c, s)][1] / 1000.0 for c in chunks]
        ax2.bar(
            x2 + (idx - 1) * w2,
            means,
            yerr=stds,
            capsize=2.5,
            width=w2,
            color=colors[s],
            label=f"sleep = {s} ms",
            error_kw={"elinewidth": 0.8},
        )
    ax2.set_xticks(x2)
    ax2.set_xticklabels([f"{c} B" for c in chunks])
    ax2.set_xlabel("HTTP POST Chunk Size")
    ax2.set_ylabel("Total Time (s)")
    ax2.set_ylim(0, 11.8)
    ax2.set_title("(b) Sub-App 2: Cloud OCR Latency (10,800 B)")
    ax2.grid(axis="y", linestyle="--", alpha=0.4)
    ax2.legend(loc="upper right", frameon=True)

    plt.tight_layout(pad=0.8)
    pdf_path = FIG_DIR / "hw3_benchmarks.pdf"
    png_path = FIG_DIR / "hw3_benchmarks.png"
    fig.savefig(pdf_path, bbox_inches="tight")
    fig.savefig(png_path, bbox_inches="tight", dpi=300)
    print(f"Saved figures to '{pdf_path}' and '{png_path}'.")


if __name__ == "__main__":
    main()
