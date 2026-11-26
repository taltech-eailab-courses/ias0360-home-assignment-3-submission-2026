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
build and flash `letter_recognition_test`, draw a letter and press SEND. The
test sends that drawing with chunk sizes 256, 512, 1024, and 2048 bytes and
delays 0, 100, and 250 ms, and prints one `RESULT ...` line per combination
(requests, failures, average request time, total transfer time).
`python3 tools/serial_monitor.py <port>` shows the output. The remote course
server is `-DOCR_SERVER_HOST=taltech-mles-app.ngrok.io -DOCR_SERVER_PORT=80`.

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

Measured on a Pico W against the course server
`taltech-mles-app.ngrok.io:80` (HTTP). `letter_recognition_test` sends every
drawing once with each of the 12 combinations, so the rows compare the same
image. Two drawings (a handwritten "A" and a second letter) give 2 runs per
row. The OCR text returned was `a` for the first drawing and `7)` for the
second, so recognition quality of the free-hand letters was poor, but this does
not affect the request statistics.

| Chunk (B) | Delay (ms) | Requests (2 runs) | Failed requests | Avg request (ms) | Avg total transfer (s) | Runs with valid OCR |
|---:|---:|---:|---:|---:|---:|---:|
| 256 | 0 | 86 | 0 | 326 | 14.2 | 2/2 |
| 256 | 100 | 86 | 3 | 326 | 18.5 | 1/2 |
| 256 | 250 | 86 | 0 | 375 | 26.9 | 2/2 |
| 512 | 0 | 44 | 2 | 323 | 7.3 | 1/2 |
| 512 | 100 | 44 | 2 | 329 | 9.5 | 1/2 |
| 512 | 250 | 44 | 0 | 368 | 13.5 | 2/2 |
| 1024 | 0 | 22 | 0 | 452 | 5.1 | 2/2 |
| 1024 | 100 | 22 | 0 | 467 | 6.2 | 2/2 |
| 1024 | 250 | 22 | 0 | 536 | 8.5 | 2/2 |
| 2048 | 0 | 12 | 0 | 456 | 2.8 | 2/2 |
| 2048 | 100 | 12 | 0 | 464 | 3.4 | 2/2 |
| 2048 | 250 | 12 | 0 | 468 | 4.1 | 2/2 |

Analysis: the average time per request is about 0.32-0.37 s for 256/512-byte
chunks and 0.45-0.54 s for 1024/2048-byte chunks, so it is dominated by the
network round trip rather than by payload size. Total transfer time therefore
scales with the number of requests: 2048-byte chunks need about 3 s and
256-byte chunks 14-27 s. A delay adds `(requests - 1) x delay` to the total.
Failures (7 of 492 requests, 1.4 %) occurred only with 256/512-byte chunks.
A lost chunk makes the final request fail because the server receives an
incomplete image (`Invalid image size`), so a failed run usually shows 2 failures. No
failures were observed with 1024/2048-byte chunks in this sample, but the
sample is small (2 runs per row) and the server is shared, so this is not a
statistically conclusive ranking.

Known limitation: after roughly 500 consecutive requests the firmware
occasionally stopped with an lwIP `tcp_write` assertion. The experiment was
restarted in that case, and only complete 12-combination runs are reported.

## Hardware validation

Both images were flashed with `picotool load -f` (software reboot, no BOOTSEL
after the first flash):

```
picotool load -f build/digit_recognition.uf2
picotool load -f build/letter_recognition.bin --offset 0x10140000
picotool reboot
```

- Digit login: with the code 2-5-1-4 the model predicted 2, 5, 8, 4
  (3/4 digits), so login was refused; on a full match the serial log shows
  `Authentication succeeded` and `Jumping to image at address 0x10140000`.
- Letter application: appears after the switch; the drawn word "hola" was
  returned by the OCR server as "Tyla".
- MENU opens BACK/LOGOUT; LOGOUT shows "Logged out! Goodbye!" and signals
  Core 0 to call the context-switch routine back to the digit application
  (return to the digit screen after the message was not captured in a log).
- Photos are in `report/figures/` and used in the report.

### Problems found

- Blank screen after the switch: the letter app waited for Wi-Fi (up to
  4 x 20 s) before starting the LCD core. The LCD now starts first.
- Out of memory at start-up: removed a duplicate 53 KB drawing copy.
- The server accepts 0-based `packet_index` (last = total-1), not 1-based.
- Faint strokes were misread: touch samples are interpolated and drawn 5x5.
- DNS had no timeout (5 s added) and a freed lwIP connection was closed again
  (panic in `tcp_write`); callbacks are detached and the pointer cleared.
  A rare panic remains after about 500 requests.
- Wi-Fi times out intermittently (error -2): 4 retries; if it still fails the
  drawing is only saved to the SD card.
- A tap on BACK was once registered as LOGOUT; `Menu touch x=.. y=..` is
  printed over serial to investigate. Cause not confirmed.
