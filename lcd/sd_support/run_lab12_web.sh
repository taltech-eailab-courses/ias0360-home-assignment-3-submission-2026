#!/usr/bin/env bash
set -euo pipefail
python3 -m pip install -r "$(dirname "$0")/requirements_lab12.txt"
exec python3 "$(dirname "$0")/pico_sd_web_lab12.py" "$@"
