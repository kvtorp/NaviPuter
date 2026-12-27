# Licences and acknowledgements

NaviPuter itself is under the MIT licence, in `LICENSE` at the top of the repository. It is built on the work of
others. This folder collects the licence of everything that goes into the firmware,
each as a verbatim text file, and acknowledges the data and tools that the firmware is made with.

Everything in the firmware ships its notice: the licences below ask for the copyright notice, the conditions and the
disclaimer to go with every binary copy. The device shows them in its web view: this README and every text here are
built into NaviView, the page the firmware serves (Device > Web view, Licences), and so into its copy on the card,
for a browser to open without the device. The device's small screen is no place to read them.

`tools/check_licenses.py` runs before every build, and fails it when a library, a vendored library, a font or the
framework is missing from the tables below, or has a version other than the one recorded; and when a text file is
missing, or is in the folder without being listed. When a library is added or updated: read its licence, copy the
text here, and update its row.

## In the firmware

The first column is what the check knows the component by: the folder name of a library PlatformIO installs, the
path of a vendored library or font, or the framework package. A dash is a part of the row above it, or of the
framework, with no key of its own.

| Key | Component | Version | Licence | Text |
|---|---|---|---|---|
| `lib/0_erfa` | ERFA, Essential Routines for Fundamental Astronomy, derived from the IAU's SOFA (NumFOCUS Foundation) | subset, 2013-2023 | BSD 3-clause | [erfa.txt](erfa.txt) |
| `lib/0_geodesic` | GeographicLib's geodesic routines in C (Charles Karney): geodesics on the ellipsoid, for the great circles | 2.2, unchanged | MIT | [geographiclib.txt](geographiclib.txt) |
| `M5GFX` | M5GFX (M5Stack) | 0.2.28 | MIT | [m5gfx.txt](m5gfx.txt) |
| - | LovyanGFX, the graphics core of M5GFX, with Adafruit GFX (the default font, Font0), Adafruit ILI9341 and TFT_eSPI | in M5GFX | FreeBSD, BSD, MIT | [lovyangfx.txt](lovyangfx.txt) |
| `M5Unified` | M5Unified (M5Stack) | 0.2.21 | MIT | [m5unified.txt](m5unified.txt) |
| `M5Cardputer` | M5Cardputer (M5Stack) | 1.1.1 | MIT | [m5cardputer.txt](m5cardputer.txt) |
| - | Adafruit TCA8418, the keyboard controller driver in M5Cardputer | in M5Cardputer | BSD | [adafruit-tca8418.txt](adafruit-tca8418.txt) |
| `Regexp` | Regexp (Nick Gammon), based on the pattern matching of Lua (Lua.org, PUC-Rio) | 0.1.0 | MIT | [regexp-lua.txt](regexp-lua.txt) |
| `NaviView/lib/knockout-3.5.1.js` | Knockout (Steven Sanderson, the Knockout.js team and contributors), inlined in NaviView, the web view's page served from the firmware | 3.5.1 | MIT | [knockout.txt](knockout.txt) |
| `assets/fonts/JetBrainsMono-Regular.ttf` | JetBrains Mono, the font of the screen | 2.304 | SIL Open Font License 1.1 | [jetbrains-mono-ofl.txt](jetbrains-mono-ofl.txt) |
| `framework-arduinoespressif32` | Arduino core for the ESP32 (Espressif), 2.0.17, with ESP-IDF v4.4.7 precompiled | 3.20017.241212 | LGPL 2.1 or later | [arduino-esp32-lgpl-2.1.txt](arduino-esp32-lgpl-2.1.txt) |
| - | ESP-IDF (Espressif): drivers, Wi-Fi and Bluetooth stacks, Mbed TLS (ARM), Bluedroid | v4.4.7 | Apache 2.0 | [esp-idf-apache-2.0.txt](esp-idf-apache-2.0.txt) |
| - | ESP-IDF's list of its third party code; also FreeBSD net80211 (BSD) and the Xtensa HAL (MIT) | v4.4.7 | various | [esp-idf-third-party.txt](esp-idf-third-party.txt) |
| - | FreeRTOS (Amazon) | in ESP-IDF | MIT | [freertos.txt](freertos.txt) |
| - | lwIP (Swedish Institute of Computer Science) | in ESP-IDF | BSD 3-clause | [lwip.txt](lwip.txt) |
| - | wpa_supplicant (Jouni Malinen and contributors) | in ESP-IDF | BSD 3-clause | [wpa-supplicant.txt](wpa-supplicant.txt) |
| - | FatFs (ChaN) | in ESP-IDF | BSD style, 1 clause | [fatfs.txt](fatfs.txt) |
| - | TLSF memory allocator (Matthew Conte) | in ESP-IDF | BSD 3-clause | [tlsf.txt](tlsf.txt) |
| - | cJSON (Dave Gamble and contributors) | in ESP-IDF | MIT | [cjson.txt](cjson.txt) |
| - | protobuf-c (Dave Benson and the protobuf-c authors) | in ESP-IDF | BSD 2-clause | [protobuf-c.txt](protobuf-c.txt) |
| - | Newlib, the C library of the toolchain | in the toolchain | BSD and similar | [newlib.txt](newlib.txt) |

