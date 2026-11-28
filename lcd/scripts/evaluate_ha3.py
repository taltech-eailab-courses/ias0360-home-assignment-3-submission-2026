#!/usr/bin/env python3
"""End-to-end hardware evaluation for IAS0360 HA3 on Raspberry Pi Pico W.

Runs over USB serial (/dev/pico inside VM or /dev/cu.usbmodem* on macOS):
1. Queries Application 1 (digit_recognition) VTOR, tensor arena, and flash offset.
2. Streams >=50 (100 total: 10 own touchscreen digits + 90 held-out MNIST test digits)
   real-time samples to Application 1 on RP2040, recording latency, scores, per-class
   accuracy, and confusion matrix.
3. Triggers bare-metal context switch App 1 -> App 2 (letter_recognition), verifies
   App 2 VTOR and SD card mount.
4. Runs SD card temporary-storage chunk benchmark (256, 512, 1024, 2048 B).
5. If Wi-Fi is connected, runs live chunked HTTP POST benchmark against /api/v1/ocr_chunked
   across chunk sizes {256, 512, 1024, 2048} and sleep intervals {0, 50, 100, 250} ms.
6. Triggers bare-metal context switch App 2 -> App 1 (LOGOUT) and verifies App 1 recovery.
"""

import argparse
import csv
import json
import time
from pathlib import Path

import serial


def wait_for_port(port_candidates, timeout_s=15.0):
    deadline = time.time() + timeout_s
    while time.time() < deadline:
        for p in port_candidates:
            if Path(p).exists():
                time.sleep(0.6)
                return p
        time.sleep(0.25)
    raise RuntimeError(f"Serial port did not appear within {timeout_s}s: {port_candidates}")


