# Home Assignment 3 — LCD

Student: Milana Koloskova, 253427IACM.

- Based on the official LCD template. Original drawing screens and menu are retained.
- Application 1 runs the own HA2 int8 TFLite CNN on Pico W. Model: 19,064 bytes; input 28x28; ten digit classes; arena used 8,308 bytes.
- Draw **2, 5, 3**, then press **LOGIN** to boot application 2.
- Application 2 saves a real drawing to SD, verifies it, reads chunks and sends JSON POST requests to `/api/v1/ocr_chunked`. Server OCR is displayed on the LCD. **MENU → LOGOUT** returns to application 1.
- Core 1 handles touch; Core 0 handles inference, SD and HTTP. Mutex and FIFO synchronize the work.
- SDIO: CLK GP5, CMD GP18, D0–D3 GP19–GP22; PIO0 for SD, PIO1 for Wi-Fi. No automatic formatting.
- App 1 vectors: `0x10000100`; app 2 vectors: `0x10140000`. UF2 packaging preserves complete 4 KiB sectors.
- Corrected invalid touch readings, isolated coordinate jumps and the OCR buffer row stride.
- Real digit test: **42/50 correct (84%)**, five drawings per class; mean quantization-plus-inference time **159.486 ms**. Worst classes: 1 and 9, each 2/5.
- SD/HTTP test: **36 uploads, 738 requests, zero failures, all HELLO**. Default: **2048-byte packets, 0 ms extra delay**, mean upload **2.530 s** in the tested setup.

## Run

From the repository root, build with `tools/build_home_assignment3.ps1`. Flash `lcd/build/switching.uf2` through BOOTSEL.
Set local 2.4 GHz Wi-Fi credentials in `lab_3.1/wifi_credentials.h` and laptop IP/port in `lab_3.1/server_config.h` before rebuilding. Start `local_server/start_lab32_server.ps1`; laptop and Pico must share the same network. Python server dependencies and Tesseract are required.

The English PDF report is submitted separately. Build/setup details are in `BUILD_AND_RUN.md`.
Measured data, raw input images and tables: `lcd/results/`.
Independent tests: `test/digit_recognition_test.cpp` and `test/letter_recognition_test.cpp` under `lcd/`. They are separate from the normal firmware.

## Submitted layout

The completed LCD application is in `lcd/`, as required by the course template. Supporting `lab_2_4`, `lab_3.1` and `lab_3.2` folders contain only reused library dependencies. `imu/` is the untouched alternative template from the base repository.

English report: [Home_Assignment_3_253427IACM_report.pdf](Home_Assignment_3_253427IACM_report.pdf).
