"""Practice helper: do one ring, see whether direction and size match the training rings.

    python tools/ring_check.py            # repeat until you press q

After each trial it dumps the raw samples from the Pico, rotates them like the
firmware does, and prints the rotation direction (training rings: '+') and the
size compared with the training rings, plus the model's prediction.
"""
import sys
import time

import numpy as np
import serial
from scipy.signal import butter, filtfilt

R = np.array([[0, 0, 1], [0, 1, 0], [-1, 0, 0]])
TRAIN_STD = np.array([0.048, 0.153, 0.168])   # mean std per axis of the training rings (g)

ser = serial.Serial("/dev/ttyACM0", 115200, timeout=0.5)
time.sleep(0.3)
while True:
    if input("\nEnter = draw a ring (q = quit) ").strip().lower() == "q":
        break
    ser.reset_input_buffer()
    ser.write(b"g")
    result = None
    end = time.time() + 10
    while time.time() < end and result is None:
        line = ser.readline().decode(errors="replace").strip()
        if line.startswith("RESULT"):
            result = line.split()[1]
    ser.write(b"d")
    rows, on = [], False
    end = time.time() + 15
    while time.time() < end:
        line = ser.readline().decode(errors="replace").strip()
        if line == "RAW_BEGIN":
            on = True
        elif line == "RAW_END":
            break
        elif on:
            rows.append([int(v) for v in line.split(",")])
    d = np.array(rows) / 16384.0 @ R.T
    b, a = butter(2, [1.0, 8.0], btype="band", fs=2000)
    f = filtfilt(b, a, d, axis=0)
    s = np.sum(f[:, 0] * np.gradient(f[:, 1]) - f[:, 1] * np.gradient(f[:, 0]))
    ratio = f.std(axis=0) / TRAIN_STD
    print(f"model says: {result}")
    print(f"direction: {'OK, same as training' if s > 0 else 'OPPOSITE of training, draw it the other way'}")
    print(f"size vs training rings (x,y,z): {np.round(ratio, 1)}  (about 1.0 is right; much more = too big/fast)")
