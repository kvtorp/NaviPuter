"""
Converts the images of the firmware into headers: the pixels as RGB565, compiled into flash, so that showing one needs
neither the SD card nor any memory to decode it. Run by PlatformIO before every build (extra_scripts in
platformio.ini); a header is written only when its image or this script is newer. Can also be run on its own:
python tools/convert_images.py

- assets/splash.png, the welcome page, the whole display lying down, into lib/3_menu/src/splash.h
- assets/jupiter.png, the planet on the eclipse page, into lib/3_astro_ui/src/jupiter_image.h

The headers are generated, and not kept in git: edit the images, never the headers.

Only the Python standard library is used: a PNG must be 8 bits per channel, not interlaced, greyscale, RGB or palette,
with or without alpha; that is what image editors write by default. Alpha is laid over black, the background of the
display. The colours are dithered from 24 to 16 bits (Floyd-Steinberg), so that gradients such as a sky do not show
bands.

M5GFX takes uint16_t pixel data with the bytes swapped, unless told otherwise (setSwapBytes, off by default): the
values are written swapped, so that pushImage shows them as they are.
"""

import os
import struct
import sys
import zlib

# The image, its header, the name its constants start with, and the size it must have
IMAGES = (
    (os.path.join("assets", "splash.png"), os.path.join("lib", "3_menu", "src", "splash.h"), "SPLASH", 240, 135),
    (os.path.join("assets", "jupiter.png"), os.path.join("lib", "3_astro_ui", "src", "jupiter_image.h"), "JUPITER",
     50, 44),
)

DITHER = True

PNG_SIGNATURE = b"\x89PNG\r\n\x1a\n"

# Colour type: channels per pixel
CHANNELS = {
    0: 1,  # greyscale
    2: 3,  # RGB
    3: 1,  # palette index
    4: 2,  # greyscale and alpha
    6: 4,  # RGB and alpha
}


class ImageError(Exception):
    pass


def read_chunks(data):
    if not data.startswith(PNG_SIGNATURE):
        raise ImageError("not a PNG file")

    position = len(PNG_SIGNATURE)

    while position < len(data):
        length, kind = struct.unpack(">I4s", data[position:position + 8])
        yield kind, data[position + 8:position + 8 + length]
        position += 12 + length


def paeth(left, up, up_left):
    estimate = left + up - up_left
    to_left = abs(estimate - left)
    to_up = abs(estimate - up)
    to_up_left = abs(estimate - up_left)

    if to_left <= to_up and to_left <= to_up_left:
        return left
    if to_up <= to_up_left:
        return up
    return up_left


