"""
Runs the self test on the PC: the same suites as Device > Self test, compiled from the same sources with a native
compiler, against a copy of the card. For checking a change to the calculations in seconds, without flashing.

    python tools/pc_selftest.py [suite ...] [--card FOLDER] [--compiler G++]

Suites are Maths, Files, Almanac, Horizon and Fixes; none given runs all. The log is the device's, on standard output
and in .pio/pc_selftest/selftest.log. The exit code is 1 if a check failed, 2 if the build failed.

The card is a folder holding the files of /sd/navi, by default info/navi: one copy of the data files, and the
device's own files. It is copied afresh into .pio/pc_selftest/card for every run, so the run never changes it: the
data files into every copy the device reads (sd/navi/1 ... and flash/navi/1 ..., as many as NaviFication decides),
their headers alone into every header copy (flash/navi/headers/1 ...), the device's files into sd/navi. The fix tests
write in the copy's sd/navi/test.

The compiler is g++ of MinGW-w64: --compiler, else NAVIPUTER_GPP, else the one that comes with CLion, else g++ on the
PATH. gcc is taken from the same folder, for the vendored C libraries. Only the Python standard library is used.

What differs from the device: tools/pc_selftest/Arduino.h stands in for Serial, millis and micros, and sends the
/sd/ paths to the copy; doubles are the PC's in hardware, the device's in software, both IEEE 754, so results agree
to the last bits or close to it. The screens, the keyboard and the card's driver are not compiled.
"""

import argparse
import glob
import os
import re
import shutil
import subprocess
import sys

PROJECT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
STUB = os.path.join(PROJECT, "tools", "pc_selftest")
BUILD = os.path.join(PROJECT, ".pio", "pc_selftest")

# The libraries the self test reaches, the screens left out
LIBRARIES = ["0_foundation", "0_geodesy", "0_records", "1_data_files", "1_file_formats", "2_index", "2_persistence",
             "2_astronomy", "2_astro_logging", "3_body_index", "3_file_check", "2_system", "2_waypoints", "3_waypoint_index",
             "2_navigation", "2_routes", "3_routes", "3_collections", "2_magnetic"]
# The vendored libraries in C, compiled as C
C_LIBRARIES = ["0_erfa", "0_geodesic"]

SUITES = ["Maths", "Files", "Almanac", "Horizon", "Fixes"]


def find_compiler(given):
    candidates = [given, os.environ.get("NAVIPUTER_GPP"),
                  os.path.join(os.environ.get("LOCALAPPDATA", ""), "Programs", "CLion", "bin", "mingw", "bin",
                               "g++.exe"),
                  shutil.which("g++")]
    for candidate in candidates:
        if candidate and os.path.exists(candidate):
            return candidate
    sys.exit("No g++ found: give one with --compiler, or set NAVIPUTER_GPP")


def compiler_environment(compiler):
    """The compiler's folder first on the PATH: its tools find each other, and the program finds its runtime DLLs."""
    environment = dict(os.environ)
    environment["PATH"] = os.path.dirname(os.path.abspath(compiler)) + os.pathsep + environment.get("PATH", "")
    return environment


def generated_types():
    """
    From the generated types header: the data files' names, the number of copies and of header copies on each medium,
    and each data file's header size.
    """
    with open(os.path.join(PROJECT, "lib", "0_records", "src", "file_formats_types.h"), encoding="utf-8") as f:
        text = f.read()

    # Each data file by its name, of DATA_FILES: its type; background information, on the card's copies alone, is a
    # collection's, with a label
    entries = re.findall(r'\{ FILE_TYPE_(\w+), \d+, "([\w.-]+)", "(\w*)" \},', text)
    types = {name: file_type for file_type, name, label in entries}
    data_files = set(types)
    background = {name for file_type, name, label in entries if label}
    copies = {medium.lower(): int(count) for medium, count in re.findall(r"DATA_SET_([A-Z]+)_COPIES = (\d+);", text)}
    header_copies = {medium.lower(): int(count)
                     for medium, count in re.findall(r"DATA_SET_([A-Z]+)_HEADER_COPIES = (\d+);", text)}
    type_sizes = dict(re.findall(r"\(FILE_TYPE_(\w+)\): header and record.*\nconstexpr size_t \w+_HEADER_SIZE = (\d+);",
                                 text))
    header_sizes = {name: int(type_sizes[file_type]) for name, file_type in types.items()}
    return data_files, background, copies, header_copies, header_sizes