Not listed, as they ask for nothing in a binary: libgcc and libstdc++, the runtime of the GCC toolchain, are under the
GPL 3 with the GCC Runtime Library Exception.

The parts of ESP-IDF listed are those the linker map shows in the firmware. The Arduino core links in Wi-Fi,
Bluetooth, TLS and provisioning; NaviPuter uses Wi-Fi alone, as the web view's access point, with lwIP and
wpa_supplicant. Of M5GFX's bundled extras, the CJK and Japanese
fonts and the PNG, JPEG, QOI and QR code decoders are dropped by the linker; only Font0 stays.

The Arduino core is under the LGPL 2.1, and is linked statically: whoever has the firmware must be able to relink it
against a changed core. The whole source of NaviPuter is public, under the MIT licence (`LICENSE`), so anyone can
rebuild it with a changed core.

## On the card

The card is part of the device: a correctly made card and the firmware are one whole, as the device runs in emergency
mode without it. So what the card's files are made from is listed here as the firmware's parts are, keyed by its
source in NaviFication's `sources.toml`; the check requires a row for every source there. Where the data's licence asks
for attribution, it is given here; where it goes on the device is still to be decided (2026-12-17).

The card carries its own: NaviMeris writes `/sd/navi/licenses/` with the set, `lights.csv` (the lights as CSV, the
derived database in a form any program reads, as the ODbL asks of one given out), `README.txt` (the attribution, the
licences, the snapshots it was made from) and `odbl-1.0.txt` (2026-12-18). The device does not read them.

| Key | Data | Version | Licence | Text |
|---|---|---|---|---|
| `source:de440` | JPL Planetary and Lunar Ephemerides DE440 (Jet Propulsion Laboratory, Caltech, for NASA): the planets, the Sun and the Moon | DE440 | US Government work, no restriction | - |
| `source:jup365` | JPL satellite ephemeris jup365: the moons of Jupiter, for their eclipses | jup365 | US Government work, no restriction | - |
| `source:hipparcos` | The Hipparcos Catalogue (ESA, SP-1200, 1997), through the CDS, Strasbourg: the stars | I/239 | free for scientific and other use, with acknowledgement (below) | - |
| `source:wmm2025` | The World Magnetic Model 2025 (NOAA NCEI and the British Geological Survey): the magnetic variation, `magnetic.bin`, and the self test's test values | WMM-2025 | public domain, US Government work, no restriction | - |
| `source:osm_lights` | OpenStreetMap, © OpenStreetMap contributors, through QLever (University of Freiburg): the lights of the world, `lights.bin` and `lights.idx`, derived databases offered under the same licence | the map of the day of the build | ODbL 1.0 | [odbl-1.0.txt](odbl-1.0.txt) |
| `source:osm_aids` | OpenStreetMap, © OpenStreetMap contributors, through QLever (University of Freiburg): the navigational lights and the cardinal marks, `aids.bin` and its indexes, derived databases offered under the same licence | the map of the day of the build | ODbL 1.0 | [odbl-1.0.txt](odbl-1.0.txt) |
| `source:osm_harbours` | OpenStreetMap, © OpenStreetMap contributors, through QLever (University of Freiburg): the harbours of refuge, marinas, harbours and anchorages, `harbours.bin` and its indexes, derived databases offered under the same licence | the map of the day of the build | ODbL 1.0 | [odbl-1.0.txt](odbl-1.0.txt) |
| `source:wikidata_lights` | Wikidata (Wikimedia Foundation): the lights of the lighthouses the map shows no light for, in `lights.bin` | the day of the build | CC0 1.0, no attribution required | - |

