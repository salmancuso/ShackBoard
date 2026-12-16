#!/bin/sh
# ShackBoard: render the screen from saved answers into test/out/*.png. No board needed.  (ADDED 2026-12-15)
# Usage, from shack-board-fw:  sh test/preview.sh      (PNGs need Pillow: pip install pillow)
set -e
cd "$(dirname "$0")/.."
mkdir -p test/out
gcc -O1 -Wall -Wno-unused-function -D_GNU_SOURCE -Itest/stub -Imain -o /tmp/screen_preview \
  test/screen_preview.c main/screen.c main/sw_theme.c main/afont.c main/gfx.c \
  main/psk.c main/solar.c main/alerts.c main/grey.c -lm
/tmp/screen_preview
python3 test/raw2png.py test/out/screen_alert.raw test/out/screen_clear.raw test/out/screen_setup.raw
# ADDED 2026-12-16: night mode, one frame at 11:40 PM
gcc -O1 -Wall -Wno-unused-function -D_GNU_SOURCE -Itest/stub -Imain -o /tmp/night_preview \
  test/night_preview.c main/night.c main/grey.c main/psk.c main/sw_theme.c main/afont.c main/gfx.c -lm
/tmp/night_preview
python3 test/raw2png.py test/out/night.raw
