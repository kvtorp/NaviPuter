"""
Makes the reference values of the self test, computed independently of the device's code:
- lib/2_astronomy/src/stars_references_test.cpp: the apparent geocentric right ascension and declination of the sun,
  moon, planets and some stars at fixed times, and their geometric azimuth and altitude for observers on the
  ellipsoid, by Skyfield from JPL DE440 and the Hipparcos catalogue; and the names of the catalogue's stars, in order.
- lib/0_geodesy/src/geodesy_references_test.cpp: rhumb line courses, distances and destinations on the WGS84
  ellipsoid, by mpmath at 30 digits: the meridian arc integrated numerically (the device uses a series), the isometric
  latitude in closed form, destinations by root finding.
- lib/2_magnetic/src/magnetic_references_test.cpp: the magnetic field, X north, Y east, Z down, at NOAA's 100 test
  places and dates of the World Magnetic Model, as NOAA gives them in its archive (NaviFication decisions/magnetic.toml):
  made by NOAA's own software, not by NaviFication's model, which the device follows.

Run by hand when a reference is to change; the output is kept in git, so the build does not need this script:

    python tools/make_test_references.py
    python tools/make_test_references.py --magnetic     the magnetic references alone

The bodies, their numbers and NAIF ids, and the stars come from NaviFication (decisions/bodies.toml and stars.toml),
as everything else does: no list of its own. DE440 and Hipparcos come from NaviFication's source cache, checked by
their SHA-256, downloaded once if missing (navification.fetch).

It needs skyfield and mpmath (pip install skyfield mpmath), which the Python of PlatformIO does not have.

The device takes UT1 as UTC (info/timekeeping.md), so the timescale here does too: delta T is set to TT - UTC,
69.184 s, which makes UT1 equal UTC. Skyfield ignores polar motion, as the device does. The planets are the system
barycentres, as in the device's ephemeris; for Jupiter and Saturn that differs from the planet by under 0.1".
Rigil Kentaurus, alpha Centauri A, follows its orbit around the A-B barycentre, by the model in NaviFication
(navification/models/alpha_centauri.py), the one NaviMeris makes the card's star file with.
"""

import os
import sys

import mpmath
from skyfield.api import Star, load as skyfield, load_file, wgs84
from skyfield.data import hipparcos

MAGNETIC_ONLY = sys.argv[1:] == ["--magnetic"]

# The shared definitions, the NaviFication submodule, however Python was started
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "NaviFication"))
from navification.fetch import source_path  # noqa: E402
from navification.load import FIRST_STAR, load as load_definitions  # noqa: E402
from navification.models.alpha_centauri import rigil_kentaurus  # noqa: E402
from navification.models import wmm  # noqa: E402

STARS_OUTPUT = os.path.join("lib", "2_astronomy", "src", "stars_references_test.cpp")
GEODESY_OUTPUT = os.path.join("lib", "0_geodesy", "src", "geodesy_references_test.cpp")
MAGNETIC_OUTPUT = os.path.join("lib", "2_magnetic", "src", "magnetic_references_test.cpp")

TT_MINUS_UTC = 69.184

DEFINITIONS = load_definitions()

TIMES = [
    (2026, 9, 13, 22, 0, 0),
    (2027, 3, 21, 6, 30, 0),
    (2031, 12, 1, 18, 15, 0),
]

ALMANAC_STARS = ["Sirius", "Vega", "Polaris", "Canopus", "Arcturus", "Rigil Kentaurus", "Achernar"]
ALMANAC_SOLAR = ["Sun", "Venus", "Moon", "Mars", "Jupiter", "Saturn"]

OBSERVERS = [
    ("Copenhagen", 55.6761, 12.5683),
    ("Cape Town", -33.9249, 18.4241),
    ("Honolulu", 21.3069, -157.8583),
]
HORIZON_STARS = ["Sirius", "Polaris", "Arcturus"]
HORIZON_SOLAR = ["Sun", "Moon", "Venus", "Jupiter"]

