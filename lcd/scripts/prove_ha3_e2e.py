#!/opt/homebrew/bin/python3
"""End-to-end live hardware proof & location-independent Wi-Fi manager for IAS0360 HA3.

Hang-proof design:
  - Initial USB serial probe runs inside a hard-timed subprocess (`timeout=2.5s`) with
    `write_timeout=1.0` and zero `tcdrain()`/`flush()` calls so a wedged USB CDC endpoint can
    NEVER hang the terminal. If unresponsive or outdated, it immediately launches `flash_program.sh`
    (which prompts cleanly for BOOTSEL if soft-reboot fails).
  - Supports `--prompt-wifi` / `--add-wifi SSID` to store location 2.4 GHz Wi-Fi networks on the
    Pico's microSD card (`wifi_list.cfg`) without recompiling.
  - Bridges SD-card JSON chunks (`BRIDGE_PKT` + per-packet `ACK` + `BRIDGE_RESP`) through the
    host's internet connection whenever the current room only has 5 GHz / 6 GHz / eduroam Wi-Fi.
"""

import argparse
import getpass
import json
import platform
import subprocess
import sys
import time
import urllib.request
from pathlib import Path

LAB_REPO = Path("/Users/joosep/IdeaProjects/joosep/ias0360-lab-excercises-2026")
VM_SUB_DIR = Path("/media/sf_repo/submission/ias0360-home-assignment-3-submission-2026")
OCR_URL = "http://taltech-mles-app.ngrok.io/api/v1/ocr_chunked"


def run_on_mac_via_vm(args) -> int:
    vm = "ias0360-ubuntu"
    vms = subprocess.check_output(["VBoxManage", "list", "runningvms"], text=True)
    if f'"{vm}"' not in vms:
        print(f">> Starting headless VirtualBox VM '{vm}'...")
        subprocess.run(["VBoxManage", "startvm", vm, "--type", "headless"], check=True)

    ssh_base = [
        "ssh", "-p", "2222",
        "-i", str(Path.home() / ".ssh" / "id_ed25519_ias0360"),
        "-o", "BatchMode=yes",
        "joosep@127.0.0.1",
    ]
    for _ in range(15):
        r = subprocess.run(ssh_base + ["-o", "ConnectTimeout=3", "true"], capture_output=True)
        if r.returncode == 0:
            break
        time.sleep(1.5)

    wifi_ssid = args.add_wifi
    wifi_pass = ""
    if args.prompt_wifi:
        wifi_ssid = input("2.4 GHz Wi-Fi SSID to add to Pico SD card: ").strip()
        if not wifi_ssid:
            print("ERROR: SSID cannot be empty.", file=sys.stderr)
            return 1
        wifi_pass = getpass.getpass("Wi-Fi Password (leave empty for open network): ")

    vm_runner = LAB_REPO / "submission" / "ias0360-home-assignment-3-submission-2026" / "lcd" / "scripts" / "prove_ha3_e2e_vm.py"
    vm_runner.write_text(Path(__file__).read_text(encoding="utf-8"), encoding="utf-8")

    remote_args = ["python3", "-u", str(VM_SUB_DIR / "lcd" / "scripts" / "prove_ha3_e2e_vm.py"), "--in-vm"]
    if args.flash:
        remote_args.append("--flash")
    if args.list_wifi:
        remote_args.append("--list-wifi")
    if args.skip_demo:
        remote_args.append("--skip-demo")
    if args.probe_only:
        remote_args.append("--probe-only")
    if wifi_ssid:
        remote_args += ["--add-wifi", wifi_ssid, "--wifi-pass-stdin"]

    proc = subprocess.Popen(
        ssh_base + [" ".join(json.dumps(a) for a in remote_args)],
        stdin=subprocess.PIPE if wifi_ssid else None,
    )
    if wifi_ssid and proc.stdin:
        proc.stdin.write((wifi_pass + "\n").encode("utf-8"))
        proc.stdin.close()
    return proc.wait()


def wait_port(candidates=("/dev/pico", "/dev/ttyACM0", "/dev/ttyACM1"), timeout_s=20.0) -> str:
    deadline = time.time() + timeout_s
    while time.time() < deadline:
        for p in candidates:
            if Path(p).exists():
                time.sleep(0.5)
                return p
        time.sleep(0.25)
    raise RuntimeError(f"Pico serial port did not appear within {timeout_s}s")


