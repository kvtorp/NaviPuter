"""
Drives the device over serial, as the navigator would with its keyboard: types keys, and captures the log until a
line is seen. Needs a debug build, where characters from Serial are pressed as keys (NAVIPUTER_SERIAL_KEYS,
info/release-checklist.md), and the port free: close the serial monitor first.

    python tools/serial_keys.py OUT KEYS STOP [--ready LINE] [--timeout S] [--gap S] [--port COM5]

KEYS is typed one key at a time, --gap seconds apart: characters as they are, and {O} Opt, {E} Enter, {X} Esc, {T}
Tab, {D} Del, {W} a second's wait. Opt shows a page's help where it has some, and goes to the splash from the help or
from a page without, so {O}{W}{O}{W} reaches the splash from anywhere, and {E} then opens the start page. STOP is a
line of the log to stop at, such as "SELFTEST DONE"; --ready waits for a line before typing, such as "Init done"
after a reset. The log is written to OUT as it comes. Prints STOP SEEN or TIMEOUT. USB serial sends the last bytes
only when more follow, so a STOP on the last line of a quiet screen may never be seen: stop on a later line.

Menus take the block of keys, 1 2 3 / Q W E / A S D (info/menus.md). With START = {O}{W}{O}{W}{E}{W}, Device >
Health: the health screen, START s{W}1{W}1, its pages turned with . and ;; the self test, START s{W}1{W}2 and
SELFTEST DONE; the file check, START s{W}1{W}3 and "File check done". Device > Settings: the logging destination,
START s{W}2{W}e then 1, 2 or 3. Device > Maintenance: the vitals, START s{W}3{W}1 and "Vitals:"; the flash span,
START s{W}3{W}2{W}2026{E}{W}2027{E}{W}{E} and "Flash span: built". Places: Charted, START e{W}q; Light seen,
START e{W}w. Sky > Two-sight fix, START q{W}q. Every screen shown is in the log as well, a line "SCREEN | ..." for each
of its lines. The log goes where Logging says: on SD, Serial is silent after
"Persistence setup", and keys still work. Uses pyserial, which PlatformIO's Python has.
"""

import argparse, sys, time
import serial

TOKENS = {"{O}": b"\x0f", "{E}": b"\r", "{X}": b"\x1b", "{T}": b"\t", "{D}": b"\x08"}

def parse(keys):
    out, i = [], 0
    while i < len(keys):
        if keys.startswith("{W}", i):
            out.append(None); i += 3; continue
        token = next((t for t in TOKENS if keys.startswith(t, i)), None)
        if token:
            out.append(TOKENS[token]); i += len(token); continue
        out.append(keys[i].encode()); i += 1
    return out

p = argparse.ArgumentParser()
p.add_argument("out"); p.add_argument("keys"); p.add_argument("stop")
p.add_argument("--ready"); p.add_argument("--timeout", type=float, default=600); p.add_argument("--gap", type=float, default=0.4)
p.add_argument("--port", default="COM5")
a = p.parse_args()

log = open(a.out, "wb")
data = b""
end = time.time() + a.timeout
s = None
# Opened with DTR and RTS low, as serial_files.py does: pyserial's default raises both, and the ESP32-S3's USB serial
# resets the chip when RTS is high while DTR is low, as it passes when the port closes. A reset not by software
# drops the web view's boot mark: the device then starts at the splash (the user, 2026-12-27)
while s is None and time.time() < end:
    try:
        s = serial.Serial()
        s.port, s.baudrate, s.timeout = a.port, 115200, 0.2
        s.dtr = False
        s.rts = False
        s.open()
    except Exception:
        s = None
        time.sleep(0.2)

def pump(seconds):
    global data
    until = time.time() + seconds
    while time.time() < until:
        chunk = s.read(4096)
        if chunk:
            log.write(chunk); log.flush(); data += chunk

if a.ready:
    while a.ready.encode() not in data and time.time() < end:
        pump(0.2)
pump(1.0)
for k in parse(a.keys):
    if k is None:
        pump(1.0); continue
    s.write(k); s.flush(); pump(a.gap)
start = len(data)
while a.stop.encode() not in data[start - 200 if start > 200 else 0:] and time.time() < end:
    pump(0.2)
pump(1.0)
print("STOP SEEN" if a.stop.encode() in data else "TIMEOUT")
