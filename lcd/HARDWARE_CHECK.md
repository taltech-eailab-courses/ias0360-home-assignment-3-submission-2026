# Assignment 3 LCD hardware checks

The custom CNN comes from Assignment 2, experiment `more_epochs`. The model
accepts one 28 × 28 grayscale image and returns ten scores for digits 0–9.
The export quantizes the network using 512 MNIST training images. Its input
and output are unsigned bytes. The exported file is 19,424 bytes and correctly
classifies 9,854 of 10,000 MNIST test images (98.54%) on the host. The original
model scored 98.56%. These figures measure MNIST accuracy before Pico deployment.

## Standalone digit test

1. Hold BOOTSEL while plugging the Pico into the Mac. Copy
   `build/digit_recognition_test.uf2` to the RPI-RP2 volume. Wait for reboot.
2. Open the Pico USB serial port and draw a digit in one box. Tap LOGIN.
   Confirm that the LCD displays the prediction and that serial output reports
   the slot, prediction and model call duration in microseconds.
3. Collect 50 new drawings, with five attempts for each digit 0 through 9.
   Clear the drawing between batches. Use three boxes per batch if convenient.
   Record the intended label before reading the prediction. Include failures
   and record each drawing only once. Leave unused boxes blank.
4. Record each attempt in `attempts.csv` with columns
   `expected,predicted,inference_us`. Record an inference failure as `-1`.
   Calculate correct/total, correct/total per digit, and mean inference latency
   from the serial times. Explain misclassifications and report the weakest
   digit. Fill in the actual tensor arena usage printed on boot.

## Switch between applications

Flash both programs using `flash_program.sh` after the standalone test.
Through the digit UI, enter 2, 7, and 4 left to right and tap LOGIN.
Confirm that a wrong sequence stays in the digit UI. On a successful sequence,
the firmware uses the course context jump to load application 2. In its
dropdown menu, tap LOGOUT and confirm that the digit UI starts again. Record
both observed transitions in the report.

The digit program is linked at 0x10000000. Its vector table follows the 256-byte
boot stage at 0x10000100. The letter program is linked and flashed at
0x10140000, with its vector table at that address. The context routine loads
the target stack pointer and reset handler from its vector table. On a 2 MiB
Pico W, the flash ends at 0x10200000, so the second program has at most 768 KiB
at this offset. The first app's linker region is capped at 512 KiB.

Application 2 provides the drawing UI and logout for the required switch.
The optional server OCR experiment is outside this implementation.

Run `python3 score_attempts.py attempts.csv` to summarize the recorded trials.
