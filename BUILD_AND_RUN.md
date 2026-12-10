# Build and run

## Standard CMake build on Linux or a configured toolchain

Install Pico SDK 2.2.0 including submodules, ARM GCC, CMake, Ninja and Python.
Set PICO_SDK_PATH to that SDK and make arm-none-eabi-gcc available on PATH.
Set the Wi-Fi credentials and laptop address as described below, then run:

    cmake -S lcd -B build -G Ninja -DPICO_BOARD=pico_w
    cmake --build build --target application1 application2 digit_recognition_test letter_recognition_test -j 4
    python lcd/combine_uf2.py build

The combined output is build/switching.uf2. The two independent test targets
produce their own UF2 files in build/. The Pico SDK builds host tools such as
pioasm when an installed executable is not supplied.

Extract to a short path, for example C:/HA3, keeping the folder structure.
Windows paths to source files must also stay below the toolchain path limit.
The build helper accepts optional -PythonExecutable and -BuildDirectory arguments.
The main project is lcd. Supporting lab folders contain only
the dependencies actually reused by this project, not all previous coursework.

## Firmware on Windows

Install the Raspberry Pi Pico SDK 2.2.0 with its submodules and ARM GCC
14_2_Rel1, CMake v4.3.4, Ninja v1.13.2, picotool 2.2.0 and pioasm 2.3.1.
The tested helper expects these in %USERPROFILE%/.pico-sdk. Adjust version
paths in tools/build_home_assignment3.ps1 for another installation.
Python 3.12 was used. From the extracted project root:

    python -m venv .venv
    .venv/Scripts/python -m pip install -r requirements-tools.txt

Fill lab_3.1/wifi_credentials.h with YOUR 2.4 GHz network credentials.
Set laptop IPv4 and port 5000 in lab_3.1/server_config.h. The included IP is
the address used during the experiment; it may differ on another laptop.
Run tools/build_home_assignment3.ps1 in PowerShell. It compiles both programs
and independent test targets, and combines build/application1.uf2 and
build/application2.uf2 into lcd/build/switching.uf2.
The PIO fallback checks source hashes before copying cached generated headers.
It is specific to the included source/SDK version, not a bypass for changed PIO.

Hold BOOTSEL while connecting Pico, then copy switching.uf2 to RPI-RP2.
Draw 2, 5, 3 and press LOGIN. In application 2 draw a word and press SEND.
Use MENU then LOGOUT to return. The card is never automatically formatted.
No compiled firmware is distributed because network firmware embeds the
private Wi-Fi password. Rebuild with your own credentials.

## Laptop server

Install Tesseract OCR with English language data. The server detects
C:/Program Files/Tesseract-OCR/tesseract.exe; otherwise add Tesseract to PATH.
Create and install a separate server environment:

    python -m venv local_server/.venv
    local_server/.venv/Scripts/python -m pip install -r local_server/requirements-lab3.txt

Run local_server/start_lab32_server.ps1 and keep it open. It serves port 5000.
Laptop and Pico must share the same 2.4 GHz network; permit local TCP 5000 if needed.
The included lightweight API uses the course OCR code and model assets.

## Reproduce the experiments

Digit test: flash build/digit_recognition_test.uf2 and run
tools/record_home_assignment3.py. Draw the Expected digits and press TEST,
then CLEAR for the next new batch. Exactly 50 examples are collected, five
per class. Existing measured data under results/ is from the completed session.
Back it up before recording another session to the same filenames.

SD experiment: first save a real word through SEND in application 2. Flash
build/letter_recognition_test.uf2 and run tools/run_home_assignment3_benchmark.py.
It starts 36 uploads of that same saved SD image; no redrawing is required.
Restore switching.uf2 after either standalone test.

Analysis scripts are included with the original capture evidence. The two
analyze scripts validate the datasets; the benchmark analysis additionally
uses the captured server PNGs included in local_server/buffers/.
Model inspection is optional and needs the TensorFlow Python schema package;
TensorFlow is not needed to compile or run the included TFLite model on Pico.
