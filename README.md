# Homework 3 — Embedded handwritten-digit authentication

**Maxime Fournier · IAS0360 · TalTech · 266045IV**

This project deploys the Homework 2 CNN on a Raspberry Pi Pico W using TensorFlow Lite Micro. Application 1 recognizes a three-digit handwritten password on the LCD. Successful authentication opens Application 2 (Data Capture), which stores drawings on microSD. Both applications are linked separately and packaged in one flashable `main.uf2`.

## Hardware and software

- Raspberry Pi Pico W (RP2040, 264 KiB SRAM, 2 MiB flash).
- Compatible LCD touchscreen and microSD card with a supported FAT filesystem.
- Existing Docker development environment with Pico SDK, ARM GCC toolchain, CMake and Python 3.
- Original `pico_sw`, `lab_3.1` and SD-acquisition projects, including their local libraries (TensorFlow Lite Micro, LCD/font/config, SD driver and `lab12_integrated`).
- For host-side MNIST evaluation: Python, NumPy and a compatible TensorFlow Lite/LiteRT interpreter.

The optional Wi-Fi/OCR service and chunk-transfer experiments are not implemented or required for this submission.

## Project organization

The working build uses the `hw3_rebuild` source overlay and the three original project directories. It is not a standalone SDK distribution.

```text
hw3_rebuild/
  rebuild.sh
  merge_bins.py
  pico_sw/
    main.cpp                         # LCD authentication and measurements
    CMakeLists.txt
    lib/lcd/                         # three-digit touchscreen interface
    lib/context/                     # image-switch routine
    ldscripts/application1_memmap.ld
  lab_3.1/
    application2.cpp                 # stable SD capture and Logout
    CMakeLists.txt
    acquisition/                     # LCD and capture-touch helpers
    config/hw_config.c
    lib/context/
    ldscripts/application2_memmap.ld
  restore_model/mnist_model_data.cpp # model fallback
```

The final overlay must contain the measurement version (`main_measurements.cpp` renamed to `pico_sw/main.cpp`) and the stable SD diagnostic version (`application2_sd_diagnostic.cpp` renamed to `lab_3.1/application2.cpp`). Do not restore the older filter-enabled capture source or the original `SWITCH APP` demonstration. The rebuild script copies these overlay files into the original projects; editing only the destination files may cause changes to be overwritten on the next build.

The current working authentication source is named `main.cpp`. The assignment's requested `digit_recognition.cpp` and `test/digit_recognition_test.cpp` organization still needs to be checked/adapted together with CMake; it is not claimed to be present in this build. The original deployment project also includes `arena_size_test.cpp`, `inference_test.cpp` and `uart_inference.cpp` for separate testing.

## Build in Docker

Use the same Docker container and mounted project paths as for the successful hardware build. Back up the working firmware and sources first. The script backs up files it replaces, but preserving a separate copy of the complete working projects is recommended.

If the SDK path is not set, locate the installed SDK:

```bash
find /opt /root /home /usr/local -name pico_sdk_init.cmake -type f 2>/dev/null
```

Set `PICO_SDK_PATH` to the directory containing the chosen file if the script cannot identify a unique SDK. Do not copy a host-only SDK path into Docker.

Find the original SD project if its path is unknown:

```bash
find /root -type d -name lab12_integrated 2>/dev/null \
  | sed 's|/lib/lab12_integrated$||'
```

From the `hw3_rebuild` directory:

```bash
# Replace the third path with the actual original SD project location.
bash rebuild.sh /root/3_ajout/pico_sw /root/lab_3.1 /path/to/old_SD_project
```

The third argument may be omitted if exactly one valid SD project is discovered automatically. The three project directories must be distinct. The script creates fresh `build_hw3.*` directories, configures the Pico W with `PICO_NO_PICOTOOL=1`, builds `main` and `application2`, verifies their vector addresses, and merges their raw binaries into:

```text
/root/3_ajout/pico_sw/main.uf2
```

This is the **combined firmware**, not the individual authentication image. No Picotool flash operation or online Picotool download is needed for this workflow. A successful build also prints the firmware path and verification results. If compilation fails, correct the first build error instead of flashing an older file.

## Flash and operate

1. Copy the combined UF2 from the Docker shared folder to the host if necessary.
2. Disconnect the Pico, hold BOOTSEL and reconnect it. Release BOOTSEL when the `RPI-RP2` drive appears.
3. Copy the combined `main.uf2` onto that drive. The board reboots into Application 1.
4. Draw `2`, `5`, `8` in the three boxes and press **LOGIN**. All three predictions must match; incorrect sequences or blank inputs are rejected.
5. In **DATA CAPTURE**, draw a letter or symbol, press **SAVE**, and wait for `SAVED TO SD`. Use **CLEAR** to start a new drawing.
6. Open **MENU** and select **LOGOUT** to request a return to the authentication screen. Confirm the final reverse transition on the actual device without unplugging it before submission.