# WGS84
mpmath.mp.dps = 30
A = mpmath.mpf(6378137)
F = 1 / mpmath.mpf("298.257223563")
E2 = F * (2 - F)
E = mpmath.sqrt(E2)
METRES_PER_NM = 1852


def meridian_arc(phi):
    return A * (1 - E2) * mpmath.quad(lambda t: (1 - E2 * mpmath.sin(t) ** 2) ** mpmath.mpf(-1.5), [0, phi])


def isometric_latitude(phi):
    return mpmath.atanh(mpmath.sin(phi)) - E * mpmath.atanh(E * mpmath.sin(phi))


def parallel_radius(phi):
    return A * mpmath.cos(phi) / mpmath.sqrt(1 - E2 * mpmath.sin(phi) ** 2)


def wrap_longitude(degrees):
    degrees = mpmath.fmod(degrees + 180, 360)
    degrees = degrees + 360 if degrees <= 0 else degrees
    return degrees - 180


def rhumb_inverse(lat1, lon1, lat2, lon2):
    """Course in degrees and distance in nm along the rhumb line, the shorter way round in longitude."""
    phi1, phi2 = mpmath.radians(lat1), mpmath.radians(lat2)
    dlambda = mpmath.radians(wrap_longitude(mpmath.mpf(lon2) - lon1))
    dpsi = isometric_latitude(phi2) - isometric_latitude(phi1)
    course = mpmath.atan2(dlambda, dpsi)

    if lat1 == lat2:
        distance = abs(dlambda) * parallel_radius(phi1)
    else:
        distance = (meridian_arc(phi2) - meridian_arc(phi1)) / mpmath.cos(course)

    return mpmath.fmod(mpmath.degrees(course) + 360, 360), distance / METRES_PER_NM


def rhumb_direct(lat1, lon1, course, distance):
    """The latitude and longitude reached along the rhumb line, degrees."""
    phi1 = mpmath.radians(lat1)
    alpha = mpmath.radians(course)
    s = mpmath.mpf(distance) * METRES_PER_NM
    target = meridian_arc(phi1) + s * mpmath.cos(alpha)

    if abs(mpmath.cos(alpha)) < mpmath.mpf("1e-20"):
        phi2 = phi1
        dlambda = s * mpmath.sin(alpha) / parallel_radius(phi1)
    else:
        phi2 = mpmath.findroot(lambda p: meridian_arc(p) - target, phi1 + s * mpmath.cos(alpha) / A)
        dlambda = mpmath.tan(alpha) * (isometric_latitude(phi2) - isometric_latitude(phi1))

    return mpmath.degrees(phi2), wrap_longitude(lon1 + mpmath.degrees(dlambda))


B = A * (1 - F)
EP2 = E2 / (1 - E2)


def unwrap_like(angle, reference):
    """angle moved by whole turns to within half a turn of reference: atan2 of an angle that runs with sigma."""
    return angle + 2 * mpmath.pi * mpmath.nint((reference - angle) / (2 * mpmath.pi))


