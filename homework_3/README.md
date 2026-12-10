# IAS0360 Home Assignment 3 – LCD (Image)

Complete working project (`homework_3`), developed from the Lab 3.1/3.2 code and the Lab 2.4 model code. The template folders `lcd/` and `imu/` of this repository are unchanged on this branch.

Two applications for the Raspberry Pi Pico W (Waveshare Pico evaluation board, 480x320 touchscreen):
- **application1.cpp**: draw three digits; an int8 MNIST CNN (TensorFlow Lite Micro) classifies each. If they match the password in order, the firmware jumps to application 2.
- **application2.cpp**: second screen with a SWITCH APP button that jumps back to application 1.

The optional server-based sub-application 2 is not implemented (`main.cpp`/`main.h` are unused Lab 3.2 reference code).

## Build (course Docker container)
    ./build_in_docker.sh
    cd /root/<path to this folder> && mkdir -p build && cd build
    cmake .. && make -j4 application1 application2

## Flash
Hold BOOTSEL, plug in the Pico, copy build/application1.uf2 to the RPI-RP2 drive; repeat for build/application2.uf2. Application 2 sits at flash offset 0x140000 (lib/context/context.h and ldscripts/), so the second copy does not erase the first.

## Expected behaviour
1. Application 1 shows "WELCOME TO Application 1", a drawing box and ENTER/CLEAR buttons.
2. Draw a digit and press ENTER: the screen shows "Predicted: N" and USB serial prints PRED,<digit>,latency_us,<time> (about 32 ms).
3. After the three password digits are recognized in order, "ACCESS GRANTED" appears and application 2 starts.
4. SWITCH APP in application 2 returns to application 1.

## Statistics
tools/eval_digits.py (host) logs predictions with true labels; digit_results_baseline.csv holds the recorded run. Real-time result: 13/49 correct (26.5 %); see the report for the analysis (faulty touchscreen).

## Password in the submitted code (active line has no //)
```
15:// static const int PASSWORD[3] = {3, 1, 4};
16:// static const int PASSWORD[3] = {10, 10, 10};   // statistics run: never matches
17: static const int PASSWORD[3] = {3, 3, 3};      // Just get me to application 2
```
