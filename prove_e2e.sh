#!/usr/bin/env bash
# Self-contained End-to-End Hardware Proof & Multi-Location Wi-Fi Helper for IAS0360 HA3
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PY="/opt/homebrew/bin/python3"
[ -x "$PY" ] || PY="python3"
exec "$PY" "$HERE/lcd/scripts/prove_ha3_e2e.py" "$@"
