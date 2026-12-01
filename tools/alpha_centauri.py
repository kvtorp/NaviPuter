"""
Alpha Centauri A, Rigil Kentaurus, with its orbit around the A-B barycentre. Hipparcos gives A a straight line
through 1991.25, but A swings round the barycentre with B, Toliman, every 80 years on an orbit of some 8": decades
from 1991 the straight line is arcseconds off. Here A is the barycentre's straight line plus A's part of the orbit.

Used by the pipeline's stars.py, which makes the star file of the card, and by tools/make_test_references.py, which
makes the self test's references, so that the two agree. Run on its own, it checks itself against published positions:

    python tools/alpha_centauri.py

Sources:
- The orbit of B relative to A, and the mass fraction: Kervella, Mignard, Merand & Thevenin 2016, "Close stellar
  conjunctions of alpha Centauri A and B until 2050", A&A 594, A107, Table 1, column K16b.
- The barycentre at the Hipparcos epoch 1991.25, ICRS, with its proper motion, parallax and radial velocity:
  Kervella, Thevenin & Lovis 2017, "Proxima's orbit around alpha Centauri", A&A 598, L7, Table 2.

Conventions, those of visual binaries: the orbit is of B relative to A; the Thiele-Innes constants give the offset of
B from A to the north and to the east; position angles are from north through east. A is offset from the barycentre
by minus the fraction m_B / m_tot of that. The check below confirms the conventions against the Hipparcos positions of
A and B, and against measured separations and position angles.
"""

import math

# The orbit of B relative to A
PERIOD = 79.929                 # years
PERIASTRON = 1955.604           # year
ECCENTRICITY = 0.5208
SEMI_MAJOR_AXIS = 17.592        # arcseconds
INCLINATION = 79.320            # degrees
ARGUMENT_OF_PERIASTRON = 232.006  # degrees
ASCENDING_NODE = 205.064        # degrees
MASS_FRACTION_B = 0.45884       # m_B / (m_A + m_B)

# The barycentre, ICRS, at epoch 1991.25
BARYCENTRE_EPOCH = 1991.25
BARYCENTRE_RA_HOURS = 14 + 39 / 60 + 40.2068 / 3600
BARYCENTRE_DEC_DEGREES = -(60 + 50 / 60 + 13.673 / 3600)
BARYCENTRE_PM_RA = -3619.9      # mas/yr, times cos(dec)
BARYCENTRE_PM_DEC = 693.8       # mas/yr
BARYCENTRE_PARALLAX = 747.17    # mas
BARYCENTRE_RADIAL_VELOCITY = -22.393  # km/s


def b_relative_to_a(year):
    """The offset of B from A at a Julian year, arcseconds: to the north, and to the east."""
    mean_anomaly = 2 * math.pi * (year - PERIASTRON) / PERIOD
    eccentric = mean_anomaly

    for _ in range(50):
        eccentric -= (eccentric - ECCENTRICITY * math.sin(eccentric) - mean_anomaly) / \
                     (1 - ECCENTRICITY * math.cos(eccentric))

    x = math.cos(eccentric) - ECCENTRICITY
    y = math.sqrt(1 - ECCENTRICITY ** 2) * math.sin(eccentric)

    w = math.radians(ARGUMENT_OF_PERIASTRON)
    node = math.radians(ASCENDING_NODE)
    i = math.radians(INCLINATION)
    a = SEMI_MAJOR_AXIS

    # Thiele-Innes constants
    thiele_a = a * (math.cos(w) * math.cos(node) - math.sin(w) * math.sin(node) * math.cos(i))
    thiele_b = a * (math.cos(w) * math.sin(node) + math.sin(w) * math.cos(node) * math.cos(i))
    thiele_f = a * (-math.sin(w) * math.cos(node) - math.cos(w) * math.sin(node) * math.cos(i))
    thiele_g = a * (-math.sin(w) * math.sin(node) + math.cos(w) * math.cos(node) * math.cos(i))

    return thiele_a * x + thiele_f * y, thiele_b * x + thiele_g * y


