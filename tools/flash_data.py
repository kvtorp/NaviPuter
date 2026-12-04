"""
pio run -t flashdata: puts the flash data set made by NaviMeris into the flash of the device.

The four card files of NaviMeris's flash set (output/flash/1 in the NaviMeris project, its first copy) are copied into
data/navi/, then uploaded as the flash data partition: on the device they are /flash/navi/<file>, as they are
/sd/navi/<file> on the card.

Run it on purpose, when a new data set is made; it is never part of an upload. The upload writes an image of the whole
partition, so it REPLACES EVERYTHING IN FLASH: anything the device has written there is gone. Once the device keeps
user data in flash (info/file-hardening.md), that matters.

Where NaviMeris is: custom_navimeris in platformio.ini, relative to this project.
"""

import glob
import os
import shutil

Import("env")  # noqa: F821, given by PlatformIO

DEFAULT_NAVIMERIS = "../../PycharmProjects/NaviMeris"
FLASH_SET = os.path.join("output", "flash", "1")
CARD_FILES = ("solar-catalog.bin", "solar.bin", "stars-catalog.bin", "stars.bin")


def copy_flash_set(target, source, env):
    project = env.subst("$PROJECT_DIR")
    navimeris = os.path.normpath(os.path.join(project, env.GetProjectOption("custom_navimeris", DEFAULT_NAVIMERIS)))
    flash_set = os.path.join(navimeris, FLASH_SET)
    data = os.path.join(env.subst("$PROJECT_DATA_DIR"), "navi")

    missing = [name for name in CARD_FILES if not os.path.isfile(os.path.join(flash_set, name))]
    if missing:
        print(f"Flash data: {', '.join(missing)} not in {flash_set}; run python navimeris.py flash in NaviMeris")
        return 1

    os.makedirs(data, exist_ok=True)
    for old in glob.glob(os.path.join(data, "*")):
        os.remove(old)

    for name in CARD_FILES:
        shutil.copy2(os.path.join(flash_set, name), data)

    print(f"Flash data: the flash set from {flash_set} copied into {data}")
    print("Flash data: the upload REPLACES EVERYTHING IN FLASH")
    return 0


env.AddCustomTarget(  # noqa: F821
    name="flashdata",
    dependencies=None,
    actions=[copy_flash_set, '"$PYTHONEXE" -m platformio run -e "$PIOENV" -t uploadfs'],
    title="Flash data",
    description="Copy NaviMeris's flash set into data/ and upload it to the flash data partition, replacing all in it")
