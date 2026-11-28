# IAS0360 Home Assignment 3: Dual-Application Digit Login and Chunked OCR on Raspberry Pi Pico W

Joosep Parts (UNI-ID: `jopart`, Student Code: `256780IAXD`) — **LCD (Image) domain** (`lcd/`).

This workspace implements a dual-application embedded ML architecture on the **Raspberry Pi Pico W** (`RP2040`, `264 KB` SRAM, `2 MB` Flash) with a **Waveshare Pico-ResTouch-LCD-3.5** (`480x320` touchscreen + SDIO microSD):

- **Application 1 (`digit_recognition`, `0x10000000`–`0x1007FFFF`, `512 KB` Flash):**
  Captures four handwritten digits (`84x84` boxes), normalizes each box to `28x28` grayscale (stroke thickening -> bounding-box crop -> aspect-preserving `20x20` box-average resize -> center-of-mass placement), and runs local int8 inference on RP2040 using the optimized HA2 **MobileNetV2-Micro** (`14,106` parameters, `30.9 KB` `.tflite`, `42,932 B` tensor arena, `175.3 ms` per digit). When the four predicted digits match the expected student-code prefix (`2567`), Core 1 is parked (`__wfi()`), reset, and `jump_to_image(0x80000)` performs a bare-metal `VTOR`/`MSP` jump into Application 2.
- **Application 2 (`letter_recognition`, `0x10080000`–`0x101FFFFF`, `1536 KB` Flash, no `boot2`):**
  Captures handwritten text (`360x120` inner box), applies `3x3` kernel thickening and `2x2` average pooling in `O(1)` stack memory to produce a `180x60` (`10,800 B`) grayscale image, buffers it on the microSD card (mounted **before** `cyw43_arch_init()`), streams chunked JSON HTTP `POST` packets to `http://taltech-mles-app.ngrok.io/api/v1/ocr_chunked`, renders `"Predicted: <TEXT>"` on the LCD, and jumps back to Application 1 (`0x10000100`) on `MENU -> LOGOUT`.

---

## 1. Prerequisites and Wi-Fi Configuration

Initialize the `pico-tflmicro` submodule if starting from a fresh clone:

```bash
git submodule update --init --recursive lcd/lib/pico-tflmicro
```

By default, Application 2 connects to the open campus `"TalTech"` Wi-Fi (`CYW43_AUTH_OPEN`). To use a 2.4 GHz WPA2 network (with `"TalTech"` kept automatically as fallback), create `lcd/wifi_secrets.h` (git-ignored):

```cpp
const char WIFI_SSID[] = "your_24ghz_ssid";
const char WIFI_PASSWORD[] = "your_wifi_password";
```

---

## 2. Build All Firmware Targets

From the lab repository root using the course Docker container (`ias0360-2026`):

```bash
./notebook/container.sh "cd submission/ias0360-home-assignment-3-submission-2026/lcd && mkdir -p build && cd build && cmake .. && make -j6 digit_recognition letter_recognition tensor_arena_test local_inference_test digit_recognition_test letter_recognition_test"
```

### Compiled Memory Footprint (`Release`)

| Target | Flash Region | Flash Used | Static SRAM (`.data` + `.bss`) | Role |
|---|---|---:|---:|---|
| `digit_recognition` (App 1) | `0x10000000` (`512 KB`, with `boot2`) | `243,852 B` (`238.1 KB`, `46.5%`) | `70,276 B` (`68.6 KB`, `26.8%`) | 4-digit PIN login (`MobileNetV2-Micro` int8) + jump to App 2 |
| `letter_recognition` (App 2) | `0x10080000` (`1536 KB`, no `boot2`) | `497,200 B` (`485.5 KB`, `31.6%`) | `159,908 B` (`156.2 KB`, `61.0%`) | SD temporary storage + chunked HTTP OCR + `LOGOUT` to App 1 |
| `tensor_arena_test` | `0x10000000` (`2 MB`) | `200,960 B` (`196.3 KB`) | `58,060 B` (`56.7 KB`) | Reports exact TFLite Micro arena (`42,932 B`) |

---

## 3. Flash Both Applications & Run Classroom Demo

From macOS (automatically starts the `ias0360-ubuntu` VM, flashes both binaries, and opens the live USB serial monitor, just like HA2):

```bash
./start.sh
```

Or directly inside the Linux VM (or host with `picotool` and USB access):

```bash
cd lcd
./flash_program.sh
```

`flash_program.sh` enters `BOOTSEL` once, loads `build/digit_recognition.uf2` at `0x10000000` and `build/letter_recognition.bin` at `0x10080000` (`XIP_BASE + OCR_APP_OFFSET`), and reboots into Application 1. Once flashed, the Pico W runs standalone on any USB power source (no laptop required in class).

---

## 4. Reproduce Benchmarks and Expected Output Structure

```bash
# Generate 120 real-time evaluation samples (10 own touchscreen + 60 clean MNIST + 50 stylus-perturbed)
./notebook/container.sh "python3 submission/ias0360-home-assignment-3-submission-2026/lcd/scripts/prepare_eval_samples.py"

# Run full hardware evaluation over USB serial (/dev/pico):
#   1) 120 real-time RP2040 digit inferences (latency, confusion matrix, per-digit accuracy)
#   2) Context switch App 1 -> App 2 (0x10080000)
#   3) SD card write/read verification across {256, 512, 1024, 2048} B chunks
#   4) Chunked HTTP POST latency & failure sweep across {256, 512, 1024, 2048} B x {0, 50, 100, 250} ms
#   5) Context switch App 2 -> App 1 (0x10000100)
python3 -u lcd/scripts/evaluate_ha3.py --port /dev/pico --samples lcd/data/realtime_eval_120.csv --out-dir lcd/output --run-http --http-trials 3
```

### Output Structure

- `lcd/data/realtime_eval_120.csv` — 120 real-time `28x28` test inputs (`label,source,p0..p783`).
- `lcd/output/pico_ha3_hardware_eval.json` — On-device RP2040 inference accuracy (`108/120 = 90.0%` overall; `10/10` own touchscreen, `60/60` clean MNIST, `38/50` stylus-perturbed; `175.31 ms` mean), per-digit breakdown, `10x10` confusion matrix, context-switch logs, and SD/HTTP metrics.
- `lcd/output/pico_http_chunk_benchmark.csv` / `lcd/output/server_http_chunk_benchmark.csv` — Chunk size (`256, 512, 1024, 2048` B) and sleep interval (`0, 50, 100, 250` ms) request latency and failure counts.
- `report/ha3_report.pdf` — IEEE conference-format report (`<= 3` pages).

AI tool disclosure: Antigravity (Google DeepMind) was used to assist in structuring the dual-application firmware, automating the USB/HTTP evaluation scripts, generating figures, and drafting this README and report.