## Installed, not in the firmware

| Key | Component | Version | Licence | Text |
|---|---|---|---|---|
| `IRremote` | IRremote, a dependency of M5Cardputer; the linker drops it | 4.7.1 | MIT | - |

## Acknowledgements

Not in the firmware, so with nothing to ship, but NaviPuter would not be without them.

Data, made into the files on the SD card:

- **JPL Planetary and Lunar Ephemerides DE440**, and the satellite ephemerides jup365, mar099 and sat480, from the
  Jet Propulsion Laboratory, California Institute of Technology, for NASA. Park, R. S., Folkner, W. M., Williams,
  J. G., Boggs, D. H. (2021), "The JPL Planetary and Lunar Ephemerides DE440 and DE441", The Astronomical Journal
  161:105.
- **The Hipparcos Catalogue**, European Space Agency (1997), The Hipparcos and Tycho Catalogues, ESA SP-1200.
- **The IAU SOFA library**, the origin of ERFA: Standards of Fundamental Astronomy, International Astronomical Union,
  http://www.iausofa.org.

In the firmware, with nothing to ship either:

- **High Resolution Globe of Jupiter**, PIA02873, Cassini, 7 December 2000: NASA/JPL/University of Arizona, whose
  images are free to use with that credit. Cropped and scaled, the planet on the eclipse page (`assets/jupiter.png`).

Papers whose methods or values the code and the data use:

- Kervella, P., Mignard, F., Mérand, A., Thévenin, F. (2016), "Close stellar conjunctions of α Centauri A and B until
  2050", Astronomy & Astrophysics 594, A107. The orbit of α Centauri B around A and the masses, for Rigil Kentaurus
  (NaviFication, `navification/models/alpha_centauri.py`).
- Kervella, P., Thévenin, F., Lovis, C. (2017), "Proxima's orbit around α Centauri", Astronomy & Astrophysics 598, L7.
  The position, proper motion, parallax and radial velocity of the α Centauri A-B barycentre (NaviFication, `navification/models/alpha_centauri.py`).
- Bennett, G. G. (1982), "The calculation of astronomical refraction in marine navigation", Journal of Navigation 35,
  255-259. The refraction of the sight reduction and of the horizon position (`stars_calc.cpp`).
- Krüger, L. (1912), "Konforme Abbildung des Erdellipsoids in der Ebene", Veröffentlichung des Königlich Preussischen
  Geodätischen Institutes, Neue Folge 52, Potsdam; in the form of Karney, C. F. F. (2011), "Transverse Mercator with an
  accuracy of a few nanometers", Journal of Geodesy 85, 475-485. The series for the meridian arc and its inverse, in
  the third flattening, of the rhumb lines on the ellipsoid (`geodesy.cpp`).

Tools on the PC, used to make the data and the font:

- **Skyfield** (Brandon Rhodes, MIT) and **jplephem** (Brandon Rhodes, MIT), for reading the ephemerides and the
  catalogue, and for the self test's references.
- **mpmath** (BSD 3-clause) and **pandas** (BSD 3-clause), for the self test's references.
- **PyERFA** (the Astropy project, BSD 3-clause), ERFA for Python.
- **NumPy** (BSD 3-clause).
- **FreeType** (FreeType Licence) and **freetype-py** (BSD), for rasterising the screen font.
- **PlatformIO** (Apache 2.0), the build system, and the Espressif GCC toolchain.
