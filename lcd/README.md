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

In the production digit application, all four digits must match the configured
student code, in order, before switching to the letter application. The first
three matching digits also form the required consecutive sequence. The letter
application's **MENU → LOGOUT** path returns to the digit application.

The digit image starts at `0x10000000`; its vector table follows the 256-byte
boot stage, so the return offset is `0x100`. The letter image starts at
`0x10140000` (offset `0x140000`), matching its linker script and
`flash_program.sh`. With the configured 2 MiB Pico W flash, the digit image
region is at most 1,280 KiB and the letter image region at most 768 KiB.

## Digit recognition application

The first application uses the Pico's touchscreen and an embedded MNIST model
to authenticate four handwritten digits:

1. Draw the four expected digits and press **LOGIN**.
2. The firmware reduces each drawing from 84×84 to 28×28 pixels and quantizes
   it for the int8 model.
3. The model predicts each digit locally on the Pico. If a digit is incorrect,
   the screen shows the predictions and **CLEAR** lets the user try again.
4. If all four digits match in order, the Pico switches to the OCR application.

On the board, the model correctly classified 111 of 164 newly drawn digits
(67.7%). See [MNIST model](#mnist-model) for the model and results, and
[Code guide](#code-guide-file-by-file) for a file-by-file explanation.

## OCR application

The letter application captures the touchscreen bitmap on Core 1. Core 0
reduces the 380×140 bitmap to 180×60 using max pooling, saves the binary
pixels as `letter_ocr.bin` on the SD card, and sends the file in numbered
chunks to the course server's `/api/v1/ocr_chunked` endpoint. The server
performs OCR and returns text to display on the LCD. If Wi-Fi is unavailable,
the drawing is saved but the upload is skipped.

### Course server and Wi-Fi

The experiments used the public course endpoint
`http://taltech-mles-app.ngrok.io:80/api/v1/ocr_chunked`. The Pico W connects
over Wi-Fi; no local server or Docker setup was used. To check the server:

```sh
curl http://taltech-mles-app.ngrok.io/api/v1/healthcheck
```

CMake reads `OCR_WIFI_SSID` and `OCR_WIFI_PASSWORD` from the local `.env`
file. The file is ignored by Git and must be kept private. It must also be
trusted because CMake executes it as a shell script. Nonempty CMake cache
settings or explicit Wi-Fi options take precedence over `.env`. Credentials
may be stored in `CMakeCache.txt` and are compiled into the firmware, so do
not share the build directory or firmware.

Configure and build with the same server settings used in the experiments:

```sh
cmake -S . -B build \
  -DPICO_SDK_PATH=/path/to/pico-sdk \
  -DOCR_SERVER_URL=http://taltech-mles-app.ngrok.io:80/api/v1/ocr_chunked \
  -DOCR_STUDENT_ID=student
cmake --build build --target digit_recognition letter_recognition \
  letter_recognition_test -j
```

Replace `/path/to/pico-sdk` with the installed Pico SDK path. With the board
in BOOTSEL mode and `picotool` installed, run
`bash flash_program.sh` to load both production applications. Open the USB
serial monitor and look for `Wi-Fi connected.`. After changing CMake settings,
rebuild and flash again; the application attempts Wi-Fi connection at startup.

### OCR measurements

To reproduce the chunk-size and delay experiment, flash
`letter_recognition_test`, draw a letter and press **SEND**. The test sends
the same drawing with chunks of 256, 512, 1024 and 2048 bytes and delays of
0, 100 and 250 ms. It prints one `RESULT ...` line per combination; use
`python3 tools/serial_monitor.py <port>` to view it.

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

## Code guide, file by file

This guide covers the main files used by the two applications. It does not
describe the external Pico SDK libraries or every hardware driver.

```text
Application 1: digit recognition
Screen -> prepare image -> model on Pico -> prediction
                                      |
                         successful login -> application 2

Application 2: OCR
Screen -> prepare image -> save to SD -> send over Wi-Fi -> server
```

Digits are recognized on the Pico. Letter drawings are sent to a server, which
performs OCR and returns the recognized text.

### Basic concepts

- `.h` and `.hpp` files usually declare functions, classes, and constants;
  `.cpp` files usually contain their implementations.
- `#include` makes declarations from another file available. CMake configures
  the directories where the compiler searches for those files.
- `uint8_t` is a one-byte integer from 0 to 255; `int8_t` ranges from -128 to
  127. A type ending in `*`, such as `uint8_t*`, is a pointer to data.
- The Pico has two cores. In these applications, one handles the screen while
  the other coordinates processing.

### Configuration and deployment

#### [CMakeLists.txt](./CMakeLists.txt)

This file describes how to build the project and which libraries each
application needs. `PICO_BOARD pico_w` selects the board; `add_executable`
defines the digit, OCR, and test programs. It also configures the server,
Wi-Fi, chunk size, and delay between requests.

For example, `include_directories(./lib/lcd)` adds `lib/lcd` to the header
search path. This lets the code write `#include "LCD_letter.h"` without
specifying the full path.

#### [flash_program.sh](./flash_program.sh)

This script uses `picotool` to flash both applications: the first at the start
of flash and the second at `0x10140000`. It uses files from `build/`; if the
project is built in a different directory, the corresponding paths must be
updated.

### Screen components

#### [LCD_utils.hpp](./lib/lcd/LCD_utils.hpp)

This file declares two classes used by the interfaces:

- `Button` stores a button's position, size, and text. `draw()` draws it;
  `is_pressed()` checks for a touch; `set_callback()` assigns a function to
  run when it is pressed.
- `TextField` represents a drawing area. Its `binary_data_` vector stores
  zeros for empty areas and ones for strokes. `data()` returns a pointer to
  this data.

#### [LCD_utils.cpp](./lib/lcd/LCD_utils.cpp)

This file implements those classes. `Button::is_pressed()` checks the touch
coordinates and prevents repeated presses in quick succession.
`TextField::set_pixel()` records a touch and connects nearby samples to reduce
gaps in strokes. `stamp()` marks a 5 x 5 square in the data;
`clear_data()` erases it.

### Application 1: digit recognition

#### [LCD_digit.cpp](./lib/lcd/LCD_digit.cpp)

This file manages the screen with four boxes and the LOGIN and CLEAR buttons:

- `Digit_Init()` initializes the screen and creates the controls.
- `TP_DrawDigitBoard()` checks for touches, records strokes, and runs the
  action associated with the pressed button.
- `copy_to_mnist_image()` reduces each 84 x 84 drawing to 28 x 28: each 3 x 3
  block becomes a marked pixel if it contains any stroke.
- `on_login_button_pressed()` prepares the four images and signals the other
  core that they are ready to process.

#### [digit_recognition.cpp](./digit_recognition.cpp)

This is the main login program. It initializes the screen and model, launches
the core responsible for the interface, and waits for LOGIN to be pressed. It
then quantizes each image, calls `model.predict()`, and compares the
prediction with the expected digit.

All four digits must match in order to switch to the OCR application. This
also means the first three form the required consecutive sequence.
`jump_to_image(OCR_APP_OFFSET)` starts the second application.

#### [mnist_preprocessing.h](./src/mnist_preprocessing.h)

The `quantize_mnist_image()` function transforms the pixels to match the
model's `int8` input. It normalizes each value, applies the model's scale and
zero point, and clamps the result to the range -128 to 127.

#### [model.cpp](./lib/model/model.cpp) and [mnist_model_data.cpp](./lib/model/mnist_model_data.cpp)

`mnist_model_data.cpp` contains the trained model as data embedded in the
firmware. In `model.cpp`, `Model::setup()` loads it, registers the required
operations, and reserves temporary memory (the *tensor arena*).
`Model::predict()` runs the interpreter and returns the digit corresponding
to the highest output value. The Pico does not train the model at startup.

#### [digit_recognition_test.cpp](./test/digit_recognition_test.cpp)

This version was used to collect statistics. It compares expected and
predicted values, counts attempts and correct predictions for each digit, and
measures inference time. It prints the results over the serial port; this
test recorded 111 correct predictions in 164 drawings.

### Application 2: OCR

#### [LCD_letter.h](./lib/lcd/LCD_letter.h)

This file defines the dimensions and positions of the interface. For example:

```cpp
#define RESULT_W 180
#define RESULT_H 60
#define DATA_SIZE (RESULT_W * RESULT_H)
```

The reduced image contains 10,800 pixels. The `OCR_Inference` structure stores
the state, a pointer to the original drawing (`raw_data`), the reduced image
(`data`), and the returned text (`response`).

#### [LCD_letter.cpp](./lib/lcd/LCD_letter.cpp)

This file controls the OCR screen:

- `Letter_Init()` initializes the screen, drawing area, and buttons.
- `TP_DrawBoard()` detects touches and runs the corresponding action.
- `on_send_button_pressed()` stores a reference to the drawing, changes the
  state to `PROCESSING`, and signals the other core to process it.
- `draw_ocr_prediction()` displays the text returned by the server.
- `on_logout_button_pressed()` displays the logout message and signals the
  switch back to the digit application.

#### [letter_recognition.cpp](./letter_recognition.cpp)

This is the main OCR program. It initializes the interface and then attempts
to connect the Pico to Wi-Fi. `connect_to_wifi()` makes up to four connection
attempts, each with a maximum timeout of 20 seconds.

When it receives the SEND signal, it calls the functions that reduce the
drawing, save it to the SD card, and upload it. If Wi-Fi is unavailable, the
drawing remains saved on the SD card and the upload is skipped. The result is
displayed when the server responds.

#### [ocr_pipeline.hpp](./src/ocr_pipeline.hpp) and [ocr_pipeline.cpp](./src/ocr_pipeline.cpp)

The header declares the functions and the `OcrUploadSummary` structure, which
stores request counts, failures, timings, and the response. The `.cpp` file
implements the processing:

1. `preprocess_letter()` reduces the 380 x 140 drawing to 180 x 60. Each
   output pixel is `1` if its corresponding area contains a stroke; otherwise
   it is `0`.
2. `save_letter_to_sd()` clears the previous file, writes the new drawing, and
   checks its size.
3. `upload_letter_from_sd()` reads the file in chunks and sends one request
   for each chunk.

In the first step, `output[y * RESULT_W + x]` converts coordinates `x` and
`y` into an array index. In the third step, each request includes a
`request_id`, a `packet_index` starting at 0, `total_packets`, and the pixel
values `x`. For example, 10,800 bytes require 11 chunks of 1024 bytes.

#### [sd_card_wrapper.cpp](./src/sd_card_wrapper.cpp)

This file provides access to the SD card: `writeFile()` writes,
`clearFile()` clears the file, `getFileSize()` checks its size, and
`readChunkedFile()` reads a portion starting at a specified position.

#### [request.hpp](./lib/http_client/request.hpp) and [request.cpp](./lib/http_client/request.cpp)

The `HttpRequest` class prepares and sends HTTP requests. `set_body_raw()`
sets the data, and `post()` sends it. Internally, the client resolves the
server name using DNS, opens a TCP connection, sends the request, and
processes the response. It has a DNS timeout and code to close connections;
however, an occasional failure was observed after many requests.

#### [letter_recognition_test.cpp](./test/letter_recognition_test.cpp)

This is the experimental OCR version. For each drawing, it automatically
tests four chunk sizes (256, 512, 1024, and 2048 bytes) with three delays
(0, 100, and 250 ms). It prints one `RESULT` line for each of the 12
combinations, including the number of requests, failures, and timings.

### Switching between applications

#### [context.h](./lib/context/context.h) and [context.c](./lib/context/context.c)

`context.h` defines the offsets used to start each application. In
`context.c`, `jump_to_image()` disables interrupts for the current
application, locates the other application's vector table, changes the stack,
and jumps to its startup function. This lets the Pico run the other
application without reloading the firmware from the computer.

The switch from digit recognition to OCR was observed on the board. The
logout message was also displayed, but the complete return to the digit
screen was not recorded.
