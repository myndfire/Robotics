#!/usr/bin/env python3
"""Open the ApiHTTP serial log, resetting the board first.

ApiHTTP only prints during setup(): once it says "ApiHTTP ready" the log stays
silent until Wi-Fi reconnects. The ESP32-S3's USB serial unit does not reset the
chip when a monitor opens it, so `pio device monitor` on an already-running
board shows nothing at all. This script pulls the EN line through RTS, lets the
app boot again, and prints what it says.

No third-party packages: it uses termios directly, which is why it is POSIX
only (macOS and Linux). On Windows, run `pio run -t upload -t monitor` instead
and press the board's RST button if the log is blank.

Usage, from firmware/apps/ApiHTTP:

    ./tools/monitor.py                # reset, then print the boot log
    ./tools/monitor.py --no-reset     # attach without resetting
    ./tools/monitor.py -s 30          # keep listening for 30 s
    ./tools/monitor.py -p /dev/cu.usbmodem101

The script exits once the log has been quiet for --idle seconds, so a normal
boot returns after a few seconds. Ctrl+C also works.
"""

import argparse
import errno
import os
import select
import struct
import sys
import time

# Match monitor_speed in platformio.ini.
DEFAULT_BAUD = 921600

# How long EN is held low. Long enough for the chip to notice, short enough to
# stay invisible to a person watching the board.
RESET_HOLD_S = 0.3


def port_candidates():
    """Serial devices this platform usually gives an ESP32 board."""
    patterns = (
        ("/dev/cu.usbmodem", "/dev/cu.usbserial"),
        ("/dev/ttyACM", "/dev/ttyUSB"),
    )[0 if sys.platform == "darwin" else 1]
    found = []
    for prefix in patterns:
        directory, stem = os.path.split(prefix)
        try:
            found.extend(
                os.path.join(directory, name)
                for name in sorted(os.listdir(directory))
                if name.startswith(stem)
            )
        except FileNotFoundError:
            continue
    return found


def find_port():
    """Return the only candidate, or explain why there is no safe guess."""
    candidates = port_candidates()
    if len(candidates) == 1:
        return candidates[0]
    if not candidates:
        print("ERROR: no serial port found. Is the board plugged in with a data cable?", file=sys.stderr)
        return None
    print("ERROR: more than one serial port; choose one with --port:", file=sys.stderr)
    for device in candidates:
        print(f"  {device}", file=sys.stderr)
    return None


def _set_modem_line(fd, flag, on):
    """Assert or drop one modem-control line (DTR or RTS)."""
    import fcntl
    import termios

    request = termios.TIOCMBIS if on else termios.TIOCMBIC
    fcntl.ioctl(fd, request, struct.pack("i", flag))


def reset(fd):
    """Hard-reset the chip over USB-JTAG-Serial.

    RTS is wired to EN and DTR to IO0. IO0 stays high so the chip boots the
    application rather than the download stub; this is the first half of the
    reset esptool performs.
    """
    import termios

    _set_modem_line(fd, termios.TIOCM_DTR, False)  # IO0 high: normal boot
    _set_modem_line(fd, termios.TIOCM_RTS, True)   # EN low: chip held in reset
    time.sleep(RESET_HOLD_S)
    _set_modem_line(fd, termios.TIOCM_RTS, False)  # EN high: the app starts here


# Darwin reaches rates above 230400 through this ioctl rather than a termios
# constant; the number is IOSSIOSPEED in <IOKit/serial/ioss.h> and is what
# pyserial uses on macOS too.
DARWIN_IOSSIOSPEED = 0x80045402


def open_port(device, baud):
    """Open, configure and return a raw file descriptor for the device."""
    import termios
    import tty

    fd = os.open(device, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    # Raw 8-N-1, no echo, no translation: the firmware sends plain text.
    tty.setraw(fd)

    attrs = termios.tcgetattr(fd)
    native = getattr(termios, f"B{baud}", None)
    exotic = native is None and sys.platform == "darwin"
    if native is None and not exotic:
        raise SystemExit(f"ERROR: {baud} is not a baud rate this platform knows")

    # On Darwin the array carries a placeholder rate that IOSSIOSPEED then
    # overrides; on Linux the constant is the real rate.
    apply_speed = native or termios.B230400
    attrs[4] = apply_speed  # input speed
    attrs[5] = apply_speed  # output speed
    termios.tcsetattr(fd, termios.TCSANOW, attrs)

    if exotic:
        import fcntl

        fcntl.ioctl(fd, DARWIN_IOSSIOSPEED, struct.pack("i", baud))
    return fd


def monitor(device, baud, seconds, idle, do_reset):
    if os.name != "posix":
        print("ERROR: this script needs macOS or Linux for the reset lines.", file=sys.stderr)
        print("On Windows run `pio run -t upload -t monitor` and press RST.", file=sys.stderr)
        return 1

    try:
        fd = open_port(device, baud)
    except OSError as exc:
        print(f"ERROR: cannot open {device}: {exc.strerror or exc}", file=sys.stderr)
        if exc.errno == errno.EBUSY:
            print("Another monitor owns the port; close it and try again.", file=sys.stderr)
        return 1

    try:
        if do_reset:
            reset(fd)
            print(f"--- reset issued on {device} at {time.strftime('%H:%M:%S')} ---", flush=True)
        else:
            print(f"--- attached to {device}, no reset ---", flush=True)

        start = time.time()
        last_output = None
        pending = b""
        while time.time() - start < seconds:
            ready, _, _ = select.select([fd], [], [], 0.2)
            if not ready:
                # Stop once the board has gone quiet: the boot log is over.
                if last_output is not None and time.time() - last_output >= idle:
                    break
                continue

            try:
                data = os.read(fd, 4096)
            except BlockingIOError:
                continue
            if not data:
                continue

            last_output = time.time()
            pending += data
            while b"\n" in pending:
                line, pending = pending.split(b"\n", 1)
                text = line.decode("utf-8", "replace").rstrip("\r")
                print(f"[{time.time() - start:6.2f}] {text}", flush=True)

        if pending:
            print(f"[ tail ] {pending.decode('utf-8', 'replace')}", flush=True)
        return 0
    except KeyboardInterrupt:
        print("\n--- stopped ---", flush=True)
        return 0
    finally:
        os.close(fd)


def main():
    parser = argparse.ArgumentParser(description="Show the ApiHTTP serial log, resetting the board first.")
    parser.add_argument("-p", "--port", help="serial device (default: the only one present)")
    parser.add_argument("-b", "--baud", type=int, default=DEFAULT_BAUD, help=f"baud rate (default: {DEFAULT_BAUD})")
    parser.add_argument("-s", "--seconds", type=float, default=20.0, help="give up after this long (default: 20)")
    parser.add_argument("--idle", type=float, default=3.0, help="stop after this many quiet seconds (default: 3)")
    parser.add_argument("--no-reset", action="store_true", help="attach without resetting the board")
    args = parser.parse_args()

    device = args.port or find_port()
    if not device:
        return 1
    return monitor(device, args.baud, args.seconds, args.idle, not args.no_reset)


if __name__ == "__main__":
    sys.exit(main())
