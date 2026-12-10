# Home Assignment 3 - LCD

Based on the official taltech-eailab-courses/ias0360-home-assignment-3-submission-2026 template, commit 7391061 (downloaded 30 November 2026).
The official LCD screens, drawing fields, buttons and dropdown menu are retained.
The earlier custom interface is archived under tmp/ha3_custom_ui_backup and is not built.

## Integrated implementation

- digit_recognition.cpp: runs the own HA2 int8 TFLite model on Pico; validates three digits 2, 5, 3 and switches to application 2.
- lib/lcd/LCD_digit.cpp: official digit screen, completed image preprocessing. Three 84x84 fields are averaged to 28x28.
- letter_recognition.cpp: official drawing screen; saves the real image to SD, verifies bytes, reads packets, sends /api/v1/ocr_chunked and displays the response.
- lib/lcd/LCD_letter.cpp: official SEND, CLEAR and dropdown LOGOUT; completed image preprocessing.
- Context handoff and linker layout come from the tested Lab 3.1 solution. SDIO and HTTP implementations come from Lab 3.2.
- Own model is 19,064 bytes. Its provenance and tensor metadata are in model/.
- GPIO/SDIO, credentials and local API settings reuse the existing lab configuration.

## Operation

Build from repository root with tools/build_home_assignment3.ps1.
Flash lcd/build/switching.uf2.
Draw 2, 5, 3 in the displayed boxes and press LOGIN.
After successful local recognition, application 2 opens.
Draw a word and press SEND. Use the dropdown menu and LOGOUT to return.
The local lab32_app server must be running on the laptop, on the same Wi-Fi.

## Verification status

Both applications build and fit their flash regions. Combined UF2 matches both BIN files.
The model ran successfully on physical Pico in the earlier implementation (arena 8,308 bytes, control digit 8).
User and USB logs confirmed authentication 2/5/3, switching to OCR, six SD packets, server result HELLO, and Logout back to authentication on 30 November 2026.
Touch filtering and the OCR source row stride were corrected before this successful check.
The 50 real-time samples are completed: 42/50 correct (84%), exactly five per digit. Classes 1 and 9 scored 2/5 each; class 7 scored 3/5; the remaining seven classes scored 5/5. Mean input-quantization-plus-inference time was 159.486 ms. See results/evaluation_en.md, validated_statistics.json, touchscreen_samples.csv and real_touchscreen_50.npz. All 50 input arrays were validated and unique.

Optional packet-size/delay experiment completed on physical Pico: 4 sizes (256/512/1024/2048 bytes), 3 delays (0/20/100 ms), 3 repeats each. All 36 transfers returned HELLO; all 738 HTTP requests succeeded. The same saved real drawing was used, and all 36 server PNGs matched it. See results/benchmark_en.md, benchmark_runs.csv, benchmark_summary.json and benchmark_validation.json. Default upload now uses the fastest observed configuration: 2048 bytes and 0 ms explicit delay (mean 2530.2 ms). This is a result for the tested hotspot/build; lwIP debug logging was enabled and included in the timings.

Run the optional standalone benchmark by flashing build/letter_recognition_test.uf2 after saving a drawing with SEND in application 2. Run tools/run_home_assignment3_benchmark.py to start and capture it. It reads ha3_253427.bin from SD without overwriting it. Restore build/switching.uf2 afterwards.
The standalone test source is test/digit_recognition_test.cpp. It records real samples over USB without switching after successful authentication.
Flash build/digit_recognition_test.uf2 for collection. Follow Expected labels, press TEST, then CLEAR for the next batch. It collects exactly 50 new drawings, five per digit. The final batch has two digits and an unused '-' field. Repeated TEST presses cannot duplicate a submitted batch. Start tools/record_home_assignment3.py first; CSV and JSON statistics are saved under results/. After collection restore build/switching.uf2.
Existing Lab 3 logs and laptop checks do not replace these homework experiments.
