# HA3: Gesture Login + Air-Writing (Raspberry Pi Pico W)

Two applications share the Pico's flash. Application 1 is a gesture login. After the correct gestures it jumps to Application 2, which records characters with the IMU, stores them on the SD card, and uploads them to the OCR server.

## What the applications do

**Application 1 (`application1.cpp`, flash `0x10000000`)**
- Shows the target sequence **ring → triangle → wing**, one gesture at a time.
- Records 3 s of accelerometer data per attempt and classifies it with the TFLite model (HA2 CNN, 6 classes).
- A correct gesture advances the sequence. A wrong gesture or a 20 s timeout resets it.
- After all three gestures are correct, it calls `jump_to_image(APP2_OFFSET)` to start Application 2.

**Application 2 (`application2.cpp`, flash `0x10140000`)**
- Starts with a red LED and initialises the IMU, the SD card, and Wi-Fi.
- For each character: 2 s get-ready, 0.2 s hold still (baseline for gravity and bias), then 3 s of writing. The trajectory is computed and written to `CHAR_<n>.TXT` on the SD card.
- After all characters are stored, it reads each `CHAR_<n>.TXT` back from the SD card and POSTs it to `/api/v1/air_writing`, one character per request.
- After a logout delay, it deinitialises Wi-Fi and the SD card and jumps back to Application 1.

## LED colours

| Colour | Application 1 | Application 2 |
|---|---|---|
| Red | Initialising; wrong gesture or failed recognition | App 2 started (set before USB init) |
| Blue | Waiting before the next gesture | Get-ready countdown; waiting before the jump |
| Green | Recording; correct gesture | Recording (hold still and writing) |
| Yellow | Processing the recording | Estimating trajectory; connecting and uploading |
| Magenta | - | No SD card; upload failed |
| Cyan | - | Upload accepted |
| White | - | About to jump back to Application 1 |

The LED is a WS2812 on GPIO 4.

## Build

Run from `submission/ha3/imu/`. Use your own server address and Wi-Fi details:

```bash
cmake -S . -B build -DPICO_BOARD=pico_w \
  -DAW_SERVER_HOST=<server-ip> -DAW_SERVER_PORT=5001 \
  -DAW_WIFI_SSID=<ssid> -DAW_WIFI_PASSWORD='<password>'
cmake --build build --target application1 application2 -j4
```

Output: `build/application1.uf2` and `build/application2.bin`. The test binaries (`tensor_arena_test`, `local_inference_test`, `gesture_recognition_test`, `letter_recognition_test`, ...) are built with the default target.

Run the server locally (see `lab_2_4/MLES_server_app`). It listens on port 5001 by default.

## Flash

Put the Pico in BOOTSEL mode, then:

```bash
picotool load build/application1.uf2
picotool load build/application2.bin --offset 0x10140000
```

The offset must match `ldscripts/application2_memmap.ld`. Application 2 is limited to 768 KB, from `0x10140000` to the end of flash.

## Fallback: `old/` folder

The earlier build, which is not restructured, is kept in `old/`. Use it if the restructured build does not work. Build it the same way from `old/`.

**Known status of the old build:** the LCD display did not work, and the LCD template was only slightly used. The LCD code in `lib/lcd/` is not verified.

## Known issues

- The Wi-Fi credentials and server address are passed at configure time. Do not commit them.
- The SD driver uses SDIO by default. Set `AW_SD_USE_SPI` in `config/hw_config.c` to use SPI instead.
- The restructured build has not been verified on hardware yet.