def geodesic_direct(lat1, lon1, azimuth, distance):
    """The geodesic from a position along an azimuth for a distance in nm, by Bessel's auxiliary sphere: the distance
    and longitude integrals (Karney 2013, eqs. 7 and 8) by quadrature at 30 digits, where the device's GeographicLib
    uses their series. Returns the latitude, longitude and azimuth reached, and the latitude, longitude and distance
    in nm of the first vertex ahead (the arc 90 or 270 degrees from the northward equator crossing), and whether it
    comes before the end."""
    phi1, alpha1 = mpmath.radians(lat1), mpmath.radians(azimuth)
    beta1 = mpmath.atan((1 - F) * mpmath.tan(phi1))
    salp0 = mpmath.sin(alpha1) * mpmath.cos(beta1)
    calp0 = mpmath.hypot(mpmath.cos(alpha1), mpmath.sin(alpha1) * mpmath.sin(beta1))
    sigma1 = mpmath.atan2(mpmath.sin(beta1), mpmath.cos(alpha1) * mpmath.cos(beta1))
    k2 = EP2 * calp0 ** 2

    def arc_length(s1, s2):
        return B * mpmath.quad(lambda s: mpmath.sqrt(1 + k2 * mpmath.sin(s) ** 2), [s1, s2])

    def at(sigma):
        """Latitude, longitude, azimuth in degrees at sigma, the longitude unwrapped from lon1."""
        beta = mpmath.atan2(calp0 * mpmath.sin(sigma), mpmath.hypot(calp0 * mpmath.cos(sigma), salp0))
        alpha = mpmath.atan2(salp0, calp0 * mpmath.cos(sigma))
        omega = unwrap_like(mpmath.atan2(salp0 * mpmath.sin(sigma), mpmath.cos(sigma)), sigma)
        omega1 = unwrap_like(mpmath.atan2(salp0 * mpmath.sin(sigma1), mpmath.cos(sigma1)), sigma1)
        i3 = mpmath.quad(lambda s: (2 - F) / (1 + (1 - F) * mpmath.sqrt(1 + k2 * mpmath.sin(s) ** 2)),
                         [sigma1, sigma])
        dlambda = omega - omega1 - F * salp0 * i3
        phi = mpmath.atan2(mpmath.tan(beta), 1 - F)
        return mpmath.degrees(phi), wrap_longitude(lon1 + mpmath.degrees(dlambda)), mpmath.degrees(alpha)

    s12 = mpmath.mpf(distance) * METRES_PER_NM
    sigma2 = mpmath.findroot(lambda s: arc_length(sigma1, s) - s12, sigma1 + s12 / B)
    lat2, lon2, azi2 = at(sigma2)

    ahead = mpmath.fmod(mpmath.pi / 2 - sigma1, mpmath.pi)
    ahead = ahead + mpmath.pi if ahead < 0 else ahead
    vertex_lat, vertex_lon, _ = at(sigma1 + ahead)
    vertex_distance = arc_length(sigma1, sigma1 + ahead) / METRES_PER_NM

    return (lat2, lon2, mpmath.fmod(azi2 + 360, 360), vertex_lat, vertex_lon, vertex_distance,
            sigma1 + ahead < sigma2)


# Long enough for the ellipsoid to matter, short of nearly antipodal, where the shortest geodesic is not this one
GEODESICS = [
    ("Copenhagen, 300 for 3300 nm", 55.6761, 12.5683, 300.0, 3300.0),
    ("Cape Town, 250 for 3200 nm", -33.9249, 18.4241, 250.0, 3200.0),
    ("Honolulu, 300 for 3400 nm", 21.3069, -157.8583, 300.0, 3400.0),
    ("the equator crossed, 45 for 6000 nm", -10.0, -30.0, 45.0, 6000.0),
    ("past the vertex, 120 for 2000 nm", 50.0, -20.0, 120.0, 2000.0),
    ("a short hop, 33 for 1.5 nm", 55.0, 12.0, 33.0, 1.5),
]


RHUMB_INVERSE = [
    ("Copenhagen to New York", 55.6761, 12.5683, 40.7128, -74.0060),
    ("Cape Town to Rio", -33.9249, 18.4241, -22.9068, -43.1729),
    ("1 degree along the equator", 0.0, 0.0, 0.0, 1.0),
    ("1 degree along a meridian at 45N", 45.0, 10.0, 46.0, 10.0),
    ("along the parallel of 60N", 60.0, 0.0, 60.0, 10.0),
    ("Honolulu to Tokyo, across 180", 21.3069, -157.8583, 35.6762, 139.6503),
    ("a short hop", 55.0, 12.0, 55.01, 12.02),
]

