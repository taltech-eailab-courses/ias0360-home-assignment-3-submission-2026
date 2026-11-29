# IAS0360 Home Assignment 3: IMU

Student code: **253436IACM**. Board: Raspberry Pi Pico 2 W (RP2350) on the course eval board.

| Program | Role |
|---|---|
| `gesture_recognition.cpp` | Sub-application 1: gesture password (Ring → Slope → Wing), then switches to sub-application 2 |
| `letter_recognition.cpp` | Sub-application 2: air-writing OCR; LOGOUT switches back to sub-application 1 |
| `test/gesture_recognition_test.cpp` | Live recognition loop used for the statistics below |
| `tools/live_stats.py` | Prompts the gesture to perform, reads the prediction over serial, writes `docs/live_results.csv` |

## Build and flash

Inside the course Docker image:

```bash
cd ~/submission/ias0360-home-assignment-3-submission-2026/imu
cmake -S . -B build
make -C build -j$(nproc) gesture_recognition letter_recognition
./flash_program.sh
```

The serial console (`/dev/ttyACM0`) shows the output. The WS2812 LED shows the state in sub-application 1: blue = get ready, green = perform the gesture, yellow = classifying, cyan = step accepted, red = wrong gesture (start again), white = password accepted.

Wi-Fi credentials for sub-application 2 are set in `lib/http_client/request.hpp` or with `-DAW_WIFI_SSID=... -DAW_WIFI_PASSWORD=...`.

## Sub-application 1: gesture recognition

### Model

The SqueezeNet-style CNN chosen in Home Assignment 2 (99.0 % ± 2.0 5-fold validation accuracy, 100 % on own recordings).

| | |
|---|---|
| Architecture | Conv2D stem 32×(5,3) stride 2 → MaxPool → Fire(8, 16) ×2 → MaxPool → Fire(16, 32) ×2 → Dropout 0.2 → Conv2D 4×(1,1) → GlobalAveragePooling → Softmax. A Fire module is a 1×1 squeeze conv followed by parallel 1×1 and 3×1 expand convs, concatenated. 8,180 parameters. |
| Input | `uint8 [1, 128, 3, 1]`: 128 time frames × (ax, ay, az); scale 0.05127, zero point 154 |
| Output | `uint8 [1, 4]`: negative, ring, slope, wing; scale 1/256, zero point 0 |
| TFLite ops | QUANTIZE, CONV_2D, MAX_POOL_2D, CONCATENATION, MEAN, SOFTMAX |
| Model size | 28,352 B (`lib/model/gesture_model_data.cpp`) |
| Tensor arena | 8,688 B used (12 KB allocated) |
| Firmware size | 171,120 B flash |
| Latency on the Pico | 7.7 ms per inference (RP2350 @ 150 MHz) |

### Deployment and execution on the Pico

1. **Quantization.** The Keras model was converted with full-integer post-training quantization (200 representative training windows, `uint8` input and output). The model fits easily, so no further optimization was needed.
2. **Embedding.** The `.tflite` file is a C array in `lib/model/gesture_model_data.cpp` (`xxd -i`). `Model::setup()` registers the six ops, allocates the tensors and `Model::predict()` returns the arg-max of the output.
3. **Data acquisition (core 0).** The accelerometer is sampled at a fixed 2 kHz for 2 s (4000 samples), the same rate as the training data.
4. **Preprocessing (core 1, `src/data_preprocessor.cpp`).** The same steps as in training:
   1. cut to 4000 samples, or pad with the per-axis mode of the last 100 samples;
   2. axis map from the board orientation to the training data orientation (`y, -x, z`);
   3. counts → g (16384 LSB/g), then per-axis `(g - mean) / std` with the training statistics;
   4. block-average 4000 → 128 frames;
   5. quantize with the input tensor's scale and zero point.
5. **Inference (core 1).** TFLite Micro runs on core 1 with a 16 KB stack. The class index goes back to core 0 through the inter-core FIFO.
6. **Authentication (core 0).** A correct gesture advances the password; a wrong one resets it (to step 1 if it was Ring). After Ring → Slope → Wing, core 0 switches to sub-application 2.

### Live statistics

