#!/usr/bin/env bash
# Classroom & Desk Demo Launcher for IAS0360 Home Assignment 3 (Dual-Application Pico W)
# Flashes Application 1 (0x10000000, PIN "2567") + Application 2 (0x10080000, "TalTech" Wi-Fi OCR)
# and streams live human-readable status from the Pico W over USB serial.
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
UF2="$HERE/lcd/build/digit_recognition.uf2"
BIN="$HERE/lcd/build/letter_recognition.bin"

if [ ! -f "$UF2" ] || [ ! -f "$BIN" ]; then
    echo "Missing firmware binaries in $HERE/lcd/build — build first (see README.md)." >&2
    exit 1
fi

if [ "$(uname -s)" = "Darwin" ]; then
    VM=ias0360-ubuntu
    SSH=(ssh -p 2222 -i "$HOME/.ssh/id_ed25519_ias0360" -o BatchMode=yes)
    VBoxManage list runningvms | grep -q "\"$VM\"" || VBoxManage startvm "$VM" --type headless
    echo ">> Connecting to $VM VM..."
    until "${SSH[@]}" -o ConnectTimeout=3 joosep@127.0.0.1 true 2>/dev/null; do sleep 2; done
    exec "${SSH[@]}" -t joosep@127.0.0.1 "/media/sf_repo/submission/$(basename "$HERE")/start.sh" "$@"
fi

if [ "${1:-}" != "--monitor-only" ]; then
    echo ">> Flashing App 1 (digit_recognition @ 0x10000000) + App 2 (letter_recognition @ 0x10080000)..."
    (cd "$HERE/lcd" && ./flash_program.sh)
fi

echo
echo "=================================================================="
echo " IAS0360 HA3 LIVE DEMO READY ON RASPBERRY PI PICO W"
echo "  1) App 1 (PIN screen): Draw  2  5  6  7  in the 4 boxes -> SUBMIT"
echo "  2) Watch automatic bare-metal switch -> App 2 (0x10080000)"
echo "  3) App 2 joins Wi-Fi -> Draw a word (e.g. OCR) -> SUBMIT"
echo "  4) Tap MENU -> LOGOUT to switch back to App 1 (0x10000100)"
echo "  (Press Ctrl-C anytime to close monitor; Pico keeps running!)"
echo "=================================================================="
echo

while true; do
    PORT=""
    for p in /dev/pico /dev/ttyACM0 /dev/ttyACM1; do
        if [ -e "$p" ]; then PORT="$p"; break; fi
    done
    if [ -n "$PORT" ]; then
        stty -F "$PORT" raw 115200 -echo -hupcl 2>/dev/null || true
        cat "$PORT" 2>/dev/null || true
        echo ">> [USB re-enumerating across context switch...]"
    fi
    sleep 0.4
done