RHUMB_DIRECT = [
    ("from Copenhagen, 237.5 for 123.4 nm", 55.6761, 12.5683, 237.5, 123.4),
    ("from Cape Town, 10 for 2000 nm", -33.9249, 18.4241, 10.0, 2000.0),
    ("east along 60N for 300 nm", 60.0, 0.0, 90.0, 300.0),
    ("north from 0,0 for 60 nm", 0.0, 0.0, 0.0, 60.0),
    ("north east near the pole", 89.0, 0.0, 45.0, 50.0),
    ("west across 180", -15.0, -179.5, 265.0, 90.0),
]


def number(value, digits=17):
    return mpmath.nstr(value, digits, strip_zeros=False) if isinstance(value, mpmath.mpf) else repr(float(value))


def write(path, lines):
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines) + "\n")
    print("written", path)


def geodesy():
    lines = [
        "// Generated by tools/make_test_references.py: edit the script, never this file. Rhumb lines on the WGS84",
        "// ellipsoid by mpmath at 30 digits, the meridian arc integrated numerically, distances of 1852 m. Geodesics by",
        "// the auxiliary sphere's distance and longitude integrals, by quadrature at 30 digits.",
        "",
        '#include "geodesy_test.h"',
        "",
        "const rhumb_inverse_reference_t RHUMB_INVERSE_REFERENCES[] = {",
    ]
    for name, lat1, lon1, lat2, lon2 in RHUMB_INVERSE:
        course, distance = rhumb_inverse(lat1, lon1, lat2, lon2)
        lines.append(f'    {{ "{name}", {lat1!r}, {lon1!r}, {lat2!r}, {lon2!r}, '
                     f'{number(course)}, {number(distance)} }},')
    lines += ["};", "",
              "const size_t RHUMB_INVERSE_REFERENCE_COUNT = sizeof(RHUMB_INVERSE_REFERENCES) / "
              "sizeof(RHUMB_INVERSE_REFERENCES[0]);", "",
              "const rhumb_direct_reference_t RHUMB_DIRECT_REFERENCES[] = {"]
    for name, lat1, lon1, course, distance in RHUMB_DIRECT:
        lat2, lon2 = rhumb_direct(lat1, lon1, course, distance)
        lines.append(f'    {{ "{name}", {lat1!r}, {lon1!r}, {course!r}, {distance!r}, '
                     f'{number(lat2)}, {number(lon2)} }},')
    lines += ["};", "",
              "const size_t RHUMB_DIRECT_REFERENCE_COUNT = sizeof(RHUMB_DIRECT_REFERENCES) / "
              "sizeof(RHUMB_DIRECT_REFERENCES[0]);", "",
              "const geodesic_reference_t GEODESIC_REFERENCES[] = {"]
    for name, lat1, lon1, azimuth, distance in GEODESICS:
        lat2, lon2, azi2, vlat, vlon, vdistance, on_leg = geodesic_direct(lat1, lon1, azimuth, distance)
        lines.append(f'    {{ "{name}", {lat1!r}, {lon1!r}, {azimuth!r}, {distance!r}, {number(lat2)}, '
                     f'{number(lon2)}, {number(azi2)}, {number(vlat)}, {number(vlon)}, {number(vdistance)}, '
                     f'{"true" if on_leg else "false"} }},')
    lines += ["};", "",
              "const size_t GEODESIC_REFERENCE_COUNT = sizeof(GEODESIC_REFERENCES) / "
              "sizeof(GEODESIC_REFERENCES[0]);"]
    write(GEODESY_OUTPUT, lines)