52 new gestures recorded live on the Pico with `test/gesture_recognition_test.cpp` (same sampling, preprocessing and model as sub-application 1). `tools/live_stats.py` asked for 13 gestures of each class in random order. Raw results: `docs/live_results.csv`.

**Correct predictions: 50 / 52 = 96.2 %**

| Class | Correct / attempts | Accuracy |
|---|---|---|
| negative | 12 / 13 | 92.3 % |
| ring | 13 / 13 | 100 % |
| slope | 12 / 13 | 92.3 % |
| wing | 13 / 13 | 100 % |

Confusion matrix (rows = performed, columns = predicted):

| | negative | ring | slope | wing |
|---|---|---|---|---|
| negative | 12 | 0 | 1 | 0 |
| ring | 0 | 13 | 0 | 0 |
| slope | 0 | 1 | 12 | 0 |
| wing | 0 | 0 | 0 | 13 |

**Analysis**

- Ring and wing are recognized every time.
- Negative and slope have the lowest accuracy (92.3 %) with one miss each. Both misses are attributed to user error: the two gestures were not performed correctly.
- The remaining 50 gestures were all classified correctly, consistent with the 100 % held-out result of HA2.
- For the password a miss only resets the sequence.

## Context switching

### How it works

Both programs are stored in flash at the same time and run directly from flash (XIP):

| Image | Flash address | Linker script |
|---|---|---|
| `gesture_recognition` | `0x10000000` (offset 0) | `ldscripts/gesture_recognition_memmap.ld` |
| `letter_recognition` | `0x10100000` (offset `0x100000`) | `ldscripts/letter_recognition_memmap.ld` |

At power-up the RP2350 boot ROM finds the image definition block of `gesture_recognition` at the start of flash and starts it. To switch, the running program calls `jump_to_image(offset)` (`lib/context/context.c`):

1. stop core 1 (`multicore_reset_core1()`), and in sub-application 2 also unmount the SD card and shut down the Wi-Fi chip;
2. disable interrupts, stop SysTick, disable and clear every NVIC interrupt so no handler of the old program fires;
3. read the target's vector table at `XIP_BASE + offset`: word 0 is the initial stack pointer, word 1 the reset handler;
4. point `VTOR` at the new vector table, clear the stack limit (`MSPLIM`), load `MSP`;
5. re-enable interrupts and call the reset handler.

The reset handler is the normal SDK start-up code: it copies `.data`, zeroes `.bss` and re-initializes clocks, USB and peripherals. The new program therefore starts as after a reset, without a reboot through the boot ROM. RAM is not shared between the two programs. The USB serial device re-enumerates on every switch.

The original lab code targets the RP2040 (Cortex-M0+). For the RP2350 (Cortex-M33) the register offsets come from `hardware/regs/m33.h`, `MSPLIM` is cleared, and the first image starts at offset 0, because the RP2350 has no 256-byte boot2 stage. The linker scripts use the SDK 2.3 RP2350 layout with only the FLASH region changed.

Triggers:
- Sub-application 1 → 2: the third correct gesture of the password.
- Sub-application 2 → 1: the LOGOUT button in the LCD menu sets `logout_requested`, and the main loop on core 0 performs the switch. The key `l` on the USB console sets the same flag.

Verified on the board: sub-application 1 → 2 → 1 → 2.

### Flash offset of sub-application 2

The offset must:
- lie after the end of sub-application 1 (`__flash_binary_end` = `0x10029C70`, i.e. 171,120 B), so that the images do not overlap;
- be a multiple of the 4 KB flash sector, so that flashing one image does not erase part of the other;
- be aligned for `VTOR`: the vector table (16 + 52 entries) needs 512-byte alignment, which a sector boundary satisfies;
- leave room for sub-application 2 (482,004 B) below the end of the 4 MB flash.

Smallest valid offset: `0x2A000` (171,120 B rounded up to 4 KB). Largest: `0x400000 - 482,004` rounded down to 4 KB = `0x38A000`. The chosen offset `0x100000` (1 MB) leaves room for sub-application 1 to grow to 1 MB and for sub-application 2 to grow to 3 MB. The linker scripts set these as the FLASH lengths, so the build fails if either image outgrows its region. The same value appears in `ldscripts/letter_recognition_memmap.ld`, `LETTER_APP_OFFSET` in `lib/context/context.h` and `flash_program.sh`.