def copy_card(card):
    copy = os.path.join(BUILD, "card")
    navi = os.path.join(copy, "sd", "navi")
    shutil.rmtree(copy, ignore_errors=True)
    os.makedirs(navi)

    files = [f for f in glob.glob(os.path.join(card, "*")) if os.path.isfile(f) and f.endswith((".bin", ".idx"))]
    if not files:
        sys.exit(f"No card files (*.bin, *.idx) in {card}")

    data_files, background, copies, header_copies, header_sizes = generated_types()
    folders = [os.path.join(copy, medium, "navi", str(n)) for medium in ("sd", "flash")
               for n in range(1, copies[medium] + 1)]
    header_folders = [os.path.join(copy, medium, "navi", "headers", str(n)) for medium in ("sd", "flash")
                      for n in range(1, header_copies[medium] + 1)]

    for folder in folders + header_folders:
        os.makedirs(folder)

    card_folders = [f for f in folders if os.sep + os.path.join("sd", "navi") + os.sep in f]
    card_header_folders = [f for f in header_folders if os.sep + os.path.join("sd", "navi") + os.sep in f]

    for f in files:
        name = os.path.basename(f)
        targets = card_folders if name in background else folders if name in data_files else [navi]

        for folder in targets:
            shutil.copy2(f, folder)

    # The header copies: each data file's header alone, as NaviMeris writes them
    for f in (f for f in files if os.path.basename(f) in data_files):
        with open(f, "rb") as source:
            header = source.read(header_sizes[os.path.basename(f)])

        for folder in card_header_folders if os.path.basename(f) in background else header_folders:
            with open(os.path.join(folder, os.path.basename(f)), "wb") as out:
                out.write(header)

    return copy


def compile_c(gcc, library):
    """A vendored C library as objects, each rebuilt only when its source is newer: it does not change."""
    objects = []
    folder = os.path.join(BUILD, library)
    os.makedirs(folder, exist_ok=True)
    source_folder = os.path.join(PROJECT, "lib", library, "src")

    for source in sorted(glob.glob(os.path.join(source_folder, "*.c"))):
        target = os.path.join(folder, os.path.basename(source) + ".o")
        if not os.path.exists(target) or os.path.getmtime(target) < os.path.getmtime(source):
            subprocess.run([gcc, "-O2", "-I", source_folder, "-c", source, "-o", target], check=True,
                           env=compiler_environment(gcc))
        objects.append(target)

    return objects


def generate_file_formats():
    """The headers generated from the NaviFication definitions, as the PlatformIO build makes them first."""
    generated = subprocess.run([sys.executable, os.path.join(PROJECT, "tools", "generate_file_formats.py")])
    if generated.returncode != 0:
        sys.exit(2)


def build(compiler, card_copy):
    gcc = os.path.join(os.path.dirname(compiler), "gcc.exe" if compiler.endswith(".exe") else "gcc")
    gcc = gcc if os.path.exists(gcc) else shutil.which("gcc")
    c_objects = [o for library in C_LIBRARIES for o in compile_c(gcc, library)]

    includes = ["-I", STUB] + [i for library in C_LIBRARIES for i in ["-I", os.path.join(PROJECT, "lib", library, "src")]]
    sources = [os.path.join(STUB, "main.cpp")]
    for library in LIBRARIES:
        folder = os.path.join(PROJECT, "lib", library, "src")
        includes += ["-I", folder]
        sources += sorted(glob.glob(os.path.join(folder, "*.cpp")))

    program = os.path.join(BUILD, "selftest.exe")
    card_define = "-DPC_CARD=\"" + card_copy.replace("\\", "/") + "\""
    command = [compiler, "-std=gnu++17", "-O2", "-w", card_define] + includes + sources + c_objects + \
              ["-o", program]

    compiled = subprocess.run(command, env=compiler_environment(compiler))
    if compiled.returncode != 0:
        sys.exit(2)

    return program


def main():
    parser = argparse.ArgumentParser(description="Runs the self test on the PC")
    parser.add_argument("suites", nargs="*", help="the suites to run, of " + ", ".join(SUITES) + "; all if none")
    parser.add_argument("--card", default=os.path.join(PROJECT, "info", "navi"), help="folder with the card's files")
    parser.add_argument("--compiler", help="g++ of MinGW-w64")
    arguments = parser.parse_args()

    unknown = [s for s in arguments.suites if s not in SUITES]
    if unknown:
        parser.error("no suite " + ", ".join(unknown) + "; the suites are " + ", ".join(SUITES))

    os.makedirs(BUILD, exist_ok=True)
    compiler = find_compiler(arguments.compiler)
    generate_file_formats()
    card_copy = copy_card(arguments.card)
    program = build(compiler, card_copy)

    run = subprocess.run([program] + arguments.suites, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                         env=compiler_environment(compiler))
    log = run.stdout.decode("utf-8", errors="replace")

    with open(os.path.join(BUILD, "selftest.log"), "w", encoding="utf-8", newline="\n") as f:
        f.write(log)

    sys.stdout.buffer.write(run.stdout)
    sys.exit(run.returncode)


if __name__ == "__main__":
    main()