def stars():
    ts = skyfield.timescale(delta_t=TT_MINUS_UTC)
    eph = load_file(source_path("de440", DEFINITIONS))
    earth = eph["earth"]

    with open(source_path("hipparcos", DEFINITIONS), "rb") as f:
        catalogue = hipparcos.load_dataframe(f)

    star_list = sorted(DEFINITIONS.stars, key=lambda s: s.index)
    names = [star.name for star in star_list]
    solar = {b.name: b for b in DEFINITIONS.bodies}

    # A planet by its NAIF id, the segment the ephemeris takes it from; a star by its model, alpha Centauri A with its
    # orbit, as the pipeline makes it for the card: it differs for every time
    def body(number_, t):
        if number_ < FIRST_STAR:
            return eph[next(b for b in DEFINITIONS.bodies if b.number == number_).target]
        star = star_list[number_ - FIRST_STAR]
        if star.model == "alpha_centauri":
            return rigil_kentaurus(Star, ts, t.J)
        if star.model != "":
            raise ValueError(f"{star.name}: no model {star.model!r} here")
        return Star.from_dataframe(catalogue.loc[star.hip])

    def star_number(name):
        return FIRST_STAR + star_list[names.index(name)].index

    almanac_bodies = [solar[n].number for n in ALMANAC_SOLAR] + [star_number(n) for n in ALMANAC_STARS]
    horizon_bodies = [solar[n].number for n in HORIZON_SOLAR] + [star_number(n) for n in HORIZON_STARS]

    lines = [
        "// Generated by tools/make_test_references.py: edit the script, never this file. By Skyfield from JPL DE440",
        "// and the Hipparcos catalogue, UT1 taken as UTC as the device does; planets are system barycentres.",
        "",
        '#include "stars_test.h"',
        "",
        "// The stars of the catalogue, in order: star n is body 128 + n",
        "const char *const REFERENCE_STAR_NAMES[] = {",
    ]
    lines += [f'    "{name}",' for name in names]
    lines += ["};", "",
              "const size_t REFERENCE_STAR_COUNT = sizeof(REFERENCE_STAR_NAMES) / sizeof(REFERENCE_STAR_NAMES[0]);",
              "",
              "// Apparent geocentric place: light time, aberration and deflection, ICRS axes. Hours and degrees",
              "const almanac_reference_t ALMANAC_REFERENCES[] = {"]

    for when in TIMES:
        t = ts.utc(*when)
        for b in almanac_bodies:
            ra, dec, _ = earth.at(t).observe(body(b, t)).apparent().radec()
            lines.append(f"    {{ {{ {', '.join(str(v) for v in when)} }}, {b}, "
                         f"{float(ra.hours)!r}, {float(dec.degrees)!r} }},")

    lines += ["};", "",
              "const size_t ALMANAC_REFERENCE_COUNT = sizeof(ALMANAC_REFERENCES) / sizeof(ALMANAC_REFERENCES[0]);",
              "",
              "// Geometric azimuth and altitude, no refraction, for an observer at sea level on the ellipsoid.",
              "// Degrees",
              "const horizon_reference_t HORIZON_REFERENCES[] = {"]

    for when in TIMES:
        t = ts.utc(*when)
        for place, lat, lon in OBSERVERS:
            observer = earth + wgs84.latlon(lat, lon, elevation_m=0)
            for b in horizon_bodies:
                alt, az, _ = observer.at(t).observe(body(b, t)).apparent().altaz()
                lines.append(f'    {{ {{ {", ".join(str(v) for v in when)} }}, {b}, "{place}", {lat!r}, {lon!r}, '
                             f"{float(az.degrees)!r}, {float(alt.degrees)!r} }},")

    lines += ["};", "",
              "const size_t HORIZON_REFERENCE_COUNT = sizeof(HORIZON_REFERENCES) / sizeof(HORIZON_REFERENCES[0]);",
              "",
              "// Lunar distances as the sextant reads them: Skyfield's topocentric apparent places, each point of the",
              "// discs' outlines refracted by the device's Bennett at 24 C, the bright limb by the Sun's side. Degrees",
              "const lunar_reference_t LUNAR_REFERENCES[] = {"]
    lines += lunar_lines(ts, eph, earth, body, star_number, solar)
    lines += ["};", "",
              "const size_t LUNAR_REFERENCE_COUNT = sizeof(LUNAR_REFERENCES) / sizeof(LUNAR_REFERENCES[0]);"]
    write(STARS_OUTPUT, lines)


