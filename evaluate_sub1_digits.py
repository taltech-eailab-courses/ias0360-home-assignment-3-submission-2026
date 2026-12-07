#!/usr/bin/env python3
"""
Evaluate Sub-Application 1 (Digit Recognition):
1. Re-trains the Homework 2 winning model configuration
   (Flatten -> Dense(80, ELU) -> Dense(60, ELU) -> Dense(10, Softmax),
    RMSprop lr=0.0007, rho=0.9, epochs=15, batch_size=64, seed=50)
   on MNIST and computes overall accuracy, per-digit accuracy, and confusion matrix.
2. Also evaluates the deployed INT8 TFLite model from Homework 2 (if present) on
   both MNIST test/validation split and the 28x28 inputs extracted from sub1_digits.log.
3. Parses real-time Pico 2 W results from sub1_digits.log, computes per-digit accuracy,
   total accuracy, confusion matrix, latency, and confidence metrics, and generates
   comparison tables between MNIST validation split and real-time collected data.
"""

import csv
import json
import os
import re
import sys
from pathlib import Path

import numpy as np
import tensorflow as tf
from sklearn.metrics import confusion_matrix

SCRIPT_DIR = Path(__file__).resolve().parent
REPO_ROOT = SCRIPT_DIR.parent
HW2_DIR = REPO_ROOT / "homework2"
DEFAULT_LOG_PATH = SCRIPT_DIR / "sub1_digits.log"
DEFAULT_TFLITE_PATH = HW2_DIR / "models" / "baseline_optimized_quantized" / "model.tflite"
DEFAULT_OUTPUT_DIR = SCRIPT_DIR / "results" / "sub1_digits"

# Verified true drawn digit sequence across the 15 attempts (60 boxes total):
# Attempts cycle through 0-9 plus 0, 1 (5 full 12-box cycles = 60 samples).
DRAWN_CYCLE_12 = [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 0, 1]

if str(HW2_DIR) not in sys.path:
    sys.path.insert(0, str(HW2_DIR))
from model import build_baseline_model  # noqa: E402


def compute_per_digit_metrics(y_true, y_pred, num_classes=10):
    """Compute per-class accuracy, correct count, and support for digits 0-9."""
    rows = []
    for digit in range(num_classes):
        mask = y_true == digit
        support = int(np.sum(mask))
        correct = int(np.sum(y_pred[mask] == digit)) if support > 0 else 0
        acc_pct = (correct / support * 100.0) if support > 0 else None
        rows.append({
            "digit": digit,
            "correct": correct,
            "total": support,
            "accuracy_pct": acc_pct,
        })
    return rows


def format_confusion_matrix_md(cm, title):
    """Format a 10x10 confusion matrix (rows=True, cols=Predicted) as Markdown."""
    lines = [f"### {title}", ""]
    header = "| True \\ Pred | " + " | ".join(str(d) for d in range(10)) + " | Support | Recall (%) |"
    sep = "|---" + "|---:" * 12 + "|"
    lines.append(header)
    lines.append(sep)
    for d in range(10):
        row_vals = cm[d]
        support = int(np.sum(row_vals))
        recall = f"{(row_vals[d] / support * 100.0):.2f}%" if support > 0 else "N/A"
        cells = " | ".join(str(int(v)) for v in row_vals)
        lines.append(f"| **{d}** | {cells} | {support} | {recall} |")
    return "\n".join(lines) + "\n"


