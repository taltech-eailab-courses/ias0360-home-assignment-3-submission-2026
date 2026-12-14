# Assignment 3 LCD defense guide

## A 45-second opening you can say aloud

“In Assignment 2, I trained a small convolutional network to recognize digits from zero to nine. For Assignment 3, I converted that model to TensorFlow Lite and ran it directly on a Pico W. When I tap LOGIN, the Pico converts each touchscreen drawing into a 28-by-28 grayscale image, classifies it, and shows the prediction. I tested 50 fresh drawings and got 47 correct. Six was the hardest digit, with three correct out of five. I also timed three model calls on the Pico, averaging 31.28 milliseconds. In the integrated firmware, the predicted sequence 2, 7, 4 opens a second app stored in flash. The Logout button returns to the digit app. I verified both switches on the board.”

## Follow one drawing through the system

1. **Capture.** The LCD touch driver captures stroke coordinates. The digit app stores them in a drawing buffer for each box.
2. **Preprocess.** On LOGIN, the firmware finds the smallest rectangle containing the ink, resizes the digit to fit in a 20 × 20 region while preserving its shape, and centers it on a dark 28 × 28 canvas. This makes arbitrary touchscreen drawings closer to the inputs the CNN saw during training.
3. **Quantize the input.** The trained model used grayscale divided by 255. The deployed model uses unsigned bytes. The firmware maps each normalized value to the model tensor using its scale and zero point. With scale about 1/255 and zero point 0, a grayscale pixel of 128 maps to about byte 128.
4. **Run inference.** TensorFlow Lite Micro evaluates the fixed network on the Pico. The output has ten scores. If score index 6 is largest, the app predicts 6. The Pico logs the model call time over USB serial.
5. **Use the prediction.** The standalone test displays the predictions. The integrated app additionally compares the three predicted digits, in order, with 2, 7, 4. That fixed sequence is why the screen always shows **Expected 2, 7, 4**. The accuracy experiment compares **Predicted** with what was actually drawn.

## Know the numbers and what they measure

| Number | What it means |
|---|---|
| 14,410 parameters | Size of the custom CNN architecture in learned values. Two convolution layers with 8 and 16 filters, each followed by max pooling, then a 32-unit dense layer and ten output scores. |
| 19,424 bytes | Size of the exported TensorFlow Lite file. It includes the quantized weights and model structure. |
| 98.56% → 98.54% | MNIST test accuracy before and after quantization, evaluated on the host. The difference is 0.02 percentage points. |
| 47/50 = 94% | Accuracy on 50 fresh drawings on the Pico, with five drawings per digit. Digit 6 scored 3/5, digit 8 scored 4/5, and every other digit scored 5/5. |
| 31.28 ms | Mean of three model calls on the Pico. The readings were 31.451, 31.232, and 31.161 ms. Drawing, preprocessing, and display updates were outside the timer. |
| 96 KiB | Configured tensor arena capacity. This is working RAM reserved for inference. Actual arena consumption was not captured. |

In the 50-drawing test, the three errors were **6 → 0**, **6 → 8**, and **8 → 0**. The extra timing batch was **346 → 345** and is separate from the 50 trials. With five trials per digit, one mistake changes that digit’s score by 20 percentage points. These results describe your drawings and setup. Rounded shapes are a plausible contributor to the errors, but you did not run a controlled experiment to establish the cause.

## Explain the switch without memorizing assembly

Think of the two apps as two firmware images at different addresses on one flash chip.

- On a successful login, the digit app stores a one-time request in a watchdog scratch register and triggers a reset. After normal flash startup, the digit app reads and clears the request before starting USB or the LCD.
- The firmware reads the letter app’s **vector table**. Its first entry gives the initial stack pointer, and its second gives the reset handler, the code that starts the app. The Pico points interrupts at the letter app’s vector table, sets its stack pointer, and branches to that reset handler.
- **MENU → LOGOUT** clears the boot request and resets the board. Normal startup opens the digit app again. The apps switch by rebooting, so they do not run side by side.

| Address | Meaning |
|---|---|
| `0x10000000` | Flash base and start of the digit image. Its vector table is at `0x10000100`, after the 256-byte boot stage. |
| `0x10140000` | Start of the letter image and its vector table. |
| `0x10200000` | First address beyond the board’s 2 MiB flash. |

The letter offset is `0x10140000 − 0x10000000 = 0x00140000`. That leaves `0x10200000 − 0x10140000 = 0x000C0000`, or **768 KiB**, for application 2. The digit app’s linker region is capped at 512 KiB, so the regions are separate. The packer, linker, and flashing command must agree on the letter address. A linker script determines where the app expects to run. The flashing command determines where the bytes actually go.

## Likely questions

**Did you train on the Pico?**
Training was done in Assignment 2 on the host. The Pico takes fresh images and runs the pretrained model’s inference locally.

**Why quantize?**
Integer quantization reduces the size of the deployed network and allows the Pico to use integer operations. I calibrated it with 512 MNIST training images, then compared the two models on the same 10,000 held-out MNIST test images.

**Why is MNIST accuracy higher than touchscreen accuracy?**
The MNIST test images and fresh LCD drawings come from different capture processes. My touchscreen sample also contains just 50 drawings from one user. Those results measure different conditions.

**Why does login show success and then wait three seconds if inference is only 31 ms?**
The success screen has an intentional three-second delay before reboot. The 31 ms measures one model call, excluding the user interface and restart.

**What failed before the final demo?**
The model recognized the login, but the letter app did not start. USB flash readback showed erased bytes at its intended base after the combined UF2 copy. I programmed the letter binary directly at 0x10140000 with picotool and verified both images by comparing flash contents with the build outputs. Login and logout passed after that.

**Does the letter app run OCR?**
The required switch was demonstrated with the letter interface and its Logout action. The server OCR experiment was optional and outside this implementation.

**What would you improve?**
Collect more drawings from several people, time more model calls, and record actual arena usage at boot. Save the preprocessed inputs for failed predictions so the next test can distinguish poor stroke capture from a model error.

## Files to show during the defense

- [Report](report/report.pdf) and [recorded touchscreen attempts](lcd/attempts.csv)
- [Model export](lcd/export_model.py) and [measured USB timings](lcd/timing_serial.log)
- [Touch capture and preprocessing](lcd/lib/lcd/LCD_digit.cpp) and [inference loop](lcd/src/digit_application.hpp)
- [TensorFlow Lite Micro wrapper](lcd/lib/model/model.cpp) and [context switch](lcd/lib/context/context.c)
- [Letter memory map](lcd/ldscripts/letter_recognition_memmap.ld) and [verified flashing sequence](lcd/flash_program.sh)