# The device's refraction (stars_types.h): Bennett, scaled from 1010 hPa and 10 C to 1013.25 hPa and 24 C
BENNETT_SCALING = (101325 / 101000) * (283.15 / 297.15)
MOON_RADIUS_KM = 1737.4
SUN_RADIUS_KM = 695700
# The device takes a body from 5 degrees: the references from 6, and one under 12 where there is one, for the
# refraction's flattening of the outline
LUNAR_LOWEST = 6.0
LUNAR_LOW = 12.0
# Through a lunar month, the Moon on both sides of the Sun
LUNAR_TIMES = [
    (2026, 12, 20, 19, 0, 0),
    (2026, 12, 26, 2, 0, 0),
    (2027, 1, 2, 5, 30, 0),
    (2027, 1, 9, 7, 0, 0),
    (2027, 1, 14, 16, 0, 0),
]
LUNAR_OBSERVERS = [("Sitges", 41.2372, 1.8059)]
LUNAR_STARS = ["Aldebaran", "Regulus", "Spica", "Antares", "Pollux", "Altair", "Fomalhaut", "Hamal", "Nunki",
               "Sirius", "Vega", "Arcturus", "Achernar"]
# Points around an outline: the extreme is found to r (2 pi / n)^2 / 8, far under 0.001"
OUTLINE_POINTS = 720000


def bennett_geometric(altitude):
    """The refraction of a geometric altitude, radians, as stars_horizon.cpp inverts it, to convergence"""
    import numpy as np
    refraction = np.zeros_like(altitude)
    for _ in range(30):
        h = np.degrees(altitude + refraction)
        refraction = np.radians(1 / np.tan(np.radians(h + 7.31 / (h + 4.4))) / 60) * BENNETT_SCALING
    return refraction


def horizon_vector(alt, az):
    import numpy as np
    return np.array([np.cos(alt) * np.sin(az), np.cos(alt) * np.cos(az), np.sin(alt)])


def refract(v):
    import numpy as np
    horizontal = np.hypot(v[0], v[1])
    altitude = np.arctan2(v[2], horizontal)
    lifted = altitude + bennett_geometric(altitude)
    return np.array([np.cos(lifted) * v[0] / horizontal, np.cos(lifted) * v[1] / horizontal, np.sin(lifted)])


def outline(centre, radius):
    """The refracted outline of a disc around an unrefracted centre: its points, 3 x n"""
    import numpy as np
    across = np.cross(centre, [0, 0, 1])
    across /= np.linalg.norm(across)
    along = np.cross(centre, across)
    phi = np.linspace(0, 2 * np.pi, OUTLINE_POINTS, endpoint=False)
    rim = np.outer(across, np.cos(phi)) + np.outer(along, np.sin(phi))
    return refract(np.cos(radius) * centre[:, None] + np.sin(radius) * rim)


def separations(points, target):
    import numpy as np
    return np.arctan2(np.linalg.norm(np.cross(points.T, target), axis=1), points.T @ target)


def tangent(at, to):
    import numpy as np
    t = to - np.dot(to, at) * at
    return t / np.linalg.norm(t)


