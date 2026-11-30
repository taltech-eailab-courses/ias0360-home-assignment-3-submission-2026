#!/usr/bin/env bash
set -euo pipefail

BUILD_DIR="${1:-build}"
APP1_UF2="${BUILD_DIR}/digit_recognition.uf2"
APP2_BIN="${BUILD_DIR}/letter_recognition.bin"
APP2_OFFSET="0x10140000"

for attempt in 1 2 3; do
    if picotool load "${APP1_UF2}" -f; then
        break
    fi
    [[ "${attempt}" -eq 3 ]] && exit 1
    sleep 2
done

picotool load "${APP2_BIN}" --offset "${APP2_OFFSET}" -x
