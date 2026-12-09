"""
After every upload: the firmware's ELF kept in crash_elfs/, named by the first 16 hex digits of its SHA-256, the id
the device logs at startup and a core dump carries. A crash is decoded against exactly the build that made it, which a
rebuild cannot give back, as each build stamps its own time:

    python -m esp_coredump --chip esp32s3 info_corefile --core core.bin --core-format raw crash_elfs/<id>.elf

core.bin read from the coredump partition (partitions.csv), with PlatformIO's esptool:
    esptool.py --port COM5 read_flash 0x7F0000 0x10000 core.bin
"""

import hashlib
import os
import shutil

Import("env")  # noqa: F821, provided by PlatformIO


def keep_elf(source, target, env):
    elf = os.path.join(env.subst("$BUILD_DIR"), env.subst("${PROGNAME}.elf"))
    with open(elf, "rb") as f:
        digest = hashlib.sha256(f.read()).hexdigest()[:16]
    folder = os.path.join(env.subst("$PROJECT_DIR"), "crash_elfs")
    os.makedirs(folder, exist_ok=True)
    kept = os.path.join(folder, digest + ".elf")
    shutil.copyfile(elf, kept)
    print("ELF kept for crash decoding: crash_elfs/%s.elf" % digest)


env.AddPostAction("upload", keep_elf)  # noqa: F821
