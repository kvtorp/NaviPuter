"""
Puts the licences of everything in the firmware, licenses/ (its README.md and every text), on a card, in
navi/licenses/firmware/, where the web view shows them (info/web-view.md). The firmware carries none of them (the user,
2026-12-27): they go with the installable binary in the release and with the source in this repository, and the card
has a copy to read. NaviFication's file_types.toml classes them as reading: text for people, on the card alone, never
checked, repaired or put in the flash.

    python tools/card_licences.py FOLDER             the card in a reader, FOLDER its root, as E:/
    python tools/card_licences.py --serial [--port COM5]   over Serial, to a debug build (serial_files.py)

A text already there and the same is left as it is; one that differs is written again. Texts that are no longer in
licenses/ are left on the card: a folder of licences that says too much does no harm.
"""

import argparse
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
LICENCES = os.path.join(os.path.dirname(HERE), "licenses")
CARD_FOLDER = "navi/licenses/firmware"


def texts():
    """README.md and every text of licenses/, in that order"""
    names = ["README.md"] + sorted(n for n in os.listdir(LICENCES) if n.endswith(".txt"))
    return [(name, os.path.join(LICENCES, name)) for name in names]


def to_folder(root):
    target = os.path.join(root, *CARD_FOLDER.split("/"))
    os.makedirs(target, exist_ok=True)
    written = 0

    for name, source in texts():
        data = open(source, "rb").read()
        path = os.path.join(target, name)

        if os.path.isfile(path) and open(path, "rb").read() == data:
            continue

        with open(path, "wb") as f:
            f.write(data)

        written += 1

    print(f"Licences: {len(texts())} in {target}, {written} written")
    return True


def to_serial(port_name):
    sys.path.insert(0, HERE)
    import serial
    import serial_files

    port = serial.Serial()
    port.port, port.baudrate, port.timeout = port_name, 115200, 1
    # Opened with DTR and RTS low, so that opening the port does not reset the device
    port.dtr = False
    port.rts = False
    sent = 0

    with port:
        time.sleep(0.5)
        port.reset_input_buffer()

        for name, source in texts():
            if not serial_files.put(port, source, "/sd/" + CARD_FOLDER + "/" + name):
                print(f"Licences: {name} could not be sent", file=sys.stderr)
                return False

            sent += 1

    print(f"Licences: {sent} sent to /sd/{CARD_FOLDER}")
    return True


def main():
    parser = argparse.ArgumentParser(description="The firmware's licences onto a card")
    parser.add_argument("folder", nargs="?", help="the card's root in a reader, as E:/")
    parser.add_argument("--serial", action="store_true", help="over Serial to a debug build instead")
    parser.add_argument("--port", default="COM5")
    arguments = parser.parse_args()

    if arguments.serial == bool(arguments.folder):
        parser.error("a card's folder, or --serial")

    done = to_serial(arguments.port) if arguments.serial else to_folder(arguments.folder)
    return 0 if done else 1


if __name__ == "__main__":
    sys.exit(main())
