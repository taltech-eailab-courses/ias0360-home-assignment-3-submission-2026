# Home Assignment 3 — LCD

This submission contains the LCD image-recognition project in `lcd/` and the separate Lab 3.2 LCD project in `lcd/lab_3.2/`.

The MNIST model support files are in `lcd/support/mnist/`. The TFLite Micro library is located at `lcd/lib/pico-tflmicro/`; its upstream Git URL is recorded in `.gitmodules`.

To build the main LCD project, configure CMake from `lcd/` using the Pico SDK environment. The Lab 3.2 LCD project has its own `CMakeLists.txt` in `lcd/lab_3.2/`.

But in general the original I used for the assignment is /build_hw3. /build I have not tested it since I had to format it for the assignment demanded structure and I can't test it since I gave back the pico 

To flash, I used:

```bash
picotool load application1.uf2
picotool load application2.bin --offset 0x10140000
picotool reboot