def a_from_barycentre(year):
    """The offset of A from the barycentre at a Julian year, arcseconds: to the north, and to the east."""
    north, east = b_relative_to_a(year)
    return -MASS_FRACTION_B * north, -MASS_FRACTION_B * east


def rigil_kentaurus(star_class, timescale, year):
    """
    A Skyfield Star for alpha Centauri A, right at the given Julian year: the barycentre's catalogue entry, shifted by
    A's offset at that year. The shift travels along with the straight-line motion, so at that year the star is the
    barycentre plus the offset; the offset's directions differ by the 2' the barycentre has moved since 1991, 0.003" at
    most. A new Star is wanted for every year.
    """
    north, east = a_from_barycentre(year)
    dec = BARYCENTRE_DEC_DEGREES + north / 3600
    ra = BARYCENTRE_RA_HOURS + east / 3600 / 15 / math.cos(math.radians(BARYCENTRE_DEC_DEGREES))

    return star_class(ra_hours=ra, dec_degrees=dec, ra_mas_per_year=BARYCENTRE_PM_RA,
                      dec_mas_per_year=BARYCENTRE_PM_DEC, parallax_mas=BARYCENTRE_PARALLAX,
                      radial_km_per_s=BARYCENTRE_RADIAL_VELOCITY, epoch=timescale.J(BARYCENTRE_EPOCH))


def separation_and_angle(north, east):
    return math.hypot(north, east), math.degrees(math.atan2(east, north)) % 360


def check():
    """Against published positions; returns whether every one agrees."""
    cos_dec = math.cos(math.radians(BARYCENTRE_DEC_DEGREES))

    def offset(ra_seconds_a, dec_seconds_a, ra_seconds_b, dec_seconds_b):
        # Positions within the same minute of RA and Dec, both south: B from A, north and east, arcseconds
        return -(dec_seconds_b - dec_seconds_a), (ra_seconds_b - ra_seconds_a) * 15 * cos_dec

    # Hipparcos 1991.25 and SOFI 2009.1517, A and B, from Kervella et al. 2016, Table 2. Measured relative positions
    # from its Table A.1: ALMA 2014.5426 and NACO 2016.1893
    hipparcos = separation_and_angle(*offset(40.8985, 6.530, 39.3908, 22.097))
    sofi = separation_and_angle(*offset(31.813, 0.01, 30.919, 3.48))
    # Hipparcos measured B to 0.046": its relative position is checked to twice that
    cases = [
        ("Hipparcos 1991.25", 1991.25, hipparcos, 0.1),
        ("SOFI 2009.1517", 2009.1517, sofi, 0.15),
        ("ALMA 2014.5426", 2014.5426, (4.208, 282.91), 0.02),
        ("NACO 2016.1893", 2016.1893, (4.013, 305.19), 0.03),
    ]

    passed = True

    for name, year, (separation, angle), tolerance in cases:
        computed_separation, computed_angle = separation_and_angle(*b_relative_to_a(year))
        # The miss on the sky, arcseconds, from the separations and position angles
        miss = math.hypot(computed_separation - separation,
                          separation * math.radians((computed_angle - angle + 180) % 360 - 180))
        ok = miss <= tolerance
        passed = passed and ok
        print(f"{'PASS' if ok else 'FAIL'} {name}: separation {computed_separation:.3f}\" against {separation:.3f}\", "
              f"position angle {computed_angle:.2f} against {angle:.2f}, miss {miss:.3f}\", tolerance {tolerance}\"")

    # A at 1991.25 is the barycentre less the fraction of B's offset: it must land on Hipparcos A
    north, east = a_from_barycentre(1991.25)
    hip_north = -(6.530 - 13.673)
    hip_east = (40.8985 - 40.2068) * 15 * cos_dec
    miss = math.hypot(north - hip_north, east - hip_east)
    ok = miss <= 0.05
    passed = passed and ok
    print(f"{'PASS' if ok else 'FAIL'} A from the barycentre at 1991.25 against Hipparcos A: miss {miss:.3f}\"")

    return passed


if __name__ == "__main__":
    raise SystemExit(0 if check() else 1)
