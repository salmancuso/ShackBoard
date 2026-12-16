#!/bin/sh
# ShackBoard tests, run on this computer. No board needed.
# Usage, from the project folder:  sh test/run_tests.sh
set -e
cd "$(dirname "$0")/.."
# CHANGED 2026-12-16: newer gcc (GitHub's runner) refuses an undeclared function; make every compiler refuse it
CFLAGS="-O1 -Wall -Wno-unused-function -Werror=implicit-function-declaration -D_GNU_SOURCE -Itest/stub -Imain"
gcc $CFLAGS -o /tmp/psk_test test/psk_test.c && /tmp/psk_test
# ADDED 2026-12-15: solar and geomagnetic, against saved NOAA answers in test/data/solar/
gcc $CFLAGS -o /tmp/solar_test test/solar_test.c -lm && /tmp/solar_test
# ADDED 2026-12-15: NWS alerts, against saved api.weather.gov answers in test/data/nws/
gcc $CFLAGS -o /tmp/alerts_test test/alerts_test.c -lm && /tmp/alerts_test
# ADDED 2026-12-15: sun position, greyline windows, grid squares, against published sunrise/sunset tables
gcc $CFLAGS -o /tmp/grey_test test/grey_test.c -lm && /tmp/grey_test
# ADDED 2026-12-15: settings, including loading the Family Board's version 2 save (in-memory storage stand-in)
gcc -O1 -Wall -Wno-unused-function -D_GNU_SOURCE -Itest/stub_mem -Itest/stub -Imain -o /tmp/settings_test test/settings_test.c && /tmp/settings_test
# ADDED 2026-12-16: night mode hours, wake timing, and the animation putting back every pixel
gcc $CFLAGS -o /tmp/night_test test/night_test.c main/night.c main/grey.c main/sw_theme.c main/afont.c main/gfx.c -lm && /tmp/night_test