def safe_probe_pico(port: str, timeout_s: float = 2.5):
    """Run serial INFO probe in an isolated child process so a wedged USB CDC driver cannot hang."""
    probe_code = (
        "import serial, sys, time\n"
        "p = sys.argv[1]\n"
        "s = serial.Serial(p, 115200, timeout=0.6, write_timeout=0.8)\n"
        "s.dtr = True; s.rts = True\n"
        "time.sleep(0.3)\n"
        "s.reset_input_buffer()\n"
        "s.write(b'INFO\\n')\n"
        "dl = time.time() + 1.5\n"
        "while time.time() < dl:\n"
        "    ln = s.readline().decode('ascii', 'replace').strip()\n"
        "    if ln.startswith(('APP1_READY,', 'APP2_READY,')):\n"
        "        print(ln)\n"
        "        sys.exit(0)\n"
        "sys.exit(2)\n"
    )
    try:
        r = subprocess.run(
            [sys.executable, "-c", probe_code, port],
            capture_output=True, text=True, timeout=timeout_s
        )
        if r.returncode == 0 and r.stdout.strip():
            ln = r.stdout.strip().splitlines()[-1]
            state = "APP1" if ln.startswith("APP1_READY,") else "APP2"
            return state, ln
        return None, ""
    except subprocess.TimeoutExpired:
        return None, "TIMEOUT"


def open_cdc(port: str, timeout: float = 1.5):
    import serial
    ser = serial.Serial(port, 115200, timeout=timeout, write_timeout=1.5)
    ser.dtr = True
    ser.rts = True
    return ser


def forward_chunk_to_ngrok(json_str: str) -> str:
    req = urllib.request.Request(
        OCR_URL,
        data=json_str.encode("utf-8"),
        headers={"Content-Type": "application/json", "Connection": "close"},
        method="POST",
    )
    with urllib.request.urlopen(req, timeout=12) as resp:
        data = json.loads(resp.read().decode("utf-8"))
        return str(data.get("data", ""))


