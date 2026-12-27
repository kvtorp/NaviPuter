# Acknowledgements

What NaviPuter builds on with nothing to ship: the references of its data, the papers whose methods and values it
uses, and the tools on the PC. The licences of what it ships are in [README.md](README.md).

## Data

- Park, R. S., Folkner, W. M., Williams, J. G., Boggs, D. H. (2021), "The JPL Planetary and Lunar Ephemerides DE440
  and DE441", The Astronomical Journal 161:105. The satellite ephemerides jup365, mar099 and sat480, JPL.
- European Space Agency (1997), The Hipparcos and Tycho Catalogues, ESA SP-1200.
- The IAU SOFA library, the origin of ERFA: Standards of Fundamental Astronomy, International Astronomical Union,
  http://www.iausofa.org.

## Papers

- Kervella, P., Mignard, F., Mérand, A., Thévenin, F. (2016), "Close stellar conjunctions of α Centauri A and B until
  2050", Astronomy & Astrophysics 594, A107. The orbit of α Centauri B around A and the masses, for Rigil Kentaurus
  (NaviFication, `navification/models/alpha_centauri.py`).
- Kervella, P., Thévenin, F., Lovis, C. (2017), "Proxima's orbit around α Centauri", Astronomy & Astrophysics 598, L7.
  The position, proper motion, parallax and radial velocity of the α Centauri A-B barycentre (NaviFication,
  `navification/models/alpha_centauri.py`).
- Bennett, G. G. (1982), "The calculation of astronomical refraction in marine navigation", Journal of Navigation 35,
  255-259. The refraction of the sight reduction and of the horizon position (`stars_calc.cpp`).
- Krüger, L. (1912), "Konforme Abbildung des Erdellipsoids in der Ebene", Veröffentlichung des Königlich Preussischen
  Geodätischen Institutes, Neue Folge 52, Potsdam; in the form of Karney, C. F. F. (2011), "Transverse Mercator with an
  accuracy of a few nanometers", Journal of Geodesy 85, 475-485. The series for the meridian arc and its inverse, in
  the third flattening, of the rhumb lines on the ellipsoid (`geodesy.cpp`).

## Tools on the PC

- Skyfield (Brandon Rhodes, MIT) and jplephem (Brandon Rhodes, MIT): the ephemerides and the catalogue read, and the
  self test's references.
- mpmath (BSD 3-clause) and pandas (BSD 3-clause): the self test's references.
- PyERFA (the Astropy project, BSD 3-clause): ERFA for Python.
- NumPy (BSD 3-clause).
- FreeType (FreeType Licence) and freetype-py (BSD): the screen font rasterised.
- PlatformIO (Apache 2.0), the build system, and the Espressif GCC toolchain.
