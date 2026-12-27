# Licences

The projects NaviPuter is made of and made from, the licence of each, and its full text. A dash in the Text column:
the licence has no text to carry.

## The Navi suite

| Project | Part | Licence | Text | Project page |
|---|---|---|---|---|
| NaviPuter | the firmware | MIT | [navi-suite-mit.txt](navi-suite-mit.txt) | https://github.com/kvtorp/NaviPuter |
| NaviView | the web view's page | MIT | [navi-suite-mit.txt](navi-suite-mit.txt) | https://github.com/kvtorp/NaviView |
| NaviFication | the shared definitions | MIT | [navi-suite-mit.txt](navi-suite-mit.txt) | https://github.com/kvtorp/NaviFication |
| NaviMeris | the card's data files | MIT | [navi-suite-mit.txt](navi-suite-mit.txt) | https://github.com/kvtorp/NaviMeris |

## Software

In the firmware.

| Project | Part | Licence | Text | Project page |
|---|---|---|---|---|
| ERFA (NumFOCUS Foundation), from the IAU's SOFA | astronomy routines | BSD 3-clause | [erfa.txt](erfa.txt) | https://github.com/liberfa/erfa |
| GeographicLib (Charles Karney) | geodesics | MIT | [geographiclib.txt](geographiclib.txt) | https://geographiclib.sourceforge.io |
| M5GFX (M5Stack) | graphics | MIT | [m5gfx.txt](m5gfx.txt) | https://github.com/m5stack/M5GFX |
| LovyanGFX, with Adafruit GFX, Adafruit ILI9341 and TFT_eSPI | graphics, in M5GFX | FreeBSD, BSD, MIT | [lovyangfx.txt](lovyangfx.txt) | https://github.com/lovyan03/LovyanGFX |
| M5Unified (M5Stack) | hardware | MIT | [m5unified.txt](m5unified.txt) | https://github.com/m5stack/M5Unified |
| M5Cardputer (M5Stack) | hardware | MIT | [m5cardputer.txt](m5cardputer.txt) | https://github.com/m5stack/M5Cardputer |
| Adafruit TCA8418 | keyboard, in M5Cardputer | BSD | [adafruit-tca8418.txt](adafruit-tca8418.txt) | https://github.com/adafruit/Adafruit_TCA8418 |
| Regexp (Nick Gammon), from Lua (PUC-Rio) | pattern matching | MIT | [regexp-lua.txt](regexp-lua.txt) | https://github.com/nickgammon/Regexp |
| Knockout | the web view's page | MIT | [knockout.txt](knockout.txt) | https://knockoutjs.com |
| JetBrains Mono | the screen's font | SIL Open Font License 1.1 | [jetbrains-mono-ofl.txt](jetbrains-mono-ofl.txt) | https://github.com/JetBrains/JetBrainsMono |
| Arduino core for the ESP32 (Espressif) | framework | LGPL 2.1 or later | [arduino-esp32-lgpl-2.1.txt](arduino-esp32-lgpl-2.1.txt) | https://github.com/espressif/arduino-esp32 |
| ESP-IDF (Espressif), with Mbed TLS | framework | Apache 2.0 | [esp-idf-apache-2.0.txt](esp-idf-apache-2.0.txt) | https://github.com/espressif/esp-idf |
| ESP-IDF's third party code, with FreeBSD net80211 and the Xtensa HAL | framework | BSD, MIT and others | [esp-idf-third-party.txt](esp-idf-third-party.txt) | https://github.com/espressif/esp-idf |
| FreeRTOS | in ESP-IDF | MIT | [freertos.txt](freertos.txt) | https://www.freertos.org |
| lwIP | in ESP-IDF | BSD 3-clause | [lwip.txt](lwip.txt) | https://savannah.nongnu.org/projects/lwip |
| wpa_supplicant | in ESP-IDF | BSD 3-clause | [wpa-supplicant.txt](wpa-supplicant.txt) | https://w1.fi/wpa_supplicant |
| FatFs (ChaN) | in ESP-IDF | BSD style, 1 clause | [fatfs.txt](fatfs.txt) | http://elm-chan.org/fsw/ff |
| TLSF (Matthew Conte) | in ESP-IDF | BSD 3-clause | [tlsf.txt](tlsf.txt) | https://github.com/mattconte/tlsf |
| cJSON (Dave Gamble) | in ESP-IDF | MIT | [cjson.txt](cjson.txt) | https://github.com/DaveGamble/cJSON |
| protobuf-c | in ESP-IDF | BSD 2-clause | [protobuf-c.txt](protobuf-c.txt) | https://github.com/protobuf-c/protobuf-c |
| Newlib | the C library | BSD and similar | [newlib.txt](newlib.txt) | https://sourceware.org/newlib |

The Arduino core is linked statically. The source of NaviPuter is public, so the firmware can be rebuilt against a
changed core.

## Data

On the card, and the image in the firmware.

| Data | Part | Licence | Text | CSV | Project page |
|---|---|---|---|---|---|
| JPL Planetary and Lunar Ephemerides DE440 (JPL, Caltech, for NASA) | the Sun, Moon and planets | US Government work, no restriction | - | - | https://ssd.jpl.nasa.gov/planets/eph_export.html |
| JPL satellite ephemeris jup365 | the moons of Jupiter | US Government work, no restriction | - | - | https://ssd.jpl.nasa.gov/sats/ephem/ |
| The Hipparcos Catalogue (ESA, SP-1200, 1997), through the CDS, Strasbourg | the stars | free use, with acknowledgement | - | - | https://cdsarc.cds.unistra.fr/viz-bin/cat/I/239 |
| World Magnetic Model 2025 (NOAA NCEI and the British Geological Survey) | the magnetic variation | public domain, US Government work | - | - | https://www.ncei.noaa.gov/products/world-magnetic-model |
| OpenStreetMap, © OpenStreetMap contributors, through QLever | the lights of the world | ODbL 1.0 | [odbl-1.0.txt](odbl-1.0.txt) | [lights.csv](../lights.csv) | https://www.openstreetmap.org/copyright |
| OpenStreetMap, © OpenStreetMap contributors, through QLever | navigational lights and cardinal marks | ODbL 1.0 | [odbl-1.0.txt](odbl-1.0.txt) | [aids.csv](../aids.csv) | https://www.openstreetmap.org/copyright |
| OpenStreetMap, © OpenStreetMap contributors, through QLever | harbours, marinas and anchorages | ODbL 1.0 | [odbl-1.0.txt](odbl-1.0.txt) | [harbours.csv](../harbours.csv) | https://www.openstreetmap.org/copyright |
| Wikidata | lights of lighthouses the map has none for | CC0 1.0 | [cc0-1.0.txt](cc0-1.0.txt) | - | https://www.wikidata.org |
| High Resolution Globe of Jupiter, PIA02873: NASA/JPL/University of Arizona | the image of Jupiter | free use, with that credit | - | - | https://photojournal.jpl.nasa.gov/catalog/PIA02873 |

The CSVs hold the same databases as the card's collection files, and are offered under the ODbL 1.0 with them. The
snapshots of the map each was made from are listed in [README.txt](../README.txt).
