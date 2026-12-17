"""
Files to and from the device over Serial, for development only: the PC's side of lib/1_serial_files. Needs a debug
build (NAVIPUTER_SERIAL_KEYS, info/release-checklist.md) and the port free: close the serial monitor first.

    python tools/serial_files.py put LOCAL REMOTE [--port COM5]
    python tools/serial_files.py get REMOTE LOCAL [--port COM5]
    python tools/serial_files.py ls REMOTE [--port COM5]
    python tools/serial_files.py rm REMOTE [--port COM5]

REMOTE is the device's path: /sd/navi/... on the card, /flash/... in the flash (in Git Bash, set MSYS_NO_PATHCONV=1,
or it makes them Windows paths). A put goes in lines of base64, each
acknowledged, and the device checks the size and the CRC-32 before it renames the file into place; a get is checked by
its CRC-32 here. The device's log lines in between are printed and otherwise ignored. Uses pyserial, which
PlatformIO's Python has.
"""

import argparse
import base64
import re
import sys
import time
import zlib

import serial

COMMAND = b"\x10"
CHUNK = 128             # bytes in a line of base64, as the device takes them: a line fits its 256-byte buffers
TIMEOUT = 15            # seconds for an answer
LINE_WAIT = 2           # seconds for a line of a file being got, before asking for it again
RESENDS = 5

asked_again = 0         # lines of a get asked for again, or of a put sent again


def whole_line(port, deadline=TIMEOUT):
    """
    The next whole line, its ending taken off. A readline that times out gives part of a line, as when the device is
    slow to read the card: the parts are joined. None if no line ended in time.
    """
    end = time.monotonic() + deadline
    line = b""

    while not line.endswith(b"\n"):
        if time.monotonic() > end:
            return None

        line += port.readline()

    return line.decode("ascii", "replace").rstrip("\r\n")


def answer(port, prefixes, deadline=TIMEOUT):
    """The next line starting with one of prefixes; the device's other lines printed. None after the deadline."""
    end = time.monotonic() + deadline

    while time.monotonic() < end:
        line = whole_line(port, end - time.monotonic())

        if not line:
            continue

        if line.startswith(prefixes):
            return line

        print(f"  device: {line}")

    return None


def command(port, text):
    port.write(COMMAND + text.encode("ascii") + b"\n")
    port.flush()


def send_line(port, number, chunk, wanted):
    """
    Line number of a file being put, "<n> <base64>", sent until the device has it: its answer FILE ACK with the bytes
    it then holds, wanted. FILE AGAIN, or no answer in LINE_WAIT, sends it again, as often as RESENDS; an ACK of fewer
    bytes answers a line sent twice, and is passed over.
    """
    global asked_again
    text = f"{number} ".encode("ascii") + base64.b64encode(chunk) + b"\n"

    for attempt in range(RESENDS * 4):
        if attempt:
            asked_again += 1

        port.write(text)
        end = time.monotonic() + LINE_WAIT

        while time.monotonic() < end:
            line = whole_line(port, end - time.monotonic())

            if not line or not line.startswith("FILE "):
                continue

            if line.startswith("FILE ERROR"):
                sys.exit(f"Stopped at line {number}: {line}")

            if line.startswith("FILE ACK") and int(line.split()[2]) >= wanted:
                return

            if line.startswith("FILE AGAIN"):
                break

    sys.exit(f"Stopped at line {number}: sent {RESENDS * 4} times")


def put(port, local, remote):
    data = open(local, "rb").read()
    command(port, f"PUT {remote} {len(data)} {zlib.crc32(data):08x}")

    if answer(port, ("FILE READY", "FILE ERROR")) != "FILE READY":
        sys.exit("The device did not take the file")

    for number, start in enumerate(range(0, len(data), CHUNK)):
        send_line(port, number, data[start:start + CHUNK], min(start + CHUNK, len(data)))

    again = f", {asked_again} lines sent again" if asked_again else ""
    print(f"{len(data)} bytes sent{again}")
    line = answer(port, ("FILE OK", "FILE ERROR"))
    print(line or "No answer at the end")
    return line is not None and line.startswith("FILE OK")


