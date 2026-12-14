#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
picotool_bin="${PICOTOOL:-picotool}"
"$picotool_bin" load -v build/digit_recognition.uf2
"$picotool_bin" load -v build/letter_recognition.bin --offset 0x10140000
"$picotool_bin" reboot
