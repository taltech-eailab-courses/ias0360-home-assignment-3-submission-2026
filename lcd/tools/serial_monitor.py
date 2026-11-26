#!/usr/bin/env python3
"""Display Pico USB serial output on macOS."""

import fcntl
import os
import select
import sys
import termios
import tty


def main():
    port = sys.argv[1] if len(sys.argv) > 1 else "/dev/cu.usbmodem1301"
    try:
        fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    except OSError as error:
        print(f"Cannot open {port}: {error}", file=sys.stderr)
        return 1

    try:
        tty.setraw(fd)
        if hasattr(termios, "TIOCSDTR"):
            fcntl.ioctl(fd, termios.TIOCSDTR)
        print(f"Connected to {port}. Press Ctrl+C to exit.", flush=True)
        while True:
            ready, _, _ = select.select([fd], [], [], 1)
            if ready:
                data = os.read(fd, 4096)
                if not data:
                    print("\nPico disconnected.", file=sys.stderr)
                    return 1
                sys.stdout.buffer.write(data)
                sys.stdout.buffer.flush()
    except KeyboardInterrupt:
        print("\nSerial monitor closed.")
    except OSError as error:
        print(f"\nSerial connection error: {error}", file=sys.stderr)
        return 1
    finally:
        os.close(fd)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