def next_line(port, number, received, size):
    """
    The base64 of line number of a file being got. The USB serial loses a whole line now and then: one late, or not a
    numbered line of base64, is asked for again (R), as often as RESENDS; a line already had, come late after all, is
    passed over.
    """
    for _ in range(RESENDS):
        line = whole_line(port, LINE_WAIT) or ""
        match = re.fullmatch(r"(\d+) ([A-Za-z0-9+/]+={0,2})", line)

        if line.startswith("FILE ERROR"):
            sys.exit(line)

        if match and int(match.group(1)) < number:
            continue

        if match and int(match.group(1)) == number and len(match.group(2)) % 4 == 0:
            return match.group(2)

        # A fragment of base64 is a line whose start was lost: counted, not shown
        if line and not re.fullmatch(r"[A-Za-z0-9+/= ]+", line):
            print(f"  device: {line}")

        global asked_again
        asked_again += 1
        port.write(b"R")

    sys.exit(f"No line after {received} of {size} bytes, asked {RESENDS} times")


def get(port, remote, local):
    command(port, f"GET {remote}")
    line = answer(port, ("FILE BEGIN", "FILE ERROR"))

    if line is None or line.startswith("FILE ERROR"):
        sys.exit(line or "No answer")

    size = int(line.split()[2])
    data = bytearray()

    while len(data) < size:
        line = next_line(port, len(data) // CHUNK, len(data), size)
        data += base64.b64decode(line)
        port.write(b"A")

    end = answer(port, ("FILE END", "FILE ERROR"))

    if end is None or not end.startswith("FILE END") or int(end.split()[2], 16) != zlib.crc32(data):
        sys.exit(f"The file did not check: {end}")

    open(local, "wb").write(data)
    again = f", {asked_again} lines asked for again" if asked_again else ""
    print(f"{remote}: {size} bytes into {local}, CRC-32 checked{again}")
    return True


def ls(port, remote):
    command(port, f"LS {remote}")

    while True:
        line = answer(port, ("FILE ENTRY", "FILE END", "FILE ERROR"))

        if line is None or not line.startswith("FILE ENTRY"):
            print(line or "No answer")
            return line == "FILE END"

        _, _, name, size = line.split(" ", 3)
        print(f"{name:32} {'folder' if size == '-1' else size}")


def rm(port, remote):
    command(port, f"RM {remote}")
    line = answer(port, ("FILE OK", "FILE ERROR"))
    print(line or "No answer")
    return line is not None and line.startswith("FILE OK")


def main():
    parser = argparse.ArgumentParser(description="Files to and from the device over Serial")
    parser.add_argument("verb", choices=("put", "get", "ls", "rm"))
    parser.add_argument("paths", nargs="+")
    parser.add_argument("--port", default="COM5")
    arguments = parser.parse_args()
    wanted = 1 if arguments.verb in ("ls", "rm") else 2

    if len(arguments.paths) != wanted:
        parser.error(f"{arguments.verb} takes {wanted} path{'s' if wanted > 1 else ''}")

    # Opened with DTR and RTS low, so that opening the port does not reset the device
    port = serial.Serial()
    port.port, port.baudrate, port.timeout = arguments.port, 115200, 1
    port.dtr = False
    port.rts = False

    with port:
        time.sleep(0.5)
        port.reset_input_buffer()

        if arguments.verb == "put":
            done = put(port, *arguments.paths)
        elif arguments.verb == "get":
            done = get(port, *arguments.paths)
        elif arguments.verb == "rm":
            done = rm(port, arguments.paths[0])
        else:
            done = ls(port, arguments.paths[0])

    return 0 if done else 1


if __name__ == "__main__":
    sys.exit(main())