def lunar_lines(ts, eph, earth, body, star_number, solar):
    import numpy as np
    lines = []
    candidates = [solar["Sun"].number] + [solar[n].number for n in ["Venus", "Mars", "Jupiter", "Saturn"]] + \
                 [star_number(n) for n in LUNAR_STARS]

    for when in LUNAR_TIMES:
        t = ts.utc(*when)
        for place, lat, lon in OBSERVERS + LUNAR_OBSERVERS:
            observer = earth + wgs84.latlon(lat, lon, elevation_m=0)

            def seen(number_):
                alt, az, distance = observer.at(t).observe(body(number_, t)).apparent().altaz()
                return horizon_vector(alt.radians, az.radians), alt.degrees, distance.km

            moon, moon_alt, moon_km = seen(solar["Moon"].number)
            sun, _, sun_km = seen(solar["Sun"].number)
            if moon_alt < LUNAR_LOWEST:
                continue
            moon_radius = np.arcsin(MOON_RADIUS_KM / moon_km)
            moon_outline = outline(moon, moon_radius)
            # Of each kind one: the Sun, a far limb, a near limb, a body low down
            wanted = {"sun": True, "far": True, "near": True, "low": True}

            for b in candidates:
                other, other_alt, other_km = seen(b)
                centre = float(np.degrees(np.arccos(np.clip(np.dot(refract(moon), refract(other)), -1, 1))))
                if other_alt < LUNAR_LOWEST or not 20 <= centre <= 110:
                    continue
                is_sun = b == solar["Sun"].number
                far = not is_sun and np.dot(tangent(moon, other), tangent(moon, sun)) < 0
                low = min(other_alt, moon_alt) < LUNAR_LOW
                kinds = [k for k, v in (("sun", is_sun), ("far", far), ("near", not far and not is_sun),
                                        ("low", low)) if v and wanted[k]]
                if not kinds:
                    continue
                for k in kinds:
                    wanted[k] = False

                if is_sun:
                    # The near limbs: the nearest points of the two outlines, in turn
                    sun_outline = outline(other, np.arcsin(SUN_RADIUS_KM / other_km))
                    sun_point = refract(other)
                    for _ in range(4):
                        moon_point = moon_outline[:, np.argmin(separations(moon_outline, sun_point))]
                        sun_point = sun_outline[:, np.argmin(separations(sun_outline, moon_point))]
                    distance = separations(moon_point[:, None], sun_point)[0]
                else:
                    gaps = separations(moon_outline, refract(other))
                    distance = gaps.max() if far else gaps.min()

                lines.append(f'    {{ {{ {", ".join(str(v) for v in when)} }}, {b}, "{place}", {lat!r}, {lon!r}, '
                             f'{float(np.degrees(distance))!r}, {centre!r}, {"true" if far else "false"} }},')

    return lines


def magnetic():
    decisions = DEFINITIONS.magnetic
    archive = source_path(decisions.source, DEFINITIONS)
    values = wmm.parse_test_values(wmm.read_archive(archive, decisions.test_values))
    lines = [
        "// Generated by tools/make_test_references.py: edit the script, never this file. The World Magnetic Model's",
        f"// test values, NOAA's, from {decisions.test_values} in the archive of sources.toml's {decisions.source}: decimal",
        "// year, height above the ellipsoid in km, geodetic latitude and longitude in degrees, the declination in degrees",
        "// as printed, to 0.01, and the field X north, Y east, Z down in nT, printed to 1e-6. Public domain.",
        "",
        '#include "magnetic_test.h"',
        "",
        "const magnetic_reference_t MAGNETIC_REFERENCES[] = {",
    ]
    for v in values:
        lines.append(f"    {{ {v.year!r}, {v.height!r}, {v.latitude!r}, {v.longitude!r}, {v.declination!r}, "
                     f"{v.x!r}, {v.y!r}, {v.z!r} }},")
    lines += ["};", "",
              "const size_t MAGNETIC_REFERENCE_COUNT = sizeof(MAGNETIC_REFERENCES) / sizeof(MAGNETIC_REFERENCES[0]);"]
    write(MAGNETIC_OUTPUT, lines)


def main():
    if MAGNETIC_ONLY:
        magnetic()
        return

    if len(sys.argv) != 1:
        print(__doc__)
        sys.exit(1)

    geodesy()
    stars()
    magnetic()


if __name__ == "__main__":
    main()
