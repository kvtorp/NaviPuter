"""
Converts the splash image, assets/splash.png, into lib/3_menu/src/splash.h: the pixels as RGB565, compiled into
flash, so that the welcome page needs neither the SD card nor any memory to decode it. Run by PlatformIO before every
build (extra_scripts in platformio.ini); the header is written only when the image or this script is newer. Can also
be run on its own: python tools/convert_splash.py

The header is generated, and not kept in git: edit the image, never the header.

The image must be 240 x 135, the whole display lying down. Only the Python standard library is used: the PNG must be
8 bits per channel, not interlaced, greyscale, RGB or palette, with or without alpha; that is what image editors
write by default. Alpha is laid over black, the background of the display. The colours are dithered from 24 to 16
bits (Floyd-Steinberg), so that gradients such as a sky do not show bands.

M5GFX takes uint16_t pixel data with the bytes swapped, unless told otherwise (setSwapBytes, off by default): the
values are written swapped, so that pushImage shows them as they are.
"""

import os
import struct
import sys
import zlib

IMAGE = os.path.join("assets", "splash.png")
HEADER = os.path.join("lib", "3_menu", "src", "splash.h")

WIDTH = 240
HEIGHT = 135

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


def read_png(path):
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

    if (width, height) != (WIDTH, HEIGHT):
        raise ImageError("%d x %d, must be %d x %d" % (width, height, WIDTH, HEIGHT))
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
    levels = (31, 63, 31)
    values = []

    for y in range(HEIGHT):
        for x in range(WIDTH):
            pixel = work[y][x]
            quantised = []

            for channel in range(3):
                value = min(255.0, max(0.0, pixel[channel]))
                level = int(round(value * levels[channel] / 255))
                quantised.append(level)

                if not DITHER:
                    continue

                error = value - level * 255 / levels[channel]

                if x + 1 < WIDTH:
                    work[y][x + 1][channel] += error * 7 / 16
                if y + 1 < HEIGHT and x > 0:
                    work[y + 1][x - 1][channel] += error * 3 / 16
                if y + 1 < HEIGHT:
                    work[y + 1][x][channel] += error * 5 / 16
                if y + 1 < HEIGHT and x + 1 < WIDTH:
                    work[y + 1][x + 1][channel] += error * 1 / 16

            red, green, blue = quantised
            values.append((red << 11) | (green << 5) | blue)

    return values


def swap_bytes(value):
    return ((value & 0xFF) << 8) | (value >> 8)


def write_header(path, values):
    lines = [
        "// Generated by tools/convert_splash.py from %s: do not edit, edit the image" % IMAGE.replace(os.sep, "/"),
        "",
        "#ifndef NAVIPUTER_SPLASH_H",
        "#define NAVIPUTER_SPLASH_H",
        "",
        "#include <Arduino.h>",
        "",
        "constexpr int32_t SPLASH_WIDTH = %d;" % WIDTH,
        "constexpr int32_t SPLASH_HEIGHT = %d;" % HEIGHT,
        "",
        "// RGB565, row by row, each value with its bytes swapped: the way pushImage takes uint16_t data",
        "static const uint16_t SPLASH_PIXELS[SPLASH_WIDTH * SPLASH_HEIGHT] PROGMEM = {",
    ]

    per_line = 12

    for start in range(0, len(values), per_line):
        chunk = values[start:start + per_line]
        lines.append("    " + ", ".join("0x%04X" % swap_bytes(value) for value in chunk) + ",")

    lines += [
        "};",
        "",
        "#endif //NAVIPUTER_SPLASH_H",
        "",
    ]

    with open(path, "w", encoding="ascii", newline="\n") as f:
        f.write("\n".join(lines))


def is_current(image, header, script):
    if not os.path.exists(header):
        return False

    newest_source = max(os.path.getmtime(image), os.path.getmtime(script))
    return os.path.getmtime(header) >= newest_source


def main(project_dir, script):
    image = os.path.join(project_dir, IMAGE)
    header = os.path.join(project_dir, HEADER)

    if not os.path.exists(image):
        print("Splash: %s not found" % IMAGE)
        return False

    if is_current(image, header, script):
        print("Splash: %s is up to date" % HEADER)
        return True

    try:
        pixels = read_png(image)
    except (ImageError, zlib.error, struct.error, ValueError) as error:
        print("Splash: %s: %s" % (IMAGE, error))
        return False

    write_header(header, to_rgb565(pixels))
    print("Splash: %s written from %s" % (HEADER, IMAGE))
    return True


try:
    Import("env")  # noqa: F821, defined when run by PlatformIO
except NameError:
    env = None

if env is not None:
    project = env.subst("$PROJECT_DIR")
    if not main(project, os.path.join(project, "tools", "convert_splash.py")):
        env.Exit(1)
elif __name__ == "__main__":
    here = os.path.abspath(__file__)
    sys.exit(0 if main(os.path.dirname(os.path.dirname(here)), here) else 1)
