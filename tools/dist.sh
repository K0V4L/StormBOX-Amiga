#!/bin/sh
# Called by "make dist": packs both programs with icons and the manual.
set -eu
cd "$(dirname "$0")/.."
mkdir -p dist
python3 tools/make_lha.py dist/StormTest.lha \
    assets/icons/Drawer.info=StormTest.info \
    build/StormTest=StormTest/StormTest assets/icons/StormTest.info=StormTest/StormTest.info \
    build/stormtest-cli=StormTest/stormtest-cli \
    docs/CzytajTo.txt=StormTest/CzytajTo.txt assets/icons/Text.info=StormTest/CzytajTo.txt.info \
    third_party/VT323-OFL.txt=StormTest/VT323-OFL.txt
