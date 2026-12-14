# IAS0360 Home Assignment 3 · LCD digit recognition

## Model and conversion

The model is the custom CNN from the `more_epochs` experiment in Assignment 2.
It takes a single grayscale image of shape 1 × 28 × 28 × 1 and returns ten
digit scores. The trained CNN scored 98.56% on the MNIST test split.
Integer quantization used 512 representative images from the training split.
The resulting 19,424-byte TensorFlow Lite model scored 98.54% (9,854/10,000)
on the same MNIST test split. The 0.02 percentage point change describes
quantization on the host. The touchscreen experiment measures on-device accuracy.

## Pico inference

The LCD application captures touch points into a drawing buffer. It crops
the foreground, preserves its aspect ratio when resizing to fit within
20 × 20 pixels, and centers it on a dark 28 × 28 canvas. The firmware applies
the input tensor's scale and zero point before calling TensorFlow Lite Micro.
The output index with the largest score is the predicted digit. The arena is
provisioned at 96 KiB. Actual arena bytes used are printed by the firmware.

## Real-time experiment

The Pico correctly classified 47 of 50 fresh touchscreen drawings (94%).
Each digit was drawn five times. Digits 0, 1, 2, 3, 4, 5, 7 and 9 scored
5/5. Digit 8 scored 4/5 and digit 6 scored 3/5.

Digit 6 was the hardest in this sample. In one batch, the two drawings of 6
were classified as 0 and 8. The other error was an 8 classified as 0.
These digits share rounded strokes. Predictions alone cannot show whether
the errors came from the handwriting, preprocessing, or the classifier.
With five drawings per digit, each error changes the per-digit score by
20 percentage points.

Predictions were recorded from the display in `attempts.csv`. In a
separate three-drawing timing check, the Pico reported inference durations
of 31.451, 31.232, and 31.161 ms over USB serial (`timing_serial.log`).
The mean was 31.281 ms per model call, excluding drawing and preprocessing.
The timing batch was drawn as 3, 4, 6 and classified as 3, 4, 5. The timing
batch was outside the 50-drawing accuracy trial.
Actual tensor arena usage still needs a boot-time serial measurement.

## Context switching and flash

The authentication app predicts the three boxes left to right. A match to
2, 7, 4 sets a boot request in a watchdog scratch register and reboots the Pico.
After normal flash initialization, the digit app consumes the request before
starting USB or the LCD. It loads the letter application's vector table, sets
the stack pointer, and jumps to the letter application's reset handler. Logout
clears the boot request and reboots to the digit application's normal entry.
The digit vector table is at 0x10000100, 256 bytes after its flash base. The letter firmware is linked
and flashed at 0x10140000. The region remaining before the end of a 2 MiB
Pico W flash is 768 KiB. The digit linker script caps app 1 at 512 KiB.
The two linked ranges must fit in flash and must not overlap.

The first board test accepted the valid sequence but stalled on the redirect
screen. Subsequent USB readback found erased bytes at the letter application's
base after copying the combined UF2. The letter binary was then programmed
directly at 0x10140000 with picotool. Readback verified both application images
against the build outputs. On the board retest, entering 2, 7, 4 and tapping
LOGIN opened the letter drawing screen. Selecting MENU → LOGOUT returned
to the digit screen.