def unfilter(raw, width, height, channels):
    """The scanlines without their filters: one bytearray per row"""
    stride = width * channels
    rows = []
    previous = bytearray(stride)
    position = 0

    for _ in range(height):
        kind = raw[position]
        row = bytearray(raw[position + 1:position + 1 + stride])
        position += 1 + stride

        for i in range(stride):
            left = row[i - channels] if i >= channels else 0
            up = previous[i]
            up_left = previous[i - channels] if i >= channels else 0

            if kind == 1:
                row[i] = (row[i] + left) & 0xFF
            elif kind == 2:
                row[i] = (row[i] + up) & 0xFF
            elif kind == 3:
                row[i] = (row[i] + (left + up) // 2) & 0xFF
            elif kind == 4:
                row[i] = (row[i] + paeth(left, up, up_left)) & 0xFF
            elif kind != 0:
                raise ImageError("unknown filter %d" % kind)

        rows.append(row)
        previous = row

    return rows


def read_png(path, expected_width, expected_height):
    """The pixels as rows of (red, green, blue) in 0..255, alpha laid over black"""
    with open(path, "rb") as f:
        data = f.read()

    header = None
    palette = b""
    transparency = b""
    compressed = bytearray()

    for kind, body in read_chunks(data):
        if kind == b"IHDR":
            header = struct.unpack(">IIBBBBB", body)
        elif kind == b"PLTE":
            palette = body
        elif kind == b"tRNS":
            transparency = body
        elif kind == b"IDAT":
            compressed += body

    if header is None:
        raise ImageError("no IHDR chunk")

    width, height, depth, colour_type, _, _, interlace = header

    if (width, height) != (expected_width, expected_height):
        raise ImageError("%d x %d, must be %d x %d" % (width, height, expected_width, expected_height))
    if depth != 8:
        raise ImageError("%d bits per channel, must be 8" % depth)
    if colour_type not in CHANNELS:
        raise ImageError("colour type %d not known" % colour_type)
    if interlace != 0:
        raise ImageError("interlaced, must not be")

    channels = CHANNELS[colour_type]
    rows = unfilter(zlib.decompress(bytes(compressed)), width, height, channels)
    pixels = []

    for row in rows:
        line = []

        for x in range(width):
            values = row[x * channels:(x + 1) * channels]

            if colour_type == 0:
                red = green = blue = values[0]
                alpha = 255
            elif colour_type == 2:
                red, green, blue = values
                alpha = 255
            elif colour_type == 3:
                index = values[0]
                red, green, blue = palette[3 * index:3 * index + 3]
                alpha = transparency[index] if index < len(transparency) else 255
            elif colour_type == 4:
                red = green = blue = values[0]
                alpha = values[1]
            else:
                red, green, blue, alpha = values

            line.append((red * alpha / 255, green * alpha / 255, blue * alpha / 255))

        pixels.append(line)

    return pixels


def to_rgb565(pixels):
    """The pixels as RGB565 values, row by row, dithered if DITHER"""
    # Working copy in floats, for the error spread to the neighbours
    work = [[list(pixel) for pixel in row] for row in pixels]
    height, width = len(work), len(work[0])
    levels = (31, 63, 31)
    values = []

    for y in range(height):
        for x in range(width):
            pixel = work[y][x]
            quantised = []

            for channel in range(3):
                value = min(255.0, max(0.0, pixel[channel]))
                level = int(round(value * levels[channel] / 255))
                quantised.append(level)

                if not DITHER:
                    continue

                error = value - level * 255 / levels[channel]

                if x + 1 < width:
                    work[y][x + 1][channel] += error * 7 / 16
                if y + 1 < height and x > 0:
                    work[y + 1][x - 1][channel] += error * 3 / 16
                if y + 1 < height:
                    work[y + 1][x][channel] += error * 5 / 16
                if y + 1 < height and x + 1 < width:
                    work[y + 1][x + 1][channel] += error * 1 / 16

            red, green, blue = quantised
            values.append((red << 11) | (green << 5) | blue)

    return values


def swap_bytes(value):
    return ((value & 0xFF) << 8) | (value >> 8)


def write_header(path, image, name, width, height, values):
    lines = [
        "// Generated by tools/convert_images.py from %s: do not edit, edit the image" % image.replace(os.sep, "/"),
        "",
        "#ifndef NAVIPUTER_%s_IMAGE_H" % name,
        "#define NAVIPUTER_%s_IMAGE_H" % name,
        "",
        "#include <Arduino.h>",
        "",
        "constexpr int32_t %s_WIDTH = %d;" % (name, width),
        "constexpr int32_t %s_HEIGHT = %d;" % (name, height),
        "",
        "// RGB565, row by row, each value with its bytes swapped: the way pushImage takes uint16_t data",
        "static const uint16_t %s_PIXELS[%s_WIDTH * %s_HEIGHT] PROGMEM = {" % (name, name, name),
    ]

    per_line = 12

    for start in range(0, len(values), per_line):
        chunk = values[start:start + per_line]
        lines.append("    " + ", ".join("0x%04X" % swap_bytes(value) for value in chunk) + ",")

    lines += [
        "};",
        "",
        "#endif //NAVIPUTER_%s_IMAGE_H" % name,
        "",
    ]

    with open(path, "w", encoding="ascii", newline="\n") as f:
        f.write("\n".join(lines))


def is_current(image, header, script):
    if not os.path.exists(header):
        return False

    newest_source = max(os.path.getmtime(image), os.path.getmtime(script))
    return os.path.getmtime(header) >= newest_source


def convert(project_dir, script, image_path, header_path, name, width, height):
    image = os.path.join(project_dir, image_path)
    header = os.path.join(project_dir, header_path)

    if not os.path.exists(image):
        print("Images: %s not found" % image_path)
        return False

    if is_current(image, header, script):
        print("Images: %s is up to date" % header_path)
        return True

    try:
        pixels = read_png(image, width, height)
    except (ImageError, zlib.error, struct.error, ValueError) as error:
        print("Images: %s: %s" % (image_path, error))
        return False

    write_header(header, image_path, name, width, height, to_rgb565(pixels))
    print("Images: %s written from %s" % (header_path, image_path))
    return True


def main(project_dir, script):
    return all([convert(project_dir, script, *image) for image in IMAGES])


try:
    Import("env")  # noqa: F821, defined when run by PlatformIO
except NameError:
    env = None

if env is not None:
    project = env.subst("$PROJECT_DIR")
    if not main(project, os.path.join(project, "tools", "convert_images.py")):
        env.Exit(1)
elif __name__ == "__main__":
    here = os.path.abspath(__file__)
    sys.exit(0 if main(os.path.dirname(os.path.dirname(here)), here) else 1)
