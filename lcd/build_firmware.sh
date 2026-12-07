#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/../.." && pwd)"
BOARD="${1:-pico2_w}"

echo "=========================================================="
echo " Building Homework 3 LCD Firmware for target: ${BOARD}"
echo "=========================================================="

docker run --rm \
    -v "${REPO_ROOT}:/root" \
    -w "/root/homework3/lcd" \
    ias0360-2026:latest bash -c "
        set -euo pipefail
        mkdir -p build && cd build
        cmake .. -DPICO_BOARD=${BOARD}
        make -j\$(nproc) digit_recognition letter_recognition tensor_arena_test local_inference_test digit_recognition_test letter_recognition_test
        chown -R 1000:1000 /root/homework3/lcd/build
    "

echo ""
echo "Build complete! Key outputs:"
ls -lh "${SCRIPT_DIR}/build/digit_recognition.uf2" \
       "${SCRIPT_DIR}/build/letter_recognition.bin" \
       "${SCRIPT_DIR}/build/digit_recognition_test.uf2" \
       "${SCRIPT_DIR}/build/letter_recognition_test.uf2"
