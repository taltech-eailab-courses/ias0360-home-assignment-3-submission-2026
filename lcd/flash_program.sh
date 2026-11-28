#!/usr/bin/env bash
# Flash Application 1 (digit_recognition, with boot2 at 0x10000000, 512 KB region)
# and Application 2 (letter_recognition, no boot2, at 0x10080000 = XIP_BASE + 0x80000, 1536 KB region).
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
APP1_UF2="$HERE/build/digit_recognition.uf2"
APP2_BIN="$HERE/build/letter_recognition.bin"
APP2_ADDR=0x10080000

for attempt in 1 2; do
    if lsusb | grep -q "2e8a:0003"; then
        break
    fi
    timeout 2 picotool reboot -f -u >/dev/null 2>&1 || true
    sleep 1
done

if ! lsusb | grep -q "2e8a:0003"; then
    echo "=================================================================="
    echo " ACTION NEEDED ONCE: Pico W is not in BOOTSEL mode yet."
    echo " Hold the white BOOTSEL button on the Pico W while unplugging"
    echo " and replugging its USB cable (waiting automatically)..."
    echo "=================================================================="
    until lsusb | grep -q "2e8a:0003"; do
        sleep 0.4
    done
    sleep 1
fi

picotool load "$APP1_UF2"
picotool load "$APP2_BIN" --offset "$APP2_ADDR"
picotool reboot
