"""
pio run -t flashdata: puts the flash data set made by NaviMeris into the flash of the device.

The five card files of NaviMeris's flash set (output/flash/1 in the NaviMeris project, its first copy) are copied into
data/navi/1/, and their headers alone (output/flash/headers/1, its first header copy) into data/navi/headers/1/, then
uploaded as the flash data partition: on the device they are the flash copy, /flash/navi/1/<file>, numbered as the
copies on the card are, and its header copy, /flash/navi/headers/1/<file> (data_copy_path and data_header_copy_path in
lib/0_records/src/records.h).

Run it on purpose, when a new data set is made; it is never part of an upload. The upload writes an image of the whole
partition, so it REPLACES EVERYTHING IN FLASH: anything the device has written there is gone. Once the device keeps
user data in flash (info/file-hardening.md), that matters.

Where NaviMeris is: custom_navimeris in platformio.ini, relative to this project.
"""

import os
import shutil

Import("env")  # noqa: F821, given by PlatformIO

DEFAULT_NAVIMERIS = "../../PycharmProjects/NaviMeris"
FLASH_SET = os.path.join("output", "flash", "1")
FLASH_HEADERS = os.path.join("output", "flash", "headers", "1")
CARD_FILES = ("solar-catalog.bin", "solar.bin", "stars-catalog.bin", "stars.bin", "eclipses.bin", "magnetic.bin")


def copy_flash_set(target, source, env):
    project = env.subst("$PROJECT_DIR")
    navimeris = os.path.normpath(os.path.join(project, env.GetProjectOption("custom_navimeris", DEFAULT_NAVIMERIS)))
    sources = [os.path.join(navimeris, FLASH_SET), os.path.join(navimeris, FLASH_HEADERS)]
    targets = [os.path.join(env.subst("$PROJECT_DATA_DIR"), "navi", "1"),
               os.path.join(env.subst("$PROJECT_DATA_DIR"), "navi", "headers", "1")]

    missing = [os.path.join(source, name) for source in sources for name in CARD_FILES
               if not os.path.isfile(os.path.join(source, name))]
    if missing:
        print(f"Flash data: {', '.join(missing)} missing; run python navimeris.py flash in NaviMeris")
        return 1

    shutil.rmtree(env.subst("$PROJECT_DATA_DIR"), ignore_errors=True)

    for source, target in zip(sources, targets):
        os.makedirs(target)

        for name in CARD_FILES:
            shutil.copy2(os.path.join(source, name), target)

    print(f"Flash data: the flash set and its headers from {sources[0]} and {sources[1]} copied into "
          f"{', '.join(targets)}")
    print("Flash data: the upload REPLACES EVERYTHING IN FLASH")
    return 0


env.AddCustomTarget(  # noqa: F821
    name="flashdata",
    dependencies=None,
    actions=[copy_flash_set, '"$PYTHONEXE" -m platformio run -e "$PIOENV" -t uploadfs'],
    title="Flash data",
    description="Copy NaviMeris's flash set into data/ and upload it to the flash data partition, replacing all in it")
