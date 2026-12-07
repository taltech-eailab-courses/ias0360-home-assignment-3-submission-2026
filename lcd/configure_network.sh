#!/usr/bin/env bash
set -euo pipefail

if [[ $# -lt 1 ]]; then
    echo "Usage: $0 <watchdogs_wifi_password> [host_pc_ip]"
    echo "If [host_pc_ip] is omitted, it is auto-detected from the active Wi-Fi interface."
    exit 1
fi

WIFI_PASS="$1"
HOST_IP="${2:-}"

if [[ -z "${HOST_IP}" ]]; then
    HOST_IP="$(hostname -I | awk '{print $1}')"
fi

if [[ -z "${HOST_IP}" ]]; then
    echo "Could not auto-detect host IP. Pass it explicitly as the 2nd argument."
    exit 1
fi

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REQ_HPP="${SCRIPT_DIR}/lib/http_client/request.hpp"

python3 - "${REQ_HPP}" "${HOST_IP}" "${WIFI_PASS}" <<'PY'
import re, sys
path, host_ip, wifi_pass = sys.argv[1:4]
with open(path, "r") as f:
    src = f.read()
src = re.sub(r'const char HOST\[\] = ".*?";', f'const char HOST[] = "{host_ip}";', src)
src = re.sub(r'const char WIFI_SSID\[\] = ".*?";', 'const char WIFI_SSID[] = "watchdogs";', src)
src = re.sub(r'const char WIFI_PASSWORD\[\] = ".*?";', f'const char WIFI_PASSWORD[] = "{wifi_pass}";', src)
with open(path, "w") as f:
    f.write(src)
print(f"Updated {path}: HOST={host_ip}, WIFI_SSID=watchdogs")
PY

"${SCRIPT_DIR}/build_firmware.sh"
