#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

if command -v picotool >/dev/null 2>&1; then
    cd "${SCRIPT_DIR}"
    picotool load -f build/digit_recognition.uf2
    picotool load -f build/letter_recognition.bin --offset 0x10140000
    picotool reboot
else
    REPO_ROOT="$(cd "${SCRIPT_DIR}/../.." && pwd)"
    docker run --rm \
        --privileged \
        -v /dev/bus/usb:/dev/bus/usb:z \
        -v "${REPO_ROOT}:/root" \
        -w "/root/homework3/lcd" \
        ias0360-2026:latest bash -c "
            set -e
            picotool load -f build/digit_recognition.uf2
            picotool load -f build/letter_recognition.bin --offset 0x10140000
            picotool reboot
        "
fi
