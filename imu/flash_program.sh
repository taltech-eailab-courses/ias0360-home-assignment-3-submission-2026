#!/bin/bash

picotool load build/gesture_recognition.uf2
picotool load build/letter_recognition.bin --offset 0x10100000 # LETTER_APP_OFFSET in lib/context/context.h
