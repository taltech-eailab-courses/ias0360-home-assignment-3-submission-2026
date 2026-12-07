# IAS0360 Homework 3: Dual-Application Edge TinyML Authentication and Cloud OCR Pipeline

**Author:** Miguel Robledo  
**UNI-ID:** 262762IV (miguro)  
**Platform:** Raspberry Pi Pico 2 W (RP2350 Dual-Core Arm Cortex-M33 at 150 MHz, CYW43439 Wi-Fi)  
**Display and Peripherals:** Waveshare 3.5" Touch LCD (320x480 ILI9486 SPI, XPT2046 Resistive Touch), MicroSD (PIO1 SDIO)

---

## 1. Project Overview

This project implements a dual-application edge + cloud machine learning pipeline on the Raspberry Pi Pico 2 W, combining local TensorFlow Lite for Microcontrollers (TFLM) inference for PIN authentication with a Wi-Fi-enabled cloud OCR client bridged by bare-metal RP2350 context switching.

### Core Components:
- **Sub-Application 1 — On-Device Digit Authentication (`digit_recognition.cpp`, `0x10000000`):**
  - Dual-core execution: `Core 1` captures stylus strokes across four 84x84 touch fields and downsamples each to 28x28 grayscale via a weighted 3x3 kernel (`255/228` scaling), while `Core 0` runs INT8 TFLM inference on `baseline_optimized_quantized` (`68,270` parameters, `76,856` B FlatBuffer, `32` KB tensor arena).
  - Achieves `97.80%` (Float32) / `97.64%` (INT8) validation accuracy on MNIST (`N = 10,000`) and `20.00%` (`12/60`) accuracy across 60 real-time touchscreen samples at `9.43 ms` average latency.
  - Matching the 4-digit code `"2627"` (`262762IV`) in order (or triggering `[DEMO]`) stops `Core 1` and invokes `jump_to_image(0x140000)` to boot Sub-application 2.
- **Sub-Application 2 — SD-Buffered Cloud OCR (`letter_recognition.cpp`, `0x10140000`):**
  - `Core 1` captures handwritten words on a 360x120 canvas and downsamples 2x2 (`255/240` scaling) to a 180x60 grayscale buffer (`10,800` bytes).
  - `Core 0` muxes shared `GP17` between `TP_IRQ` and `PIO1` SDIO `CLK`, writes/reads `0:/letter_ocr_data.bin` via FatFs, and streams chunked HTTP POST requests over CYW43 Wi-Fi (`"watchdogs"` hotspot) to `/api/v1/ocr_chunked` on the local `MLES_server_app` FastAPI + Tesseract service.
  - Across 59 runs (`256`, `512`, `1024`, `2048` B chunks × `0`, `50`, `100` ms sleep), zero packet drops occurred; `2048 B / 0 ms` achieved `826.09 ms` average total latency (`12.77 KiB/s`). Pressing `MENU -> LOGOUT` tears down Wi-Fi and `Core 1` and jumps back to `0x10000000`.
- **Bare-Metal Context Switching (`lib/context/context.c`):**
  - Disables interrupts (`cpsid i`), resets `USBCTRL`, `PIO0`, `PIO1`, and `DMA`, disables `SysTick`, clears Cortex-M33 NVIC IRQs, zeroes `MSPLIM` and `CONTROL`, rewrites `SCB->VTOR`, loads target `MSP` (`vt[0]`), and jumps to `ResetHandler` (`vt[1]`).
- **Evaluation and Reporting Pipeline:**
  - Python scripts executed in `nvidia_tf:latest` re-train/evaluate the Homework 2 model on MNIST, parse `sub1_digits.log` and `sub2_ocr.log`, generate CSV/Markdown comparison tables and confusion matrices, and render the IEEE figures for the 3-page report.

---

## 2. Directory Structure

