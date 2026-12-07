# Homework 3 - LCD Digit Recognition

Maxime Fournier | IAS0360 | TalTech | 266045IV

## Project

This project uses the CNN trained in Homework 2 to recognize handwritten digits on a Raspberry Pi Pico W. The model was quantized to INT8. A correct three-digit password opens a second application for drawing and saving images on an SD card.

## Files

| File or directory | Content |
| --- | --- |
| `digit_recognition.cpp` | Authentication and inference |
| `src/` and `models/` | Model functions and weights |
| `lib/` and `ldscripts/` | Libraries and flash configuration |
| `application2/` | Drawing interface and SD card support |
| `test/` | Test programs |
| `scripts/` | Firmware merging and MNIST evaluation |
| `results/` and `report/` | Experimental data and report |
| `firmware/main.uf2` | Combined firmware |

## Compilation

Use the course Docker environment with the Pico SDK configured. From the repository root, initialize the libraries and compile Application 1:

```bash
git submodule update --init --recursive
cd lcd
mkdir -p build
cd build
cmake .. -DPICO_BOARD=pico_w -DPICO_NO_PICOTOOL=1
make -j$(nproc)
```

Then compile Application 2:

```bash
cd ../application2
mkdir -p build
cd build
cmake .. -DPICO_BOARD=pico_w -DPICO_NO_PICOTOOL=1 \
    -DSD_PROJECT_DIR="$(realpath ../sd_support)"
make -j$(nproc)
```

Return to `lcd/` and merge both binaries:

```bash
cd ../..
mkdir -p firmware
python3 scripts/merge_bins.py build/main.bin \
    application2/build/application2.bin firmware/main.uf2
```

If the BIN files are missing, generate them from the corresponding ELF files using `arm-none-eabi-objcopy -O binary`.

## Running the program

Hold BOOTSEL while connecting the Pico and copy `firmware/main.uf2` to the RPI-RP2 drive. If the combined firmware is already provided, compilation is not needed.

Draw the password `258` and press LOGIN. In the second application, use SAVE to store the drawing as a BMP and CSV on the FAT-formatted SD card. CLEAR erases the drawing. MENU then LOGOUT is intended to return to authentication. The final Logout test remains to be confirmed.

## Results

The INT8 model reached 98.93% accuracy on MNIST and 74% on 50 LCD samples. The mean inference time was 75.921 ms over three predictions. Further details are in the report.
