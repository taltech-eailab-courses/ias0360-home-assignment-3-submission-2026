Home Assignment 3

**Report:** [View the Homework 3 report (PDF)](./lcd/report/HW3_Fernandez_Jordan_MLES.pdf)

This repository is the workspace for **Home Assignment 3**.

## Student and selected assignment

- **Student:** Jordan Fernandez
- **Student code:** 262754IV
- **Assignment:** LCD (Image)

## LCD solution overview

This project runs on a Raspberry Pi Pico W with a touchscreen LCD. It has two
applications: a digit-login screen and a letter-recognition (OCR) screen. The
digit application reads handwritten digits from the touchscreen and runs the
MNIST model locally on the Pico. After a successful login, the Pico switches
to the OCR application. There, the user draws a letter on the LCD; the
application saves the drawing to the SD card, sends it over Wi-Fi to the
course OCR service, and displays the returned text on the screen.

The source code, build steps, board tests, and measured results are documented
in [`lcd/README.md`](./lcd/README.md).

## Before you start

The pico-tflmicro library is already configured as a Git submodule in both `imu/lib/pico-tflmicro/` and `lcd/lib/pico-tflmicro/`. Before starting the assignment, download and initialize the submodules.

From the directory containing `ias0360-home-assignment-3-submission-2026/`, run:

```sh
cd ias0360-home-assignment-3-submission-2026
git submodule update --init --recursive
```

Your workspace should then have the following structure:

```text
ias0360-home-assignment-3-submission-2026/
├── imu/
│   └── lib/
│       └── pico-tflmicro/
├── lcd/
│   └── lib/
│       └── pico-tflmicro/
├── .gitmodules
└── README.md
```

The submodule URLs use SSH (`git@github.com`), so ensure your SSH key is configured for your GitHub account before running the command.
