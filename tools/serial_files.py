"""
Files to and from the device over Serial, for development only: the PC's side of lib/1_serial_files. Needs a debug
build (NAVIPUTER_SERIAL_KEYS, info/release-checklist.md) and the port free: close the serial monitor first.

    python tools/serial_files.py put LOCAL REMOTE [--port COM5]
    python tools/serial_files.py get REMOTE LOCAL [--port COM5]
    python tools/serial_files.py ls REMOTE [--port COM5]
    python tools/serial_files.py rm REMOTE [--port COM5]
    python tools/serial_files.py say [TEXT] [--port COM5]

say calls the user to the device: TEXT in large letters, flashing, until a key is pressed; ATTENTION without one,
such as "LOAD SD" when a card must go to the reader, | starting a new line. It beeps with each flash from 09:00 to 21:00 by
the PC's clock, never outside those hours; --quiet keeps it silent.

REMOTE is the device's path: /sd/navi/... on the card, /flash/... in the flash (in Git Bash, set MSYS_NO_PATHCONV=1,
or it makes them Windows paths). A put goes in lines of base64, a window of them ahead of the acknowledgements, and
the device checks the size and the CRC-32 before it renames the file into place; a get is checked by its CRC-32 here. The device's log lines in between are printed and
otherwise ignored. Uses pyserial, which PlatformIO's Python has.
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
AGAIN_PAUSE = 0.5      # seconds: a FILE AGAIN for the line just gone back to, sooner, is passed over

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


class Answers:
    """
    The device's lines while a put runs: what has come is split into lines, a part kept until its line ends. With
    wait, and nothing come, the first byte is waited for, as long as the port's timeout: a read returns as it comes,
    where a sleep on Windows lasts as long as the system's timer tick, many times the device's answer
    """

    def __init__(self, port):
        self.port = port
        self.part = b""

    def lines(self, wait):
        if wait and not self.port.in_waiting:
            self.part += self.port.read(1)

        waiting = self.port.in_waiting
        self.part += self.port.read(waiting) if waiting else b""
        *whole, self.part = self.part.split(b"\n")
        return [line.decode("ascii", "replace").rstrip("\r") for line in whole]


def put(port, local, remote, drop=0):
    """
    The file in numbered lines of base64, "<n> <base64>", as many ahead of the device's FILE ACKs as the window it
    gives in FILE READY. FILE AGAIN n, or no ACK for LINE_WAIT, sends again from n, or from the first line not yet
    acknowledged; a FILE AGAIN for the line just gone back to, within AGAIN_PAUSE, comes from the lines of the window
    sent before it, and is passed over
    """
    global asked_again
    data = open(local, "rb").read()
    command(port, f"PUT {remote} {len(data)} {zlib.crc32(data):08x}")
    ready = answer(port, ("FILE READY", "FILE ERROR"))

    if ready is None or not ready.startswith("FILE READY"):
        sys.exit(f"The device did not take the file: {ready}")

    fields = ready.split()
    window = int(fields[2]) if len(fields) > 2 else 1
    count = (len(data) + CHUNK - 1) // CHUNK
    dropped = set()         # lines left out once, with drop
    acknowledged = 0        # lines the device has
    following = 0           # the next line to send
    stalls = 0
    progress = time.monotonic()
    rewound_to, rewound_at = -1, 0.0
    answers = Answers(port)
    started = time.monotonic()
    port.timeout = 0.1

    while acknowledged < count:
        # The lines the window has room for in one write, once half of it is free: each write costs the USB serial's
        # driver a millisecond or so on Windows, however short, and the ACKs free a line at a time
        batch = []
        room = acknowledged + window - following
        refill = room >= (window + 1) // 2 or following + room >= count

        while refill and following < count and following < acknowledged + window:
            chunk = data[following * CHUNK:(following + 1) * CHUNK]

            if drop and following % drop == drop - 1 and following not in dropped:
                dropped.add(following)
                following += 1
                continue

            batch.append(f"{following} ".encode("ascii") + base64.b64encode(chunk) + b"\n")
            following += 1

        if batch:
            port.write(b"".join(batch))

        for line in answers.lines(following >= min(count, acknowledged + window)):
            if line.startswith("FILE ERROR"):
                sys.exit(f"Stopped at line {acknowledged}: {line}")

            if line.startswith("FILE ACK"):
                had = int(line.split()[2])
                lines = count if had >= len(data) else had // CHUNK

                if lines > acknowledged:
                    acknowledged, progress, stalls = lines, time.monotonic(), 0

            elif line.startswith("FILE AGAIN"):
                wanted = int(line.split()[2])
                recent = wanted == rewound_to and time.monotonic() - rewound_at < AGAIN_PAUSE

                if wanted >= acknowledged and not recent:
                    following, rewound_to, rewound_at = wanted, wanted, time.monotonic()
                    asked_again += 1

            elif line:
                print(f"  device: {line}")

        if time.monotonic() - progress > LINE_WAIT:
            stalls += 1

            if stalls > RESENDS * 4:
                sys.exit(f"Stopped at line {acknowledged}: no acknowledgement, {stalls} times")

            following, progress = acknowledged, time.monotonic()
            asked_again += 1

    port.timeout = 1
    seconds = time.monotonic() - started
    again = f", {asked_again} times sent again" if asked_again else ""
    print(f"{len(data)} bytes sent in {seconds:.1f} s, {len(data) / 1024 / max(seconds, 0.001):.0f} KB/s, "
          f"window {window}{again}")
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


# The hours of the PC's clock when the device may beep: never in the dark hours, as others sleep (the user, 2026-12-19)
SOUND_FROM, SOUND_UNTIL = 9, 21


def sound_allowed():
    return SOUND_FROM <= time.localtime().tm_hour < SOUND_UNTIL


def say(port, text, quiet=False):
    sound = not quiet and sound_allowed()
    command(port, f"{'CALL' if sound else 'SAY'} {text}")
    line = answer(port, ("FILE OK", "FILE ERROR"))
    print(line or "No answer")
    return line is not None and line.startswith("FILE OK")


def main():
    parser = argparse.ArgumentParser(description="Files to and from the device over Serial")
    parser.add_argument("verb", choices=("put", "get", "ls", "rm", "say"))
    parser.add_argument("paths", nargs="*")
    parser.add_argument("--port", default="COM5")
    parser.add_argument("--drop", type=int, default=0,
                        help="put: leave out every DROPth line the first time it is sent, to test sending again")
    parser.add_argument("--quiet", action="store_true", help="say: no beep, even in the hours it may")
    arguments = parser.parse_args()

    if arguments.verb == "say" and len(arguments.paths) > 1:
        parser.error("say takes one text: quote it")

    wanted = 1 if arguments.verb in ("ls", "rm") else 2

    if arguments.verb != "say" and len(arguments.paths) != wanted:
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
            done = put(port, *arguments.paths, drop=arguments.drop)
        elif arguments.verb == "get":
            done = get(port, *arguments.paths)
        elif arguments.verb == "say":
            done = say(port, arguments.paths[0] if arguments.paths else "", arguments.quiet)
        elif arguments.verb == "rm":
            done = rm(port, arguments.paths[0])
        else:
            done = ls(port, arguments.paths[0])

    return 0 if done else 1


if __name__ == "__main__":
    sys.exit(main())