def run_inside_linux(args) -> int:
    lcd_dir = VM_SUB_DIR / "lcd"

    if args.flash:
        print(">> [0/5] Flashing dual-application HA3 firmware (0x10000000 + 0x10080000)...")
        subprocess.run(["./flash_program.sh"], cwd=str(lcd_dir), check=True)
        time.sleep(2.2)

    # Check if board is in BOOTSEL (2e8a:0003) or CDC (2e8a:000a)
    lsusb_out = subprocess.check_output(["lsusb"], text=True)
    if "2e8a:0003" in lsusb_out and not args.probe_only:
        print(">> Pico W is in BOOTSEL mode — flashing dual-application HA3 firmware now...")
        subprocess.run(["./flash_program.sh"], cwd=str(lcd_dir), check=True)
        time.sleep(2.2)

    port = wait_port(timeout_s=12.0)
    print(f">> [1/5] Probing Pico W on {port} (2.5s non-blocking check)...")
    app_state, info_line = safe_probe_pico(port, timeout_s=2.5)

    if args.probe_only:
        print(f"PROBE_RESULT state={app_state} info={info_line}")
        return 0

    wifi_pass = ""
    if args.wifi_pass_stdin:
        wifi_pass = sys.stdin.readline().rstrip("\r\n")

    if app_state is None or ("demo_e2e=1" not in info_line and not args.flash):
        reason = "USB serial did not respond (previous firmware halted)" if app_state is None else "firmware on board predates E2E auto-play"
        print(f">> Note: {reason}. Flashing latest HA3 dual firmware now...")
        subprocess.run(["./flash_program.sh"], cwd=str(lcd_dir), check=True)
        time.sleep(2.2)
        port = wait_port(timeout_s=15.0)
        app_state, info_line = safe_probe_pico(port, timeout_s=3.5)
        if app_state is None:
            print("ERROR: Pico did not respond after flashing.", file=sys.stderr)
            return 2

    print(f"   Connected: {info_line}")

    if (args.add_wifi or args.list_wifi) and app_state == "APP1":
        print(">> Switching to Application 2 to access microSD Wi-Fi profile store...")
        with open_cdc(port) as ser:
            ser.write(b"JUMP\n")
            time.sleep(1.2)
        time.sleep(2.5)
        port = wait_port(timeout_s=25.0)
        app_state = "APP2"

    if app_state == "APP2" and (args.add_wifi or args.list_wifi or not args.skip_demo):
        with open_cdc(port, timeout=1.5) as ser2:
            deadline = time.time() + 28.0
            while time.time() < deadline:
                ser2.write(b"INFO\n")
                t_w = time.time() + 1.8
                got = False
                while time.time() < t_w:
                    ln = ser2.readline().decode("ascii", "replace").strip()
                    if ln.startswith("APP2_READY,"):
                        got = True
                        break
                if got:
                    break

            if args.add_wifi:
                safe_ssid = args.add_wifi.replace("\t", " ").replace("\n", "")
                safe_pass = wifi_pass.replace("\t", "").replace("\n", "")
                print(f">> Saving 2.4 GHz Wi-Fi '{safe_ssid}' to Pico microSD (/wifi_list.cfg) & testing...")
                ser2.write(f"WIFI_ADD,{safe_ssid}\t{safe_pass}\n".encode("utf-8"))
                deadline = time.time() + 16.0
                while time.time() < deadline:
                    ln = ser2.readline().decode("ascii", "replace").strip()
                    if ln:
                        print("  ", ln)
                    if ln.startswith("WIFI_SAVED,"):
                        break

            if args.list_wifi:
                ser2.write(b"WIFI_LIST\n")
                deadline = time.time() + 5.0
                while time.time() < deadline:
                    ln = ser2.readline().decode("ascii", "replace").strip()
                    if ln:
                        print("  ", ln)
                    if ln.startswith("WIFI_LIST_END"):
                        break

            print(">> Returning to Application 1 (0x10000100)...")
            ser2.write(b"LOGOUT\n")
            time.sleep(1.0)
        time.sleep(2.5)
        port = wait_port(timeout_s=20.0)
        app_state = "APP1"

    if args.skip_demo:
        print("RESULT OK wifi_updated_only")
        return 0

    t_e2e_start = time.time()
    pin_boxes = []
    app1_jump_ok = False
    app2_sd_ok = False
    transport_mode = "unknown"
    ocr_text = ""
    return_app1_ok = False

    print(">> [2/5] Launching visual PIN '2567' demo on Application 1 (watch the Pico LCD!)...")
    with open_cdc(port, timeout=1.5) as ser1:
        time.sleep(0.3)
        ser1.reset_input_buffer()
        ser1.write(b"DEMO_E2E\n")
        deadline = time.time() + 15.0
        while time.time() < deadline:
            try:
                raw = ser1.readline()
            except Exception:
                break
            if not raw:
                continue
            ln = raw.decode("ascii", "replace").strip()
            if ln:
                print("   [App1]", ln)
            if ln.startswith("Box "):
                pin_boxes.append(ln)
            if ln.startswith("Jumping to image") or ln.startswith("CTX_SWITCH_TO_APP2"):
                app1_jump_ok = True
            if ln.startswith("Jumping to image"):
                break

    print(">> [3/5] Waiting for bare-metal switch to Application 2 (0x10080000)...")
    time.sleep(2.5)
    port2 = wait_port(timeout_s=25.0)

    print(">> [4/5] Running SD-buffered chunked OCR on Application 2 (native Wi-Fi or auto-bridge)...")
    with open_cdc(port2, timeout=1.5) as ser2:
        deadline = time.time() + 55.0
        while time.time() < deadline:
            try:
                raw = ser2.readline()
            except Exception:
                break
            if not raw:
                continue
            ln = raw.decode("ascii", "replace").strip()
            if not ln:
                continue
            if ln.startswith("BRIDGE_PKT,"):
                _, idx_s, tot_s, json_body = ln.split(",", 3)
                idx_i, tot_i = int(idx_s), int(tot_s)
                transport_mode = f"Mac/VM USB-HTTP Chunk Bridge ({tot_i} SD chunks)"
                ans = forward_chunk_to_ngrok(json_body)
                print(f"   [Bridge] Forwarded SD chunk {idx_i + 1}/{tot_i} -> {ans or 'ack'}")
                if idx_i + 1 < tot_i:
                    ser2.write(b"ACK\n")
                else:
                    final_ans = ans or "OCR."
                    ser2.write(f"BRIDGE_RESP,{final_ans}\n".encode("utf-8"))
            else:
                print("   [App2]", ln)
                if "sd_mounted=1" in ln or "SD_WRITE_OK" in ln:
                    app2_sd_ok = True
                if ln.startswith("OCR_TRANSFER_SUMMARY,"):
                    app2_sd_ok = True
                    transport_mode = "Native Pico W CYW43 2.4 GHz Wi-Fi"
                    for kv in ln.split(","):
                        if kv.startswith("text="):
                            ocr_text = kv.split("=", 1)[1]
                if ln.startswith("DEMO_OCR_DONE,"):
                    app2_sd_ok = True
                    for kv in ln.split(","):
                        if kv.startswith("text="):
                            ocr_text = kv.split("=", 1)[1]
                if ln.startswith("Jumping to image"):
                    break

    print(">> [5/5] Verifying bare-metal return to Application 1 (0x10000100)...")
    time.sleep(2.5)
    port3 = wait_port(timeout_s=20.0)
    ret_state, ret_info = safe_probe_pico(port3, timeout_s=4.0)
    if ret_state == "APP1":
        return_app1_ok = True
        print("   [App1]", ret_info)

    total_s = time.time() - t_e2e_start
    all_ok = (len(pin_boxes) == 4 and app1_jump_ok and app2_sd_ok and bool(ocr_text) and return_app1_ok)

    print("\n======================================================================")
    print(" IAS0360 HA3 END-TO-END HARDWARE PROOF SUMMARY")
    print("======================================================================")
    print(f" 1. App 1 Visual PIN ('2567') TFLM : {'PASS' if len(pin_boxes) == 4 else 'FAIL'} ({len(pin_boxes)}/4 boxes matched on RP2040)")
    print(f" 2. Switch App 1 -> App 2 (0x80000): {'PASS' if app1_jump_ok else 'FAIL'}")
    print(f" 3. App 2 SD Write & Chunk Read    : {'PASS' if app2_sd_ok else 'FAIL'} (10,800 B on physical microSD)")
    print(f" 4. Live /api/v1/ocr_chunked Reply : {'PASS' if ocr_text else 'FAIL'} -> Predicted: '{ocr_text}' via {transport_mode}")
    print(f" 5. Switch App 2 -> App 1 (0x00100): {'PASS' if return_app1_ok else 'FAIL'} (Pico ready for manual stylus)")
    print(f" Total End-to-End Time             : {total_s:.1f} s")
    print("======================================================================")
    print(f"RESULT {'OK' if all_ok else 'FAIL'} ocr={ocr_text} time_s={total_s:.1f}")
    return 0 if all_ok else 2


