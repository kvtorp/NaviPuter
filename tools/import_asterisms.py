"""
Imports the asterisms, the lines that join stars into the shapes the eye finds in the sky, from the navigator's
celestial globe, an OpenSCAD model (StarSphere's constellations.scad), into assets/asterisms.json. Run by hand, when
the model changes: the JSON is kept in git, so that the project builds without the model, and the model is only read.

    python tools/import_asterisms.py PATH/TO/constellations.scad

The model holds ConstellationPoints: for each asterism its name, its stars as [name, [right ascension, declination]]
in degrees, J2000, written with two functions of its own, and its lines as pairs of indices into its stars. The
functions are taken as the model means them:
    hatoDec(h, m, s)                 15 (h + m/60 + s/3600), negative h negative; h = 0 positive
    base60toDec(d, m, s[, zerosign]) d + m/60 + s/3600 with the sign of d; d = 0 takes the sign of zerosign (1 if
                                     not given). OpenSCAD's sign(0) is 0, so the model itself makes a declination
                                     of zero degrees 0 whatever its minutes; that is not what it means, and not taken
Comments, // and /* */, are left out, and with them the asterisms commented out.

The JSON: a list of asterisms, each {"name", "stars": [[name, ra, dec], ...], "lines": [[i, j], ...]}, the
angles in degrees. Every line is checked to join two stars of its asterism.
"""

import json
import math
import os
import re
import sys

OUTPUT = os.path.join("assets", "asterisms.json")

NUMBER = r"\s*(-?\d+(?:\.\d*)?)\s*"
HOURS = re.compile(r"hatoDec\(" + NUMBER + "," + NUMBER + "," + NUMBER + r"\)")
DEGREES = re.compile(r"base60toDec\(" + NUMBER + "," + NUMBER + "," + NUMBER + r"(?:," + NUMBER + r")?\)")


def hours_to_degrees(match):
    hours, minutes, seconds = (float(g) for g in match.groups())
    sign = -1 if hours < 0 else 1
    return repr(15 * sign * (abs(hours) + (minutes + seconds / 60) / 60))


def base60_to_degrees(match):
    text = match.groups()
    degrees, minutes, seconds = (float(g) for g in text[:3])
    zero_sign = float(text[3]) if text[3] is not None else 1
    negative = text[0].strip().startswith("-") or (degrees == 0 and zero_sign < 0)
    return repr((-1 if negative else 1) * (abs(degrees) + (minutes + seconds / 60) / 60))


def strip_comments(source):
    source = re.sub(r"/\*.*?\*/", "", source, flags=re.S)
    return re.sub(r"//[^\n]*", "", source)


def parse(source):
    body = strip_comments(source)
    start = body.index("ConstellationPoints")
    body = body[body.index("=", start) + 1:body.index("];", start) + 1]
    body = HOURS.sub(hours_to_degrees, body)
    body = DEGREES.sub(base60_to_degrees, body)
    # OpenSCAD allows a comma before a closing bracket; JSON does not
    body = re.sub(r",\s*\]", "]", body)
    return json.loads(body)


def check(asterisms):
    problems = []

    for name, stars, lines in asterisms:
        for star_name, (ra, dec) in stars:
            if not (0 <= ra < 360 and -90 <= dec <= 90):
                problems.append("%s: %s at %.4f, %.4f is not a direction" % (name, star_name, ra, dec))

        for line in lines:
            if len(line) != 2 or not all(0 <= i < len(stars) for i in line):
                problems.append("%s: line %s does not join two of its %d stars" % (name, line, len(stars)))

    return problems


def main(model):
    with open(model, encoding="utf-8") as f:
        asterisms = parse(f.read())

    problems = check(asterisms)

    if problems:
        print("Asterisms: the model breaks its rules:\n" + "\n".join("- " + p for p in problems))
        return False

    out = [{"name": name,
            "stars": [[star_name, round(ra, 6), round(dec, 6)] for star_name, (ra, dec) in stars],
            "lines": lines}
           for name, stars, lines in asterisms]

    project = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    path = os.path.join(project, OUTPUT)

    with open(path, "w", encoding="utf-8", newline="\n") as f:
        json.dump(out, f, ensure_ascii=False, indent=1)
        f.write("\n")

    stars = sum(len(a["stars"]) for a in out)
    lines = sum(len(a["lines"]) for a in out)
    print("Asterisms: %d asterisms, %d stars, %d lines written to %s" % (len(out), stars, lines, OUTPUT))
    return True


if __name__ == "__main__":
    if len(sys.argv) != 2:
        print(__doc__)
        sys.exit(2)

    sys.exit(0 if main(sys.argv[1]) else 1)
