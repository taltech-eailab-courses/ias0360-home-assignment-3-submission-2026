#!/usr/bin/env python3
"""
Evaluate Sub-Application 2 (Cloud-based OCR Wi-Fi Benchmark):
Parses `[OCR] Sending ...` and `[OCR BENCHMARK] ...` entries from sub2_ocr.log,
computes aggregated statistics across all (chunk_size, sleep_ms) combinations,
and outputs per-run CSV, summary CSV, and formatted Markdown tables.
"""

import csv
import re
from collections import defaultdict
from pathlib import Path

import numpy as np

SCRIPT_DIR = Path(__file__).resolve().parent
DEFAULT_LOG_PATH = SCRIPT_DIR / "sub2_ocr.log"
DEFAULT_OUTPUT_DIR = SCRIPT_DIR / "results" / "sub2_ocr"

CHUNK_ORDER = [256, 512, 1024, 2048]
SLEEP_ORDER = [0, 50, 100]
PAYLOAD_BYTES = 10800


def parse_sub2_log(log_path):
    """Parse all OCR benchmark runs from sub2_ocr.log."""
    with open(log_path, "r", encoding="utf-8", errors="replace") as f:
        text = f.read()

    send_pattern = re.compile(
        r"\[OCR\] Sending (\d+) B in (\d+) packets \(chunk=(\d+) B, sleep=(\d+) ms, req_id=([^\)]+)\)"
    )
    bench_pattern = re.compile(
        r"\[OCR BENCHMARK\] chunk=(\d+) B, sleep=(\d+) ms, packets=(\d+), failed=(\d+), time=([\d.]+) ms"
    )

    sends = send_pattern.findall(text)
    benches = bench_pattern.findall(text)

    if len(sends) != len(benches):
        raise RuntimeError(f"Mismatch between Sending ({len(sends)}) and BENCHMARK ({len(benches)}) entries.")

    runs = []
    for idx, (send_m, bench_m) in enumerate(zip(sends, benches), start=1):
        payload_b, send_pkts, send_chunk, send_sleep, req_id = send_m
        chunk_b, sleep_ms, pkts, failed, time_ms = bench_m
        if (send_chunk, send_sleep, send_pkts) != (chunk_b, sleep_ms, pkts):
            raise RuntimeError(f"Config mismatch at run {idx}: {send_m} vs {bench_m}")

        payload_i = int(payload_b)
        time_f = float(time_ms)
        runs.append({
            "run_idx": idx,
            "req_id": req_id,
            "payload_bytes": payload_i,
            "chunk_bytes": int(chunk_b),
            "sleep_ms": int(sleep_ms),
            "packets": int(pkts),
            "failed": int(failed),
            "time_ms": time_f,
            "throughput_kbps": (payload_i / 1024.0) / (time_f / 1000.0),
        })

    return runs


def run_evaluation(log_path=DEFAULT_LOG_PATH, output_dir=DEFAULT_OUTPUT_DIR):
    """Parse sub2_ocr.log and export benchmark summary and per-run tables."""
    output_dir = Path(output_dir)
    output_dir.mkdir(parents=True, exist_ok=True)

    runs = parse_sub2_log(log_path)
    print(f"[Sub-App 2] Parsed {len(runs)} OCR benchmark executions from '{log_path}'.")

    # Write per-run CSV
    runs_csv = output_dir / "ocr_benchmark_runs.csv"
    with open(runs_csv, "w", newline="") as f:
        w = csv.writer(f)
        w.writerow([
            "RunIdx", "RequestID", "PayloadBytes", "ChunkSize (B)",
            "SleepTime (ms)", "Packets", "FailedPackets", "Time (ms)", "Throughput (KB/s)"
        ])
        for r in runs:
            w.writerow([
                r["run_idx"],
                r["req_id"],
                r["payload_bytes"],
                r["chunk_bytes"],
                r["sleep_ms"],
                r["packets"],
                r["failed"],
                f"{r['time_ms']:.2f}",
                f"{r['throughput_kbps']:.2f}",
            ])

    grouped = defaultdict(list)
    for r in runs:
        grouped[(r["chunk_bytes"], r["sleep_ms"])].append(r)

    ordered_keys = []
    for c in CHUNK_ORDER:
        for s in SLEEP_ORDER:
            if (c, s) in grouped:
                ordered_keys.append((c, s))
    for k in sorted(grouped.keys()):
        if k not in ordered_keys:
            ordered_keys.append(k)

    summary_rows = []
    for chunk_b, sleep_ms in ordered_keys:
        items = grouped[(chunk_b, sleep_ms)]
        times = np.array([it["time_ms"] for it in items], dtype=np.float64)
        total_failed = sum(it["failed"] for it in items)
        packets = items[0]["packets"]
        avg_ms = float(np.mean(times))
        std_ms = float(np.std(times, ddof=1)) if len(times) > 1 else 0.0
        min_ms = float(np.min(times))
        max_ms = float(np.max(times))
        throughput_kbps = (PAYLOAD_BYTES / 1024.0) / (avg_ms / 1000.0)
        summary_rows.append({
            "chunk_bytes": chunk_b,
            "sleep_ms": sleep_ms,
            "runs": len(items),
            "packets": packets,
            "failed": total_failed,
            "avg_ms": avg_ms,
            "std_ms": std_ms,
            "min_ms": min_ms,
            "max_ms": max_ms,
            "throughput_kbps": throughput_kbps,
        })

    # Write summary CSV
    summary_csv = output_dir / "ocr_benchmark_summary.csv"
    with open(summary_csv, "w", newline="") as f:
        w = csv.writer(f)
        w.writerow([
            "Chunk Size (B)", "Sleep Time (ms)", "Runs", "Packets",
            "Failed Packets", "Avg Time (ms)", "Std Dev (ms)",
            "Min Time (ms)", "Max Time (ms)", "Avg Throughput (KiB/s)"
        ])
        for row in summary_rows:
            w.writerow([
                row["chunk_bytes"],
                row["sleep_ms"],
                row["runs"],
                row["packets"],
                row["failed"],
                f"{row['avg_ms']:.2f}",
                f"{row['std_ms']:.2f}",
                f"{row['min_ms']:.2f}",
                f"{row['max_ms']:.2f}",
                f"{row['throughput_kbps']:.2f}",
            ])

    # Write summary Markdown
    md_lines = [
        "### Sub-Application 2: Wi-Fi OCR Transmission Benchmark (10,800 B Image)",
        "",
        "| Chunk Size (B) | Sleep Time (ms) | Runs | Packets | Failed | Avg Time (ms) | Std Dev (ms) | Min Time (ms) | Max Time (ms) | Avg Throughput (KiB/s) |",
        "|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|",
    ]
    for row in summary_rows:
        md_lines.append(
            f"| {row['chunk_bytes']} | {row['sleep_ms']} | {row['runs']} | {row['packets']} | "
            f"{row['failed']} | {row['avg_ms']:.2f} | {row['std_ms']:.2f} | "
            f"{row['min_ms']:.2f} | {row['max_ms']:.2f} | {row['throughput_kbps']:.2f} |"
        )

    md_text = "\n".join(md_lines) + "\n"
    with open(output_dir / "ocr_benchmark_summary.md", "w") as f:
        f.write(md_text)

    return {"summary_rows": summary_rows, "summary_md": md_text}


if __name__ == "__main__":
    res = run_evaluation()
    print("\n" + res["summary_md"])