Each SD capture creates a separate `CAPxxxxx/` directory with `raw.bmp` (128 × 128 image, black ink on white) and `pixels.csv` (128 × 128 binary values, 1 for ink). Wait until saving completes before powering down or removing the SD card. The stable version deliberately disables the older FFT, Sobel, statistics and additional quantization steps and never automatically formats the card.

## Model and implementation

- CNN: Conv2D(16) → MaxPool → Conv2D(32) → MaxPool → Flatten → Dense(32) → Dense(10).
- Convolution kernels 3 × 3, pooling windows 2 × 2, ReLU hidden layers and softmax output; 30,762 parameters.
- Input: `1 × 28 × 28 × 1`; output: `1 × 10`; INT8 tensors.
- TFLite model: 37,384 bytes; input scale `0.003921568859368563`, zero point `-128`.
- Core 1 handles drawing/UI; Core 0 handles inference or SD operations. Shared buffers, a mutex and multicore FIFO coordinate the tasks.
- LCD digit preprocessing: average 3 × 3 windows of the 84 × 84 binary drawing to obtain 28 × 28 grayscale pixels, normalize to [0,1] and quantize with the model's tensor parameters.

### Flash layout

| Application | Flash base | Vector table | Reserved region |
|---|---|---|---:|
| Authentication | `0x10000000` | `0x10000100` | 1280 KiB |
| Data Capture | `0x10140000` | `0x10140000` | 768 KiB |

The context routine uses the vector table, stack pointer and reset handler of the target image. The merger validates each binary and constructs UF2 blocks at its linked flash address. Application 1 retains the normal RP2040 boot stage. The two applications run sequentially, not concurrently.

## Experimental results

| Metric | Measured result |
|---|---:|
| MNIST INT8 test accuracy (host interpreter) | 98.93% (9893/10000) |
| LCD accuracy (Pico W) | 74% (37/50) |
| Mean / min / max inference latency | 75.921 / 75.762 / 76.143 ms |
| Timed invocations | 3 |
| Tensor arena used | 15,252 B (14.89 KiB) |
| Application 1 binary / BSS | 181,872 / 89,640 B |
| Application 2 binary / BSS | 114,768 / 21,132 B |
| Combined binary payload | 296,640 B (289.69 KiB; 14.14% of flash) |

The timing covers `predict()` only, not complete login time. Three measurements are a small sample. BSS is not peak RAM; the arena may already be included in it. The model performs less accurately on real touchscreen digits than on MNIST. Domain shift and input preprocessing are plausible explanations; the exact float32 checkpoint comparison and visual analysis of the failed drawings are unavailable.

### Repeat the tests

For LCD accuracy, draw five new examples of each digit, compare the predicted digits against the intended digits, and record every result (including incorrect predictions). Avoid the password sequence during testing. The included `lcd_predictions.csv` records the original 50 observations.

For timing, reboot the device to reset the cumulative counters. Draw nonempty digits and press LOGIN. The measurement version shows the inference count, average, minimum, maximum and tensor arena on the LCD. CLEAR removes the drawings, not the cumulative timing counters. Avoid successful authentication during timing, because returning to the first application resets its state.

For firmware size, use the build directories printed by the successful rebuild (or identify the latest pair if both builds completed):

```bash
B1=$(ls -td /root/3_ajout/pico_sw/build_hw3.* | head -n 1)
B2=$(ls -td /root/lab_3.1/build_hw3.* | head -n 1)
arm-none-eabi-size "$B1/main.elf" "$B2/application2.elf"
stat -c '%n : %s bytes' "$B1/main.bin" "$B2/application2.bin"
```

For host-side MNIST accuracy, use `evaluate_mnist_int8.py`, the deployed `mnist_int8.tflite` and the original `mnist_cache.npz` containing `x_test` and `y_test`:

```bash
python3 evaluate_mnist_int8.py --model mnist_int8.tflite --dataset mnist_cache.npz
```

Alternatively, the script accepts the deployed `models/mnist_model_data.cpp` through `--model`. The test must use the same model bytes; the evaluated file's SHA-256 is:

```text
a420734400f42dcc1dc3edd6d03eff062e78c4630c8be4192920b2d6bf2dbb4c
```

The script writes `mnist_int8_predictions.csv` and `mnist_int8_confusion_matrix.csv` to the current directory. These files are included in the documentation bundle. The matrix uses actual classes as rows and predicted classes as columns. The original MNIST cache is not duplicated in the documentation bundle; reuse the previously supplied dataset.

## Documentation and final checks

- `Homework3.pdf`: final report of the measured results in IEEE conference layout.
- `Homework3.tex`: self-contained LaTeX source; compile twice with `pdflatex Homework3.tex`.
- CSV files: raw observations and confusion matrices.

Hardware operation, forward application switching, repeated SD persistence, and the reported inference measurements were tested. The final menu-based Logout should still be confirmed explicitly, and the required source naming/layout should be reconciled before the submission. Add real device photographs if available; the report does not include fabricated screenshots or images of misclassified digits. The optional OCR server functionality is outside the chosen scope.