def save_confusion_matrix_csv(cm, path):
    """Write a 10x10 confusion matrix to CSV."""
    with open(path, "w", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(["True\\Predicted"] + [str(d) for d in range(10)] + ["Support", "Accuracy (%)"])
        for d in range(10):
            row = [int(v) for v in cm[d]]
            support = sum(row)
            acc = round(row[d] / support * 100.0, 2) if support > 0 else ""
            writer.writerow([d] + row + [support, acc])


def train_and_evaluate_mnist():
    """Train Trial 8 baseline MLP config and evaluate on MNIST holdout split."""
    (x_train, y_train), (x_test, y_test) = tf.keras.datasets.mnist.load_data()
    x_train = (x_train / 255.0).astype(np.float32)
    x_test = (x_test / 255.0).astype(np.float32)

    tf.keras.backend.clear_session()
    tf.random.set_seed(50)  # 42 + cfg_id (8) from homework2/accuracy_optimization.py
    np.random.seed(50)

    model = build_baseline_model(input_shape=(28, 28), num_classes=10)
    optimizer = tf.keras.optimizers.RMSprop(learning_rate=0.0007, rho=0.9)
    model.compile(
        optimizer=optimizer,
        loss="sparse_categorical_crossentropy",
        metrics=["accuracy"],
    )

    history = model.fit(
        x_train,
        y_train,
        epochs=15,
        batch_size=64,
        validation_split=0.1,
        verbose=0,
    )

    test_loss, test_acc = model.evaluate(x_test, y_test, verbose=0)
    probs = model.predict(x_test, verbose=0)
    y_pred = np.argmax(probs, axis=1)

    return {
        "model": model,
        "x_test": x_test,
        "y_test": y_test,
        "y_pred": y_pred,
        "test_loss": float(test_loss),
        "test_accuracy_pct": float(test_acc * 100.0),
        "train_final_acc_pct": float(history.history["accuracy"][-1] * 100.0),
        "train_val_split_acc_pct": float(history.history["val_accuracy"][-1] * 100.0),
        "cm": confusion_matrix(y_test, y_pred, labels=list(range(10))),
        "per_digit": compute_per_digit_metrics(y_test, y_pred),
    }


def evaluate_tflite_int8(tflite_path, images_float_01):
    """Run INT8 TFLite FlatBuffer inference on normalized float32 [0, 1] images."""
    interpreter = tf.lite.Interpreter(model_path=str(tflite_path))
    interpreter.allocate_tensors()
    in_det = interpreter.get_input_details()[0]
    out_det = interpreter.get_output_details()[0]

    in_scale, in_zp = in_det["quantization"]
    out_scale, out_zp = out_det["quantization"]

    preds = []
    confs = []
    for img in images_float_01:
        if in_det["dtype"] == np.int8:
            q_in = np.round(img / in_scale + in_zp).astype(np.int8)
            inp = np.expand_dims(q_in, axis=0)
        else:
            inp = np.expand_dims(img.astype(np.float32), axis=0)

        interpreter.set_tensor(in_det["index"], inp)
        interpreter.invoke()
        raw_out = interpreter.get_tensor(out_det["index"])[0]
        if out_det["dtype"] == np.int8:
            probs = (raw_out.astype(np.float32) - out_zp) * out_scale
        else:
            probs = raw_out.astype(np.float32)
        pred_cls = int(np.argmax(probs))
        preds.append(pred_cls)
        confs.append(float(probs[pred_cls] * 100.0))

    return np.array(preds, dtype=np.int32), np.array(confs, dtype=np.float32)


def parse_sub1_log(log_path):
    """Parse attempts, 28x28 bitmaps, and Box prediction lines from sub1_digits.log."""
    with open(log_path, "r", encoding="utf-8") as f:
        lines = [line.rstrip("\r\n").replace("\u200a", " ") for line in f]

    box_pattern = re.compile(
        r"Box (\d+): Expected=(\d+), Predicted=(\d+) \(conf=([\d.]+)%, latency=([\d.]+) ms\)"
    )

    samples = []
    current_attempt = 0
    current_grids = {}
    i = 0

    while i < len(lines):
        line = lines[i]
        input_match = re.match(r"Input (\d+) \(28x28\):", line)
        if input_match:
            box_idx = int(input_match.group(1))
            grid = np.zeros((28, 28), dtype=np.float32)
            for r in range(28):
                row_str = lines[i + 1 + r]
                for c in range(28):
                    grid[r, c] = float(int(row_str[c * 3 : (c + 1) * 3])) / 255.0
            current_grids[box_idx] = grid
            i += 29
            continue

        attempt_match = re.match(r"--- Authentication Attempt #(\d+) ---", line)
        if attempt_match:
            current_attempt = int(attempt_match.group(1))
            i += 1
            continue

        box_match = box_pattern.match(line)
        if box_match:
            box_idx = int(box_match.group(1))
            sample_idx = len(samples)
            samples.append({
                "sample_idx": sample_idx,
                "attempt": current_attempt,
                "box": box_idx,
                "firmware_expected_pin": int(box_match.group(2)),
                "true_digit": DRAWN_CYCLE_12[sample_idx % len(DRAWN_CYCLE_12)],
                "pico_predicted": int(box_match.group(3)),
                "confidence_pct": float(box_match.group(4)),
                "latency_ms": float(box_match.group(5)),
                "image": current_grids[box_idx],
            })
        i += 1

    return samples


def build_comparison_markdown(mnist_metrics, rt_metrics, output_dir):
    """Create the side-by-side MNIST validation split vs real-time comparison Markdown and CSV."""
    mnist_rows = mnist_metrics["per_digit"]
    rt_rows = rt_metrics["per_digit"]

    comparison_rows = []
    for d in range(10):
        m_row = mnist_rows[d]
        r_row = rt_rows[d]
        m_acc = m_row["accuracy_pct"]
        r_acc = r_row["accuracy_pct"]
        diff = (r_acc - m_acc) if (r_acc is not None and m_acc is not None) else None
        comparison_rows.append({
            "digit": str(d),
            "mnist_correct": m_row["correct"],
            "mnist_total": m_row["total"],
            "mnist_acc_pct": m_acc,
            "rt_correct": r_row["correct"],
            "rt_total": r_row["total"],
            "rt_acc_pct": r_acc,
            "diff_pp": diff,
        })

    # Write CSV
    csv_path = output_dir / "mnist_vs_realtime_comparison.csv"
    with open(csv_path, "w", newline="") as f:
        writer = csv.writer(f)
        writer.writerow([
            "Digit (Class)",
            "MNIST Validation Split (%)",
            "MNIST Correct/Total",
            "Real-Time Collected Data (%)",
            "Real-Time Correct/Total",
            "Difference (pp)",
        ])
        for row in comparison_rows:
            writer.writerow([
                row["digit"],
                f"{row['mnist_acc_pct']:.2f}",
                f"{row['mnist_correct']}/{row['mnist_total']}",
                f"{row['rt_acc_pct']:.2f}" if row["rt_acc_pct"] is not None else "N/A",
                f"{row['rt_correct']}/{row['rt_total']}",
                f"{row['diff_pp']:+.2f}" if row["diff_pp"] is not None else "N/A",
            ])
        m_tot_c = sum(r["correct"] for r in mnist_rows)
        m_tot_n = sum(r["total"] for r in mnist_rows)
        r_tot_c = sum(r["correct"] for r in rt_rows)
        r_tot_n = sum(r["total"] for r in rt_rows)
        tot_diff = rt_metrics["accuracy_pct"] - mnist_metrics["test_accuracy_pct"]
        writer.writerow([
            "Total / Average Accuracy",
            f"{mnist_metrics['test_accuracy_pct']:.2f}",
            f"{m_tot_c}/{m_tot_n}",
            f"{rt_metrics['accuracy_pct']:.2f}",
            f"{r_tot_c}/{r_tot_n}",
            f"{tot_diff:+.2f}",
        ])

    # Write concise & detailed Markdown
    m_tot_c = sum(r["correct"] for r in mnist_rows)
    m_tot_n = sum(r["total"] for r in mnist_rows)
    r_tot_c = sum(r["correct"] for r in rt_rows)
    r_tot_n = sum(r["total"] for r in rt_rows)
    macro_mnist = float(np.mean([r["accuracy_pct"] for r in mnist_rows]))
    macro_rt = float(np.mean([r["accuracy_pct"] for r in rt_rows if r["accuracy_pct"] is not None]))

    md_lines = [
        "### MNIST Validation Split vs. Real-Time Captured Data (Sub-App 1)",
        "",
        "| Digit (Class) | MNIST Validation Split (%) | Real-Time Collected Data (%) |",
        "|---|---:|---:|",
    ]
    for row in comparison_rows:
        m_str = f"{row['mnist_acc_pct']:.2f}% ({row['mnist_correct']}/{row['mnist_total']})"
        r_str = (
            f"{row['rt_acc_pct']:.2f}% ({row['rt_correct']}/{row['rt_total']})"
            if row["rt_acc_pct"] is not None
            else "N/A"
        )
        md_lines.append(f"| {row['digit']} | {m_str} | {r_str} |")

    md_lines.append(
        f"| **Total / Average Accuracy (Overall)** | "
        f"**{mnist_metrics['test_accuracy_pct']:.2f}% ({m_tot_c}/{m_tot_n})** | "
        f"**{rt_metrics['accuracy_pct']:.2f}% ({r_tot_c}/{r_tot_n})** |"
    )
    md_lines.append(
        f"| *Macro-Average Across 10 Classes* | *{macro_mnist:.2f}%* | *{macro_rt:.2f}%* |"
    )

    md_text = "\n".join(md_lines) + "\n"
    with open(output_dir / "mnist_vs_realtime_comparison.md", "w") as f:
        f.write(md_text)
    return md_text


def run_evaluation(log_path=DEFAULT_LOG_PATH, tflite_path=DEFAULT_TFLITE_PATH, output_dir=DEFAULT_OUTPUT_DIR):
    """Run full Sub-Application 1 evaluation and write output files."""
    output_dir = Path(output_dir)
    output_dir.mkdir(parents=True, exist_ok=True)

    print("[Sub-App 1] Training and evaluating Homework 2 winning MLP configuration on MNIST...")
    mnist_metrics = train_and_evaluate_mnist()

    print(f"  -> MNIST Holdout / Validation Accuracy: {mnist_metrics['test_accuracy_pct']:.2f}% "
          f"(Keras 10% train val_split final epoch: {mnist_metrics['train_val_split_acc_pct']:.2f}%)")

    # Save MNIST per-digit and confusion matrix
    with open(output_dir / "mnist_per_digit_metrics.csv", "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["Digit", "Correct", "Total", "Accuracy (%)"])
        for r in mnist_metrics["per_digit"]:
            w.writerow([r["digit"], r["correct"], r["total"], f"{r['accuracy_pct']:.2f}"])

    save_confusion_matrix_csv(mnist_metrics["cm"], output_dir / "mnist_confusion_matrix.csv")
    mnist_cm_md = format_confusion_matrix_md(
        mnist_metrics["cm"], "MNIST Validation Split Confusion Matrix (N = 10,000)"
    )
    with open(output_dir / "mnist_confusion_matrix.md", "w") as f:
        f.write(mnist_cm_md)

    # Parse real-time log
    print(f"[Sub-App 1] Parsing real-time Pico 2 W log from '{log_path}'...")
    samples = parse_sub1_log(log_path)
    if not samples:
        raise RuntimeError(f"No samples parsed from {log_path}")

    rt_images = np.stack([s["image"] for s in samples], axis=0)
    y_rt_true = np.array([s["true_digit"] for s in samples], dtype=np.int32)
    y_rt_pico = np.array([s["pico_predicted"] for s in samples], dtype=np.int32)
    latencies = np.array([s["latency_ms"] for s in samples], dtype=np.float32)
    confs = np.array([s["confidence_pct"] for s in samples], dtype=np.float32)

    # Cross-check with retrained Keras FP32 model and Homework 2 INT8 TFLite model
    keras_rt_preds = np.argmax(mnist_metrics["model"].predict(rt_images, verbose=0), axis=1)
    tflite_mnist_acc = None
    tflite_rt_preds = None
    tflite_match_pico = None
    if Path(tflite_path).exists():
        tflite_mnist_preds, _ = evaluate_tflite_int8(tflite_path, mnist_metrics["x_test"])
        tflite_mnist_acc = float(np.mean(tflite_mnist_preds == mnist_metrics["y_test"]) * 100.0)
        tflite_rt_preds, _ = evaluate_tflite_int8(tflite_path, rt_images)
        tflite_match_pico = int(np.sum(tflite_rt_preds == y_rt_pico))
        print(f"  -> Deployed INT8 TFLite MNIST Accuracy: {tflite_mnist_acc:.2f}% | "
              f"Match vs Pico 2 W predictions on real-time inputs: {tflite_match_pico}/{len(samples)}")

    rt_correct = int(np.sum(y_rt_pico == y_rt_true))
    rt_acc_pct = float(rt_correct / len(samples) * 100.0)
    rt_cm = confusion_matrix(y_rt_true, y_rt_pico, labels=list(range(10)))
    rt_per_digit = compute_per_digit_metrics(y_rt_true, y_rt_pico)

    print(f"  -> Real-Time Collected Data Accuracy: {rt_acc_pct:.2f}% ({rt_correct}/{len(samples)})")
    print(f"  -> Avg Inference Latency: {float(np.mean(latencies)):.2f} ms "
          f"(min={float(np.min(latencies)):.2f} ms, max={float(np.max(latencies)):.2f} ms)")

    # Save real-time per-sample CSV
    with open(output_dir / "realtime_per_sample.csv", "w", newline="") as f:
        w = csv.writer(f)
        w.writerow([
            "SampleIdx", "Attempt", "Box", "TrueDrawnDigit", "FirmwareExpectedPIN",
            "PicoPredicted", "Correct", "Confidence (%)", "Latency (ms)",
            "RetrainedKerasPred", "DeployedTFLiteINT8Pred"
        ])
        for idx, s in enumerate(samples):
            w.writerow([
                s["sample_idx"],
                s["attempt"],
                s["box"],
                s["true_digit"],
                s["firmware_expected_pin"],
                s["pico_predicted"],
                int(s["pico_predicted"] == s["true_digit"]),
                f"{s['confidence_pct']:.2f}",
                f"{s['latency_ms']:.2f}",
                int(keras_rt_preds[idx]),
                int(tflite_rt_preds[idx]) if tflite_rt_preds is not None else "",
            ])

    # Save real-time per-digit metrics & confusion matrix
    with open(output_dir / "realtime_per_digit_metrics.csv", "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["Digit", "Correct", "Total", "Accuracy (%)"])
        for r in rt_per_digit:
            acc_str = f"{r['accuracy_pct']:.2f}" if r["accuracy_pct"] is not None else "N/A"
            w.writerow([r["digit"], r["correct"], r["total"], acc_str])

    save_confusion_matrix_csv(rt_cm, output_dir / "realtime_confusion_matrix.csv")
    rt_cm_md = format_confusion_matrix_md(
        rt_cm, f"Real-Time Captured Data Confusion Matrix (N = {len(samples)})"
    )
    with open(output_dir / "realtime_confusion_matrix.md", "w") as f:
        f.write(rt_cm_md)

    rt_metrics = {
        "total_samples": len(samples),
        "correct": rt_correct,
        "accuracy_pct": rt_acc_pct,
        "cm": rt_cm,
        "per_digit": rt_per_digit,
        "avg_latency_ms": float(np.mean(latencies)),
        "min_latency_ms": float(np.min(latencies)),
        "max_latency_ms": float(np.max(latencies)),
        "avg_confidence_pct": float(np.mean(confs)),
    }

    comp_md = build_comparison_markdown(mnist_metrics, rt_metrics, output_dir)

    summary_json = {
        "model_config": {
            "architecture": "Flatten(28x28) -> Dense(80, ELU) -> Dense(60, ELU) -> Dense(10, Softmax)",
            "parameters": int(mnist_metrics["model"].count_params()),
            "optimizer": "RMSprop",
            "learning_rate": 0.0007,
            "rho": 0.9,
            "epochs": 15,
            "batch_size": 64,
            "seed": 50,
        },
        "mnist_validation_split": {
            "samples": int(len(mnist_metrics["y_test"])),
            "accuracy_pct": round(mnist_metrics["test_accuracy_pct"], 2),
            "loss": round(mnist_metrics["test_loss"], 4),
            "train_val_split_10pct_final_accuracy_pct": round(mnist_metrics["train_val_split_acc_pct"], 2),
            "deployed_int8_tflite_accuracy_pct": round(tflite_mnist_acc, 2) if tflite_mnist_acc is not None else None,
            "per_digit": mnist_metrics["per_digit"],
        },
        "realtime_sub1_digits": {
            "samples": len(samples),
            "attempts": max(s["attempt"] for s in samples),
            "correct": rt_correct,
            "accuracy_pct": round(rt_acc_pct, 2),
            "avg_latency_ms": round(rt_metrics["avg_latency_ms"], 2),
            "min_latency_ms": round(rt_metrics["min_latency_ms"], 2),
            "max_latency_ms": round(rt_metrics["max_latency_ms"], 2),
            "avg_confidence_pct": round(rt_metrics["avg_confidence_pct"], 2),
            "tflite_int8_match_with_pico_log": f"{tflite_match_pico}/{len(samples)}" if tflite_match_pico is not None else None,
            "per_digit": rt_per_digit,
        },
    }
    with open(output_dir / "summary_metrics.json", "w") as f:
        json.dump(summary_json, f, indent=2)

    return {
        "comparison_md": comp_md,
        "mnist_cm_md": mnist_cm_md,
        "rt_cm_md": rt_cm_md,
        "summary": summary_json,
    }


if __name__ == "__main__":
    res = run_evaluation()
    print("\n" + res["comparison_md"])
    print(res["mnist_cm_md"])
    print(res["rt_cm_md"])
