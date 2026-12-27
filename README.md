# NaviPuter

A single-purpose celestial navigation computer without GPS, on an M5Stack Cardputer (ESP32-S3, Arduino framework):
sights in, fix out, aiming for about 0.1 nm. It is meant as a serious primary instrument and a backup, and it always
shows the almanac values (GHA, declination) needed to redo the work by hand.

## Building

    git clone --recurse-submodules https://github.com/kvtorp/NaviPuter.git

Open it in CLion with PlatformIO, or run `pio run`. Before every build, the file formats are generated from
[NaviFication](https://github.com/kvtorp/NaviFication), the definitions shared with the data pipeline (the submodule),
and the header layering and the licences are checked. `python tools/pc_selftest.py` runs the self test on the PC,
against the copy of the card in `info/navi`.

The data files on the card are made by [NaviMeris](https://github.com/kvtorp/NaviMeris).

## Licence

MIT, in `LICENSE`. The licences of the Navi suite and of the software and data NaviPuter is made of are in
`licenses/README.md`; the references, papers and tools it builds on in `licenses/ACKNOWLEDGEMENTS.md`.

Written with Claude, Anthropic's AI model. The author set the direction, the decisions and the principles, and
reviewed the work; much of the code was written by Claude.
