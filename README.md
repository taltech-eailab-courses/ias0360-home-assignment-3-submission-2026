# IAS0360 Home Assignment 3 – LCD

Max Pörner · 266055IV

This project runs on the Raspberry Pi Pico W and Waveshare Pico-Eval-Board.
The sign-in uses my INT8 digit classifier from Homework 2. After a correct
code, the Pico switches to a separate notebook application in flash.
The IEEE report is submitted through Moodle.

## Build and flash

In the course Docker environment, run these commands from the repository root:

```sh
git submodule update --init --recursive
cmake -S lcd -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target digit_recognition letter_recognition digit_recognition_test -j 8
```

The submodule supplies the course's pinned TensorFlow Lite Micro library.
The selected model is embedded in `lcd/src/h3/model_data.h`.

Enter BOOTSEL and copy `build/digit_recognition.uf2` to the `RPI-RP2` drive.
Re-enter BOOTSEL and copy `build/letter_recognition.uf2` in a separate transfer.
The Pico boots into **Sign in**. On macOS, copy the files from the host
computer after leaving Docker.

The sign-in image starts at `0x10000000`. The notebook image starts
at `0x10140000`, leaving 768 KiB of the 2 MiB flash from that address.
Its UF2 includes the correct destination address.

## Run the two applications

1. Draw **2**, **5** and **1** in the three boxes from left to right. Tap
   **SAVE** at the bottom right to classify them. **X** clears one box
   and **CLEAR** resets all three. Incorrect predictions are shown on
   the LCD, with the boxes to correct highlighted.
2. A correct code opens **Notebook**. Write or draw in the large field.
   **CLEAR** clears the page. With a microSD card inserted, **SAVE**
   exports a 452 × 154 grayscale PGM, for example `H3NOTES/N0001.PGM`.
3. Tap **MENU**, then **LOGOUT** to return to **Sign in**.

Sign-in, drawing and logout were confirmed on the Pico. Notebook export
and write-error handling were checked with a simulated filesystem.

## Reproduce the measurement

Flash `build/digit_recognition_test.uf2` in BOOTSEL with a microSD card
inserted. Draw each requested digit and tap **SAVE** or wait two seconds.
The test records ten drawings per digit. It resumes from saved entries
after reboot. On **Done - 100/100**, power off and copy
`H3DIGITS/RUN001/results.csv` from the card. For a new run on the same card,
configure with `-DH3_RUN_NAME=RUN002` in a separate build directory.

The included `results/results.csv` contains the recorded touchscreen run.
It lists the attempt, expected and predicted digit, correctness, inference
time in microseconds, and an inference error flag. Run:

```sh
python3 tools/analyze_results.py results/results.csv
```

Expected result: **92/100 correct**, **0 inference errors**, and an average
model invocation time of **30.619 ms**.