```
homework3/
├── assignment3.txt                     # General Homework 3 specification and MLES API docs
├── assignment3_lcd.txt                 # LCD-domain task requirements and report checklist
├── sub1_digits.log                     # Pico 2 W serial capture: 15 attempts (60 digits)
├── sub2_ocr.log                        # Pico 2 W serial capture: 59 OCR chunked benchmarks
├── evaluate_sub1_digits.py             # MNIST retraining + real-time sub1 log evaluation
├── evaluate_sub2_ocr.py                # Sub2 chunk/sleep OCR benchmark aggregator
├── generate_plots.py                   # Dual-panel PDF/PNG chart generator for report
├── run_all_evaluations.py              # Combined runner generating REPORT_TABLES.md
├── Report_Homework3_Miguel_Robledo.tex # IEEE conference paper source (3 pages)
├── Report_Homework3_Miguel_Robledo.pdf # Compiled IEEE conference report (3 pages)
├── sub-app-1.jpeg                      # Screen capture: Sub-application 1 PIN input
├── sub-app-2.jpeg                      # Screen capture: Sub-application 2 OCR ("Miguel")
├── results/                            # Generated tables, confusion matrices, and figures
│   ├── REPORT_TABLES.md                # Consolidated report Markdown tables
│   ├── figures/                        # Vector PDF & PNG benchmark plots
│   ├── sub1_digits/                    # Per-digit, per-sample, and confusion matrix CSV/MD/JSON
│   └── sub2_ocr/                       # Aggregated and per-run OCR benchmark CSV/MD files
├── MLES_server_app/                    # Local FastAPI + Tesseract OCR Docker service
│   ├── docker-compose.yml              # Compose stack exposing ports 5000 and 5001
│   └── .tmp/buffers/last_ocr.png       # Latest reconstructed 180x60 OCR upload image
└── lcd/                                # Raspberry Pi Pico 2 W dual-image C++ firmware
    ├── CMakeLists.txt                  # Multi-target Pico SDK build configuration
    ├── build_firmware.sh               # Builds both apps and test targets in Docker
    ├── configure_network.sh            # Updates Wi-Fi/host IP config and rebuilds
    ├── flash_program.sh                # Flashes 0x10000000 + 0x10140000 via picotool
    ├── digit_recognition.cpp           # Sub-application 1 entry point
    ├── letter_recognition.cpp          # Sub-application 2 entry point
    ├── ldscripts/                      # Dual-flash linker scripts (1280 KB + 2816 KB)
    ├── lib/                            # Context switcher, TFLM model, LCD/touch, SD, HTTP
    └── test/                           # Standalone test targets
```

---

## 3. How to Configure and Compile the Code

### A. Start the Local OCR Server
```bash
cd homework3/MLES_server_app
docker compose up -d mles-app
curl http://127.0.0.1:5000/api/v1/healthcheck
```

### B. Configure Wi-Fi Hotspot (`watchdogs`) & Host IP
Connect both the host PC and Pico 2 W to the `watchdogs` hotspot, then configure and rebuild:
```bash
cd homework3/lcd
./configure_network.sh "<YOUR_WATCHDOGS_PASSWORD>"
# Or specify the host Wi-Fi IP explicitly:
./configure_network.sh "<YOUR_WATCHDOGS_PASSWORD>" 192.168.43.100
```

### C. Build Firmware Targets (Docker `ias0360-2026:latest`)
```bash
cd homework3/lcd
./build_firmware.sh pico2_w
```

Key generated firmware binaries:
- `homework3/lcd/build/digit_recognition.uf2` (Sub-App 1, linked at `0x10000000`, `250 KB` binary)
- `homework3/lcd/build/letter_recognition.bin` (Sub-App 2, linked at `0x10140000`, `696 KB` binary)
- Standalone tests: `build/digit_recognition_test.uf2`, `build/letter_recognition_test.uf2`, `build/local_inference_test.uf2`, `build/tensor_arena_test.uf2`

---

## 4. How to Flash and Run on the Embedded System

1. Put the Raspberry Pi Pico 2 W into BOOTSEL mode (or let `picotool` auto-reset an active USB-stdio image).
2. Flash both sub-applications at their respective flash addresses:
   ```bash
   cd homework3/lcd
   ./flash_program.sh
   ```
   Under the hood, `flash_program.sh` executes:
   ```bash
   picotool load -f build/digit_recognition.uf2
   picotool load -f build/letter_recognition.bin --offset 0x10140000
   picotool reboot
   ```
3. Or flash standalone test binaries individually:
   ```bash
   picotool load -f build/digit_recognition_test.uf2 -x
   picotool load -f build/letter_recognition_test.uf2 -x
   ```

---

## 5. Expected Output Structure

### A. Touchscreen & Hardware Flow
- **Sub-Application 1:** Four 84x84 white drawing boxes expecting `"2627"`, plus `[LOGIN]`, `[CLEAR]`, and `[DEMO]` controls. Successful authentication displays a confirmation screen and jumps to `0x10140000`.
- **Sub-Application 2:** 360x120 word drawing canvas, `[SEND]`, `[CLEAR]`, and `[MENU]` (with `[LOGOUT]` to return to `0x10000000`). Received OCR predictions appear directly on the LCD.

### B. Serial Output (`115200` baud via `picocom -b 115200 /dev/ttyACM0`)
Sub-Application 1 example (`sub1_digits.log`):
```text
--- Authentication Attempt #13 ---
Box 0: Expected=2, Predicted=0 (conf=99.61%, latency=9.48 ms)
Box 1: Expected=6, Predicted=1 (conf=99.61%, latency=9.43 ms)
Box 2: Expected=2, Predicted=2 (conf=99.61%, latency=9.42 ms)
Box 3: Expected=7, Predicted=3 (conf=99.61%, latency=9.39 ms)
```