def send_cmd(ser, cmd, expect_prefix, timeout_s=15.0):
    ser.reset_input_buffer()
    ser.write((cmd + "\n").encode("ascii"))
    ser.flush()
    deadline = time.time() + timeout_s
    lines = []
    while time.time() < deadline:
        raw = ser.readline()
        if not raw:
            continue
        line = raw.decode("ascii", "replace").strip()
        if not line:
            continue
        lines.append(line)
        if line.startswith(expect_prefix):
            return line, lines
    raise RuntimeError(f"Timeout waiting for '{expect_prefix}' after '{cmd}'. Got: {lines[-5:]}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", default="/dev/pico")
    parser.add_argument("--samples", type=Path, required=True, help="CSV: label,source,p0..p783")
    parser.add_argument("--out-dir", type=Path, required=True)
    parser.add_argument("--run-http", action="store_true", help="Run BENCH_HTTP if Wi-Fi is up")
    parser.add_argument("--http-trials", type=int, default=3)
    args = parser.parse_args()

    args.out_dir.mkdir(parents=True, exist_ok=True)
    ports = [args.port, "/dev/ttyACM0", "/dev/ttyACM1"]

    port = wait_for_port(ports)
    print(f"[1/5] Connecting to Application 1 on {port}...")
    results = {
        "app1_info": None,
        "realtime_eval": {},
        "context_switch": {},
        "sd_benchmark": [],
        "http_benchmark": [],
        "app1_return_info": None,
    }

    rows = []
    with args.samples.open("r", encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if not line or line.startswith("#"):
                continue
            parts = line.split(",", 2)
            rows.append((int(parts[0]), parts[1], parts[2]))

    with serial.Serial(port, 115200, timeout=2.0) as ser:
        ser.dtr = True
        ser.rts = True
        time.sleep(1.0)
        info_line, _ = send_cmd(ser, "INFO", "APP1_READY,")
        print("  ", info_line)
        results["app1_info"] = info_line

        print(f"[2/5] Running {len(rows)} real-time RP2040 digit inferences...")
        sample_records = []
        confusion = [[0] * 10 for _ in range(10)]
        t_wall_start = time.time()
        for idx, (label, source, pixel_csv) in enumerate(rows):
            reply, _ = send_cmd(ser, f"EVAL,{pixel_csv}", ("OK,", "ERROR,"), timeout_s=10.0)
            if reply.startswith("ERROR,"):
                raise RuntimeError(f"Sample {idx} failed: {reply}")
            fields = reply.split(",")
            pred = int(fields[1])
            infer_us = int(fields[2])
            scores = [float(x) for x in fields[3:13]]
            confusion[label][pred] += 1
            sample_records.append({
                "index": idx,
                "source": source,
                "label": label,
                "predicted": pred,
                "correct": int(pred == label),
                "inference_us": infer_us,
                "confidence": scores[pred],
                "true_class_score": scores[label],
                "scores": scores,
            })
        wall_s = time.time() - t_wall_start

        total = len(sample_records)
        correct = sum(r["correct"] for r in sample_records)
        own_recs = [r for r in sample_records if r["source"] == "own_touchscreen"]
        mnist_recs = [r for r in sample_records if r["source"] != "own_touchscreen"]
        avg_ms = sum(r["inference_us"] for r in sample_records) / total / 1000.0
        min_ms = min(r["inference_us"] for r in sample_records) / 1000.0
        max_ms = max(r["inference_us"] for r in sample_records) / 1000.0

        per_digit = {}
        for d in range(10):
            d_recs = [r for r in sample_records if r["label"] == d]
            d_corr = sum(r["correct"] for r in d_recs)
            d_conf = sum(r["true_class_score"] for r in d_recs) / len(d_recs) if d_recs else 0.0
            per_digit[str(d)] = {
                "count": len(d_recs),
                "correct": d_corr,
                "accuracy": round(d_corr / len(d_recs), 4) if d_recs else 0.0,
                "mean_true_prob": round(d_conf, 4),
            }

        results["realtime_eval"] = {
            "total_samples": total,
            "correct_samples": correct,
            "accuracy": round(correct / total, 4),
            "own_touchscreen_correct": sum(r["correct"] for r in own_recs),
            "own_touchscreen_total": len(own_recs),
            "heldout_correct": sum(r["correct"] for r in mnist_recs),
            "heldout_total": len(mnist_recs),
            "avg_inference_ms": round(avg_ms, 3),
            "min_inference_ms": round(min_ms, 3),
            "max_inference_ms": round(max_ms, 3),
            "wall_time_s": round(wall_s, 2),
            "per_digit": per_digit,
            "confusion_matrix": confusion,
            "samples": sample_records,
        }
        print(f"   Accuracy: {correct}/{total} ({100.0 * correct / total:.1f}%), avg {avg_ms:.2f} ms")
        (args.out_dir / "pico_ha3_hardware_eval.json").write_text(
            json.dumps(results, indent=2), encoding="utf-8"
        )

        print("[3/5] Triggering context switch App 1 -> App 2 (JUMP)...")
        t_jump0 = time.time()
        ser.write(b"JUMP\n")
        ser.flush()
        jump_lines = []
        deadline = time.time() + 6.0
        while time.time() < deadline:
            try:
                raw = ser.readline()
            except serial.SerialException:
                break
            if not raw:
                continue
            line = raw.decode("ascii", "replace").strip()
            if line:
                jump_lines.append(line)
                print("  ", line)
            if line.startswith("Jumping to image"):
                break

    # Wait for USB CDC re-enumeration in Application 2
    time.sleep(2.5)
    port2 = wait_for_port(ports, timeout_s=20.0)
    t_reenum_s = time.time() - t_jump0
    results["context_switch"]["app1_to_app2_lines"] = jump_lines
    results["context_switch"]["app1_to_app2_usb_ready_s"] = round(t_reenum_s, 3)

    with serial.Serial(port2, 115200, timeout=2.0) as ser2:
        ser2.dtr = True
        ser2.rts = True
        # Drain any boot lines; wait if App 2 is finishing Wi-Fi attempt
        app2_info = None
        deadline = time.time() + 35.0
        while time.time() < deadline:
            ser2.write(b"\nINFO\n")
            ser2.flush()
            t_wait = time.time() + 2.0
            while time.time() < t_wait:
                raw = ser2.readline()
                if not raw:
                    continue
                line = raw.decode("ascii", "replace").strip()
                if line:
                    print("  ", line)
                if line.startswith("APP2_READY,"):
                    app2_info = line
                    break
            if app2_info:
                break
        if not app2_info:
            raise RuntimeError("Application 2 did not respond to INFO")
        results["app2_info"] = app2_info

        print("[4/5] Running physical SD card chunk benchmark (BENCH_SD)...")
        ser2.reset_input_buffer()
        ser2.write(b"BENCH_SD\n")
        ser2.flush()
        sd_rows = []
        deadline = time.time() + 30.0
        while time.time() < deadline:
            raw = ser2.readline()
            if not raw:
                continue
            line = raw.decode("ascii", "replace").strip()
            if not line:
                continue
            print("  ", line)
            if line.startswith("SD_CSV,"):
                f = line.split(",")
                sd_rows.append({
                    "chunk_size": int(f[1]),
                    "packets": int(f[2]),
                    "sd_write_ms": float(f[3]),
                    "sd_read_ms": float(f[4]),
                    "verified": int(f[5]),
                })
            elif line.startswith("SD_BENCH_END"):
                break
        results["sd_benchmark"] = sd_rows

        wifi_up = "wifi_up=1" in app2_info
        if args.run_http and wifi_up:
            print(f"[4b/5] Running live Wi-Fi chunked HTTP benchmark ({args.http_trials} trials/cell)...")
            ser2.reset_input_buffer()
            ser2.write(f"BENCH_HTTP,{args.http_trials}\n".encode("ascii"))
            ser2.flush()
            http_rows = []
            deadline = time.time() + 600.0
            while time.time() < deadline:
                raw = ser2.readline()
                if not raw:
                    continue
                line = raw.decode("ascii", "replace").strip()
                if not line:
                    continue
                if line.startswith(("HTTP_BENCH_", "HTTP_CSV,", "Packet ", "Failed:")):
                    print("  ", line)
                if line.startswith("HTTP_CSV,"):
                    f = line.split(",", 9)
                    http_rows.append({
                        "trial": int(f[1]),
                        "chunk_size": int(f[2]),
                        "sleep_ms": int(f[3]),
                        "packets": int(f[4]),
                        "sd_write_ms": float(f[5]),
                        "request_ms": float(f[6]),
                        "failed_packets": int(f[7]),
                        "ok": int(f[8]),
                        "ocr_text": f[9],
                    })
                elif line.startswith("HTTP_BENCH_END"):
                    break
            results["http_benchmark"] = http_rows
        else:
            print(f"[4b/5] Skipping live HTTP benchmark (wifi_up={wifi_up}, run_http={args.run_http})")

        print("[5/5] Triggering context switch App 2 -> App 1 (LOGOUT)...")
        t_back0 = time.time()
        ser2.write(b"LOGOUT\n")
        ser2.flush()
        back_lines = []
        deadline = time.time() + 4.0
        while time.time() < deadline:
            try:
                raw = ser2.readline()
            except serial.SerialException:
                break
            if not raw:
                continue
            line = raw.decode("ascii", "replace").strip()
            if line:
                back_lines.append(line)
                print("  ", line)
            if line.startswith("Jumping to image"):
                break

    time.sleep(2.5)
    port3 = wait_for_port(ports, timeout_s=20.0)
    results["context_switch"]["app2_to_app1_lines"] = back_lines
    results["context_switch"]["app2_to_app1_usb_ready_s"] = round(time.time() - t_back0, 3)

    with serial.Serial(port3, 115200, timeout=2.0) as ser3:
        ser3.dtr = True
        ser3.rts = True
        time.sleep(1.0)
        ret_info, _ = send_cmd(ser3, "INFO", "APP1_READY,")
        print("   Returned to App 1:", ret_info)
        results["app1_return_info"] = ret_info

    out_json = args.out_dir / "pico_ha3_hardware_eval.json"
    out_json.write_text(json.dumps(results, indent=2), encoding="utf-8")
    print(f"Saved hardware evaluation results to {out_json}")

    if results["http_benchmark"]:
        csv_path = args.out_dir / "pico_http_chunk_benchmark.csv"
        with csv_path.open("w", newline="", encoding="utf-8") as cf:
            w = csv.DictWriter(cf, fieldnames=list(results["http_benchmark"][0].keys()))
            w.writeheader()
            w.writerows(results["http_benchmark"])
        print(f"Saved HTTP CSV to {csv_path}")


if __name__ == "__main__":
    main()
