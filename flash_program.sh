#!/bin/bash

picotool load "build/app1_pin_recognition.uf2" -f
picotool load "build/app2_digit_recognition.bin" --offset 0x10140000 -f -x