Sub-Application 2 example (`sub2_ocr.log`):
```text
[SD_CardWrapper] Wrote 10800 bytes to 0:/letter_ocr_data.bin
[OCR] Sending 10800 B in 6 packets (chunk=2048 B, sleep=0 ms, req_id=262762IV_1)
[HTTP] OCR Result: "hello"
[OCR BENCHMARK] chunk=2048 B, sleep=0 ms, packets=6, failed=0, time=666.89 ms
```

---

## 6. Model Evaluation and Benchmark Reproduction

Run all Python evaluations and plot generation inside the local TensorFlow Docker container (`nvidia_tf:latest`):
```bash
docker run --rm --user "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$(pwd)/..:/workspace:z" -w /workspace/homework3 \
  nvidia_tf:latest bash -c "python3 run_all_evaluations.py && python3 generate_plots.py"
```

### A. Sub-Application 1: MNIST Validation Split vs. Real-Time Pico 2 W (`results/sub1_digits/`)

| Digit (Class) | MNIST Validation Split (%) | Real-Time Collected Data (%) |
|---|---:|---:|
| 0 | 98.98% (970/980) | 20.00% (2/10) |
| 1 | 99.03% (1124/1135) | 20.00% (2/10) |
| 2 | 97.38% (1005/1032) | 60.00% (3/5) |
| 3 | 98.32% (993/1010) | 60.00% (3/5) |
| 4 | 97.76% (960/982) | 0.00% (0/5) |
| 5 | 96.86% (864/892) | 40.00% (2/5) |
| 6 | 98.43% (943/958) | 0.00% (0/5) |
| 7 | 96.89% (996/1028) | 0.00% (0/5) |
| 8 | 97.64% (951/974) | 0.00% (0/5) |
| 9 | 96.53% (974/1009) | 0.00% (0/5) |
| **Total / Average Accuracy (Overall)** | **97.80% (9780/10000)** | **20.00% (12/60)** |
| *Macro-Average Across 10 Classes* | *97.78%* | *20.00%* |

### B. Sub-Application 2: Wi-Fi OCR Benchmark (`results/sub2_ocr/ocr_benchmark_summary.csv`)

| Chunk Size (B) | Sleep Time (ms) | Runs | Packets | Failed | Avg Time (ms) | Std Dev (ms) | Min Time (ms) | Max Time (ms) | Avg Throughput (KiB/s) |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 256 | 0 | 5 | 43 | 0 | 3336.29 | 1534.02 | 1402.35 | 5071.15 | 3.16 |
| 256 | 50 | 4 | 43 | 0 | 8803.05 | 1562.88 | 7663.38 | 11073.72 | 1.20 |
| 256 | 100 | 5 | 43 | 0 | 9453.28 | 713.15 | 8571.83 | 10565.91 | 1.12 |
| 512 | 0 | 5 | 22 | 0 | 2593.51 | 1961.97 | 704.14 | 5378.31 | 4.07 |
| 512 | 50 | 5 | 22 | 0 | 5306.66 | 818.86 | 4474.29 | 6220.57 | 1.99 |
| 512 | 100 | 5 | 22 | 0 | 5039.70 | 880.83 | 3831.33 | 6201.87 | 2.09 |
| 1024 | 0 | 5 | 11 | 0 | 1897.91 | 2393.23 | 437.68 | 6106.80 | 5.56 |
| 1024 | 50 | 5 | 11 | 0 | 2273.81 | 221.32 | 2117.07 | 2661.80 | 4.64 |
| 1024 | 100 | 5 | 11 | 0 | 3173.13 | 1212.52 | 1874.38 | 4440.26 | 3.32 |
| **2048** | **0** | **5** | **6** | **0** | **826.09** | **199.54** | **666.89** | **1163.95** | **12.77** |
| 2048 | 50 | 5 | 6 | 0 | 1605.36 | 642.47 | 1210.57 | 2733.59 | 6.57 |
| 2048 | 100 | 5 | 6 | 0 | 1648.74 | 423.39 | 1271.79 | 2363.79 | 6.40 |

---

## 7. Recompiling the LaTeX Report

Compile the 3-page IEEE conference paper report using `pdflatex`:
```bash
cd homework3
pdflatex -interaction=nonstopmode Report_Homework3_Miguel_Robledo.tex
pdflatex -interaction=nonstopmode Report_Homework3_Miguel_Robledo.tex
```
The resulting document is saved to:
```
homework3/Report_Homework3_Miguel_Robledo.pdf
```
