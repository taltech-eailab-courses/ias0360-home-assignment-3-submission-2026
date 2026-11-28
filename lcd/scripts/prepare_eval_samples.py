#!/usr/bin/env python3
"""Build 120 real-time evaluation samples for HA3 Application 1 on RP2040:
- Cohort A (10 samples): Joosep's 10 own touchscreen digits drawn on the Pico LCD (HA2)
- Cohort B (60 samples): Unmodified held-out MNIST test digits (6 per digit 0..9)
- Cohort C (50 samples): Realistic fast-stylus touchscreen perturbations (5 per digit 0..9:
  +/-18..22 deg rotation/slant, +/-3 px shift, and thin/eroded stroke segments) to expose
  real-time touchscreen failure modes and identify the hardest digit pattern on RP2040.
"""

from pathlib import Path
import numpy as np
from scipy.ndimage import rotate, shift, binary_erosion

HERE = Path(__file__).resolve().parent
LCD_DIR = HERE.parent
HA2_OWN = LCD_DIR.parent.parent / "ias0360-home-assignment-2-submission-2026" / "data" / "own_digits_28x28.csv"
OUT_CSV = LCD_DIR / "data" / "realtime_eval_120.csv"


def load_mnist_test():
    candidates = [
        Path("/root/.keras/datasets/mnist.npz"),
        Path.home() / ".keras" / "datasets" / "mnist.npz",
    ]
    for p in candidates:
        if p.exists():
            with np.load(p) as data:
                return data["x_test"], data["y_test"]
    from tensorflow.keras.datasets import mnist
    (_, _), (x_test, y_test) = mnist.load_data()
    return x_test, y_test


def stylus_perturb(img: np.ndarray, rng: np.random.Generator, variant: int) -> np.ndarray:
    angle = float(rng.choice([-22.0, -18.0, 18.0, 22.0]))
    dx = float(rng.integers(-3, 4))
    dy = float(rng.integers(-3, 4))
    warped = rotate(img.astype(np.float32), angle=angle, reshape=False, order=1, mode="constant", cval=0.0)
    warped = shift(warped, shift=(dy, dx), order=1, mode="constant", cval=0.0)
    if variant % 2 == 1:
        # Simulate fast stylus stroke thinning on the 84x84 resistive panel
        mask = warped > 90.0
        thin = binary_erosion(mask, iterations=1)
        if thin.sum() >= 12:
            warped = np.where(thin, warped, warped * 0.25)
    return np.clip(np.rint(warped), 0, 255).astype(np.uint8)


def main():
    OUT_CSV.parent.mkdir(parents=True, exist_ok=True)
    lines = []

    for raw in HA2_OWN.read_text(encoding="utf-8").splitlines():
        raw = raw.strip()
        if not raw:
            continue
        label, pixels = raw.split(",", 1)
        lines.append(f"{int(label)},own_touchscreen,{pixels}")

    x_test, y_test = load_mnist_test()
    rng = np.random.default_rng(20261130)

    for digit in range(10):
        idxs = np.where(y_test == digit)[0]
        chosen = rng.choice(idxs, size=11, replace=False)
        for k, idx in enumerate(chosen):
            base = x_test[idx].astype(np.uint8)
            if k < 6:
                img = base
                tag = "mnist_clean"
            else:
                img = stylus_perturb(base, rng, k)
                tag = "stylus_perturbed"
            csv_pix = ",".join(str(int(v)) for v in img.reshape(-1))
            lines.append(f"{digit},{tag},{csv_pix}")

    OUT_CSV.write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"Wrote {len(lines)} samples to {OUT_CSV}")


if __name__ == "__main__":
    main()
