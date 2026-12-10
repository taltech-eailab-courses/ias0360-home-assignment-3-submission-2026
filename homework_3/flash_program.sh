#!/bin/bash
PICOTOOL="$(dirname "$0")/build/_deps/picotool/picotool"
"$PICOTOOL" load -f build/application1.uf2
"$PICOTOOL" load -f build/application2.uf2