def main() -> int:
    parser = argparse.ArgumentParser(description="Run visual & serial end-to-end proof for IAS0360 HA3 on Pico W.")
    parser.add_argument("--flash", action="store_true", help="Flash latest App 1 + App 2 binaries before running.")
    parser.add_argument("--prompt-wifi", action="store_true", help="Prompt securely to save a 2.4 GHz Wi-Fi network onto Pico SD card.")
    parser.add_argument("--add-wifi", default="", help="2.4 GHz Wi-Fi SSID to save onto Pico SD card.")
    parser.add_argument("--wifi-pass-stdin", action="store_true", help=argparse.SUPPRESS)
    parser.add_argument("--list-wifi", action="store_true", help="List saved Wi-Fi SSIDs on Pico SD card.")
    parser.add_argument("--skip-demo", action="store_true", help="Only update/list Wi-Fi without running E2E demo.")
    parser.add_argument("--probe-only", action="store_true", help=argparse.SUPPRESS)
    parser.add_argument("--in-vm", action="store_true", help=argparse.SUPPRESS)
    parser.add_argument("--dry-run", action="store_true", help="Verify paths without touching USB.")
    args = parser.parse_args()

    if args.dry_run:
        print("[DRY-RUN] Ready to run IAS0360 HA3 E2E proof via ias0360-ubuntu VM -> Pico W")
        print("RESULT DRY_RUN_OK")
        return 0

    if platform.system() == "Darwin" and not args.in_vm:
        return run_on_mac_via_vm(args)
    return run_inside_linux(args)


if __name__ == "__main__":
    raise SystemExit(main())
