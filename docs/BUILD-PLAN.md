# ShackBoard build plan

Hardware: Waveshare ESP32-S3-Touch-LCD-7B, 1024 x 600. Base firmware carried over from PlaneRadar 0.5.4 /
Family Board 0.6.2: display driver, setup hotspot, web settings page, over-the-air updates with rollback,
Wi-Fi supervisor, daily restart, Open-Meteo weather.

## Rounds

1. **Project skeleton and the band logic** (DONE 2026-12-15)
   - Base firmware files copied in; project renamed; one build, no switches.
   - `main/psk.[ch]`: builds the query (always the 4 character grid), reads the XML as it streams in,
     splits OUT and IN, counts countries from senderDXCC / receiverDXCC, tracks best report each way,
     works out status and the change since the last pull.
   - `test/psk_test.c`: the real element shape, both directions, local chatter ignored, missing reports,
     ranked countries, every chunk split, empty and cut-off answers. Run: `sh test/run_tests.sh`.
2. **Solar and geomagnetic** from NOAA SWPC (DONE 2026-12-15): SFI, SSN, A, K, X-ray, solar wind, Kp
   forecast. NOAA only, no predicted band ratings. `main/solar.[ch]`, `tools/fetch_solar.py`.
3. **Weather** (DONE 2026-12-15): `wx.c` (Open-Meteo) already covered it; NWS alerts are `main/alerts.[ch]`,
   `tools/fetch_nws.py`. The alert drives the header slot.
4. **Greyline** (DONE 2026-12-15): `main/grey.[ch]`, checked against published sunrise/sunset tables.
5. **The screen** (DONE 2026-12-16): `main/feeds.[ch]` fetches on schedule, `main/screen.[ch]` draws the
   approved layout, `main/screen_task.[ch]` puts it on the panel. Settings page has callsign and grid
   (settings version 3). Coordinates rather than ZIP; Fahrenheit only.
6. **Build and flash** (DONE 2026-12-16): ShackBoard 0.1.0 live on the wall. Map dots dropped at Sal's
   request; home grid kept.

## After the rounds (ShackBoard 0.2.0, 2026-12-16)

- **Night mode** (`main/night.[ch]`): 11 PM to 8 AM local, a full-screen world map at 25% brightness with
  the callsign and grid at home and signals skipping around the world in hop arcs (far ends: squares that
  really heard us, then well-known DX places). A touch wakes the board at the daytime brightness for five
  minutes and asks for fresh NWS and NOAA data (PSK still waits its 5 minutes). Preview: `sh test/preview.sh`.
- **No nets** in the ALL CLEAR slot (Sal: not worth keeping a schedule up to date by hand). The slot shows the
  greyline countdown and sunrise/sunset instead.
- **Tidied:** `shack-board-round1/`, the old top-level `tools/` and `docs/` removed (archive in
  `backups/archive-20261216-cleanup.tar.gz`); the real measurement log kept as
  `docs/psk/psk-log-20261215-measurements.csv`.

## Commands

- Tests (no board needed): `sh test/run_tests.sh` (PSK, SOLAR, ALERTS, GREY, SETTINGS, NIGHT).
- Preview the screens as PNGs: `sh test/preview.sh` (writes `test/out/`).
- Build: `~/.platformio/penv/bin/pio run -e waveshare-7b` (`pio` is not on the PATH).
- Flash: `~/.platformio/penv/bin/pio run -e waveshare-7b -t upload --upload-port <your board's port>`.
- The board: settings at http://<board address>, live numbers at http://<board address>/status (tap SETUP to see the address).

## Settled by measurement, not guesswork

- The query needs the FOUR character grid. CM97bg returned 0 spots where CM97 returned 1,510.
- A 15 minute window hit PSK Reporter's cap of about 1,519 spots. The board uses 300 seconds, matching the
  5 minute refresh (their rule: one request every 5 minutes, counting everything from this address).
- One query returns both directions, so the board never needs a second request.
- Countries come from senderDXCC and receiverDXCC.
- Measured 2026-12-15 19:28Z on CM97, 5 minutes: 171 out, 478 in, 654 spots. 17m had 0 out and 56 in with a
  best report of +25, so SkipWatch called it Closed while this board calls it Some paths. That gap is the
  reason the board reads both directions.
