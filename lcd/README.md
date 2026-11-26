# Homework 3 — LCD / Image

This is the LCD/Image solution in the existing Homework 3 workspace.

## MNIST model

The firmware uses a newly trained version of the initial Homework 2 CNN: two
convolution layers (16 and 32 filters), a 64-unit dense layer, and a 10-class
softmax output. It was retrained for 100 epochs with Adam (learning rate
0.001), because the original weights were not saved. The full-int8 TFLite
model is 63,456 bytes. Its input is `[1, 28, 28, 1]` int8
(scale `0.0039215689`, zero point `-128`); the output is `[1, 10]` int8.
Measured with the TFLite model on the complete 10,000-image MNIST test set,
accuracy was 99.24% (9,924 correct). On the ten saved Homework 2 drawings it
was 90% (9/10); this small set does not establish real-time accuracy.

On the Pico, the model used 15,892 bytes of tensor arena. The test application
recorded 111 correct predictions in 164 attempts (67.7%), with an average
inference latency of 80,153 microseconds. Digit 5 was worst at 6/15 (40%).
The tester confirmed that each attempt was drawn anew, even when the digit
class was repeated.

The touchscreen stores an 84×84 binary drawing. Before inference, each 3×3
block is reduced to one 28×28 pixel, and any touched pixel becomes white.
Those pixels are then quantized with the input tensor's scale and zero point.

## Build and board test

Configure the project with the Pico SDK available:

```sh
cmake -S . -B build -DPICO_SDK_PATH=/path/to/pico-sdk
cmake --build build --target digit_recognition_test digit_recognition \
  letter_recognition_test letter_recognition -j
```

Flash `build/digit_recognition_test.uf2` to test the touchscreen pipeline.
Draw the expected digit in each box and press **LOGIN**. **CLEAR** advances
the expected labels through 0–9. Each login tests four samples; run at least
13 logins to collect 52 real board predictions. The serial output reports
total and per-digit correct/attempted counts, the worst observed digit, model
size, arena use, quantization parameters, and per-sample inference latency.
Use those board results—not the MNIST test-set accuracy—in the real-time
statistics section of the report.

On macOS, view the serial output without `screen`:

```sh
python3 tools/serial_monitor.py /dev/cu.usbmodem1301
```

Replace the port if necessary and press Ctrl+C to close the monitor.

## Context switching

In the production digit application, the first three digits of the configured
student code are the three consecutive predictions used to switch to the
letter application. All four predictions must also match the configured code
before the switch is allowed. The letter application's **MENU → LOGOUT** path
returns to the digit application.

The digit image starts at `0x10000000`; its vector table follows the 256-byte
boot stage, so the return offset is `0x100`. The letter image starts at
`0x10140000` (offset `0x140000`), matching its linker script and
`flash_program.sh`. With the configured 2 MiB Pico W flash, the digit image
region is at most 1,280 KiB and the letter image region at most 768 KiB.

## OCR application

The letter application copies the touchscreen bitmap on Core 1. Core 0 reduces
the 380×140 bitmap to 180×60 using max pooling, saves the binary pixels as
`letter_ocr.bin` on the SD card, and sends that file in numbered chunks to
`/api/v1/ocr_chunked`. The final server response is shown on the LCD. If Wi-Fi
is unavailable, the drawing is still saved and can be uploaded after
reconfiguring the network.

Configure the server; CMake reads Wi-Fi credentials from the local `.env`:

```sh
cmake -S . -B build \
  -DPICO_SDK_PATH=/path/to/pico-sdk \
  -DOCR_SERVER_HOST=192.168.1.10 \
  -DOCR_STUDENT_ID=student
```

The host is a hostname or IP address, not a URL; the endpoint defaults to
`/api/v1/ocr_chunked`. To measure chunk-size and inter-request-delay effects,
build `letter_recognition_test` and reconfigure for each pair. For example,
use `-DOCR_CHUNK_SIZE=256 -DOCR_CHUNK_DELAY_MS=0`, then repeat with chunk sizes
256, 512, 1024, and 2048 bytes and delays 0, 100, and 250 ms. Serial output
reports each request latency, average latency, total transfer time, and failed
requests. Record real Pico/server measurements in the report; no hardware
measurements are claimed here.

### Pico W and a server running on the Mac

This project is configured for **Pico W** (`PICO_BOARD pico_w`); a Pico
without Wi-Fi cannot run the OCR network client. The Pico W and Mac must join
the same WPA2-Personal Wi-Fi network. Networks using a captive portal or
WPA2-Enterprise authentication are not supported by the current connection
code. If the access point isolates wireless clients, use a different local
network or hotspot.

On macOS, identify the Wi-Fi interface with
`networksetup -listallhardwareports`, then get its local IP address with
`ipconfig getifaddr en0` (replace `en0` if Wi-Fi uses another interface).
Configure the OCR server to listen on `0.0.0.0`, not only `127.0.0.1`, and
allow its TCP port through the macOS firewall. Use the Mac's local IP as
`OCR_SERVER_HOST` and the server's actual listening port as
`OCR_SERVER_PORT`; do not include `http://` or the endpoint path in the host.
The firmware uses plain HTTP.

The local `.env` file contains shell exports for `OCR_WIFI_SSID` and
`OCR_WIFI_PASSWORD`. It is ignored by Git and must be kept private. CMake
automatically reads it when configuring the project; the file must be trusted
because it is executed as a shell script. Nonempty CMake cache settings or
explicit `-DOCR_WIFI_SSID` and `-DOCR_WIFI_PASSWORD` values take precedence
over `.env`.

```sh
OCR_SERVER_HOST="$(ipconfig getifaddr en0)"
cmake -S . -B build \
  -DPICO_SDK_PATH="$PICO_SDK_PATH" \
  -DOCR_SERVER_HOST="$OCR_SERVER_HOST" \
  -DOCR_SERVER_PORT=8000
cmake --build build --target digit_recognition letter_recognition -j
```

The `.env` file is stored as readable text on the Mac; it does not configure
the Pico until the firmware is built and flashed. Set `PICO_SDK_PATH` to the
installed Pico SDK directory and replace port
`8000` with the port reported by your server. Credentials passed through
CMake settings may be stored in `build/CMakeCache.txt`; credentials are also
compiled into the firmware. Do not share the build directory or firmware; preferably use a
separate guest/IoT network rather than a personal password.

With the board in BOOTSEL mode and `picotool` installed, run
`bash flash_program.sh` to load both production applications. Open the USB
serial monitor and look for `Wi-Fi connected.`. A connection error means to
check the SSID/password and network type; a successful Wi-Fi connection but
failed OCR requests usually means the host IP, port, firewall, or server route
is incorrect. After changing CMake settings, rebuild and flash again; the
application attempts Wi-Fi connection when it starts.

| Chunk size (bytes) | Delay (ms) | Average request time (us) | Failed requests |
|---:|---:|---:|---:|
| 256 | 0 | To measure | To measure |
| 256 | 100 | To measure | To measure |
| 256 | 250 | To measure | To measure |
| 512 | 0 | To measure | To measure |
| 512 | 100 | To measure | To measure |
| 512 | 250 | To measure | To measure |
| 1024 | 0 | To measure | To measure |
| 1024 | 100 | To measure | To measure |
| 1024 | 250 | To measure | To measure |
| 2048 | 0 | To measure | To measure |
| 2048 | 100 | To measure | To measure |
| 2048 | 250 | To measure | To measure |
