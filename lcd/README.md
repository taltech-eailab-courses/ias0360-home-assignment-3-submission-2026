# IAS0360 Home Assignment 3 - LCD (image) domain

RP2040 (Raspberry Pi Pico W + Waveshare Pico-Eval-Board) dual-application authentication system with on-device TFLite Micro INT8 digit recognition and flash context switching.

## Architecture

- **Sub-application 1 (`digit_recognition.cpp`, Flash `0x10000000`, 1280 KB)**
  - Deploys the HW2 pruned & INT8-quantized CNN (`models/exp10_pruned_int8.tflite`, 9.4 KB, 6 TFLM ops: `Reshape`, `DepthwiseConv2D`, `MaxPool2D`, `Conv2D`, `Transpose`, `FullyConnected`).
  - Core 1 drives the 3-box resistive touchscreen GUI with Bresenham stroke interpolation and MNIST-style bounding-box centering (`112x112` -> `20x20` centered in `28x28`).
  - Core 0 runs TFLM INT8 inference on all 3 boxes and compares predictions against the 3-digit passcode (`1-2-3`). On match, Core 1 is reset and `jump_to_image(APP2_OFFSET)` boots Sub-application 2 at `0x10140000`.
- **Sub-application 2 (`letter_recognition.cpp`, Flash `0x10140000`, 768 KB)**
  - Displays the authenticated screen with a top-right `MENU` dropdown (`LOGOUT` / `CLOSE`).
  - Pressing `LOGOUT` resets Core 1 and calls `jump_to_image(APP1_OFFSET)` (`0x10000100`, skipping App 1's 256-byte `.boot2`) to return to Sub-application 1.
- **Standalone test targets**
  - `digit_recognition_test` (`test/digit_recognition_test.cpp`): standalone Sub-app 1 that prints `Arena used` when USB serial connects and streams per-digit CSV rows (prediction, latency, and scores) for collecting 50+ real-time touchscreen samples.
  - `letter_recognition_test` (`test/letter_recognition_test.cpp`): standalone Sub-app 2 test for verifying the `MENU -> LOGOUT` dropdown without context jumping.

## Build (inside `ias0360-2026` Docker container)

```bash
cd lcd && mkdir -p build && cd build
cmake ..
make -j$(nproc)
```

## Test and deploy

1. **Collect 50+ real-time touchscreen samples and check arena usage:**
   ```bash
   # Inside Docker (from lcd/)
   ~/flash.sh build/digit_recognition_test.uf2

   # On the host PC (USB serial monitor)
   minicom -o -D /dev/ttyACM0 -b 115200
   ```
2. **Flash both applications for context switching:**
   ```bash
   ./flash_program.sh build
   ```
