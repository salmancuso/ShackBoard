# ShackBoard

A wall display for the ham shack that answers one question from across the room: which HF bands are open right
now, and is it worth getting on the air?

![ShackBoard showing the band table, solar conditions, weather and the greyline](docs/images/board.png)

ShackBoard runs on a Waveshare ESP32-S3 7" touch display. It reads PSK Reporter for your grid square every five
minutes and shows, band by band, who heard you and who you heard. Around that it puts the solar and geomagnetic
numbers from NOAA, your local weather and NWS alerts, and a greyline map worked out on the board itself.

No radio settings, no accounts, no API keys. Plug it in, tell it your callsign and where you are, hang it on the
wall.

## What it shows

- **Band table, 160m to 2m.** OUT is how many stations elsewhere heard your grid; IN is how many stations in your
  grid heard somewhere else. One PSK Reporter request returns both directions. Status reads OPEN at 10 or more
  OUT, SOME at 3 to 9 OUT (or 10 or more IN), CLOSED below that. PATHS shows who heard you, as prefixes
  (JA, VK, VE), and BEST is the best report each way. SINCE LAST shows whether a band is building or fading.
- **Best now** across the top: the three busiest open bands, who they reach, the biggest risers, and spot counts.
- **Solar and geomagnetic** from NOAA SWPC: SFI, sunspot number, A, K, X-ray class, solar wind, Bz, and the Kp
  forecast for the next 24 hours.
- **Weather** from Open-Meteo: now, today's high and low, and three days out.
- **NWS alerts** in the header. With nothing active it shows ALL CLEAR, the next greyline and your sun times.
- **Greyline map** with night shading and your grid square, plus the dawn or dusk window at home.
- **Status bar**: when each source last updated, uptime, and the board's address. Tap SETUP to see the settings
  address on screen.

![An NWS alert in the header slot](docs/images/board-alert.png)

### Night mode

From 11 PM to 8 AM local time the board dims to 25% and switches to a full-screen world map: your callsign and grid
at home, and signals skipping around the world in hops. Some of the far ends are squares that really heard you
in the latest pull. Touch the screen and the full board comes back at full brightness for five minutes, with fresh NOAA and
NWS numbers; each touch adds another five.

![Night mode: a full-screen map with signals hopping between continents](docs/images/night.png)

## Hardware

| Part | Notes |
|---|---|
| **Waveshare ESP32-S3-Touch-LCD-7B** | 7", 1024 x 600, capacitive touch, 16 MB flash, 8 MB PSRAM. The 1024 x 600 "7B" model, not the 800 x 480 one. [Amazon listing](https://www.amazon.com/dp/B0FDQXKFJ5) |
| **USB-C cable** | A data cable, for the first install and for power. |
| **Stand** | 3D printed: [Stand for ESP32-S3-Touch-LCD-7 on MakerWorld](https://makerworld.com/en/models/3034679-stand-for-esp32-s3-touch-lcd-7-for-plane-radar). It fits this board as is. |

<!-- TODO (Sal): add a photo of the board on the wall as docs/images/on-the-wall.jpg and show it here. -->

## Install

### The easy way: from your browser

Open the **[ShackBoard web installer](https://salmancuso.github.io/ShackBoard/)** in Chrome or Edge on a
computer, plug the board in with a USB-C data cable, and press **Install**. Let it erase the board the first time.
(Safari and Firefox cannot talk to USB devices, so the button will not appear there.)

### First start

1. The screen shows a Wi-Fi network name like `ShackBoard-1A2B`. Join it from your phone.
2. Your phone should open the settings page on its own; if not, browse to `http://172.30.0.1`.
3. Fill in:
   - **Callsign.** Shown in the header, and sent with every request so PSK Reporter and NWS know who is asking.
   - **Grid.** 4 or 6 characters. Leave it blank and the board works it out from your location.
   - **Wi-Fi** name and password.
   - **Latitude and longitude.** Right-click your house in Google Maps to copy them. Used for weather, alerts and
     the greyline.
   - **Place name** for the header, the **time zone**, and **brightness**.
4. Save. The board restarts, joins your Wi-Fi, and starts filling in. The first PSK Reporter pull lands within
   a minute; SINCE LAST and the activity trace fill in over the next pulls.

You can change any of it later: tap **SETUP** on the screen to see the board's address, and open it in a browser.

### Updating

Each [release](../../releases) has a `ShackBoard-x.y.z-update.bin`. Upload it under **Firmware update** on the
board's settings page. A new firmware is on probation for its first minute: if it crashes, the board goes back to
the previous one on its own. You can also update from the web installer and skip the erase to keep your settings.

## Good manners with the data sources

ShackBoard only uses free, open sources, and it tries to be a good guest:

- **[PSK Reporter](https://pskreporter.info/)**: one request every five minutes, never more, failures included.
  The query uses the 4-character grid (asking for 6 returns almost nothing) and a 5-minute window.
- **[NOAA SWPC](https://www.swpc.noaa.gov/)**: every 15 minutes, plus the daily files every 3 hours. The two
  real-time solar wind feeds are megabytes long; the board reads the first record and hangs up.
- **[NWS](https://www.weather.gov/documentation/services-web-api)**: every 5 minutes. US locations only.
- **[Open-Meteo](https://open-meteo.com/)**: every 10 minutes. Weather data by Open-Meteo.com (CC BY 4.0).

Every request carries `ShackBoard/<version> (<your callsign>)` as its User-Agent, which is what these services
ask for.

## Limits worth knowing

- NWS alerts only cover the United States. Elsewhere the header slot stays at "NWS: WAITING".
- Fahrenheit and mph only, for now.
- The time zone is a POSIX string (the settings page offers the common ones).
- Built for the 1024 x 600 Waveshare 7B. Other boards would need their own display driver.

## Building from source

You need [PlatformIO](https://platformio.org/) (the VS Code extension is the easy route).

```sh
pio run -e waveshare-7b                                   # build
pio run -e waveshare-7b -t upload --upload-port <port>    # flash over USB
sh test/run_tests.sh                                      # the tests: no board needed
sh test/preview.sh                                        # render the screens to test/out/*.png
```

If `pio` is not on your PATH, the VS Code extension keeps it at `~/.platformio/penv/bin/pio`.

The tests run the band, solar, alert, sun, settings and night-mode logic on your computer against real answers
saved from each source (`test/data/`). The preview draws the actual screen code into PNGs, so a layout change can
be judged before anything is flashed.

`tools/` has small Python scripts that fetch fresh samples from each source. Pass your callsign with `--call`.

### Layout

| Path | What it is |
|---|---|
| `main/psk.c` | PSK Reporter: reads the answer as it streams in, both directions, per band |
| `main/solar.c` | NOAA feeds |
| `main/alerts.c` | NWS alerts: picks the one alert the header shows |
| `main/grey.c` | The sun: where it is overhead, greyline windows, sunrise and sunset, grid squares |
| `main/feeds.c` | The background task that fetches everything on schedule |
| `main/screen.c` | Draws the screen from the latest data |
| `main/night.c` | Night mode |
| `main/screen_task.c` | Puts it on the panel, handles touch, night and brightness |
| `main/net.c` | Wi-Fi, the setup hotspot, the settings page, over-the-air updates |
| `site/`, `.github/workflows/` | The web installer, built and published on each release |

### For maintainers: making a release

1. Bump `SHACKBOARD_VERSION` in `main/version.h`.
2. `git tag v0.2.0 && git push --tags`. The workflow tests, builds, attaches the update `.bin` to a Release, and
   publishes the web installer.
3. One-time GitHub setup: **Settings > Pages > Source: GitHub Actions**, and under **Settings > Environments >
   github-pages**, allow tags matching `v*` to deploy.

## Credits and licenses

ShackBoard is MIT licensed (see `LICENSE`). It stands on other people's good work:

- Fonts: [Roboto Condensed](https://fonts.google.com/specimen/Roboto+Condensed),
  [JetBrains Mono](https://www.jetbrains.com/lp/mono/) and
  [Barlow Condensed](https://fonts.google.com/specimen/Barlow+Condensed), all under the SIL Open Font License 1.1.
- Coastlines: [Natural Earth](https://www.naturalearthdata.com/), public domain.
- PNG decoding: [pngle](https://github.com/kikuchan/pngle), MIT (`components/pngle/LICENSE`).
- Browser installer: [ESP Web Tools](https://github.com/esphome/esp-web-tools), Apache 2.0.
- Data: PSK Reporter, NOAA SWPC, the National Weather Service, and Open-Meteo (CC BY 4.0).
- The stand: its designer on MakerWorld (linked above).

The band logic grew out of SkipWatch, an iPhone app of mine, and the board firmware out of two earlier projects on
the same display, a flight radar and a family calendar.

If it does something wonky on your bench, open an issue and keep me honest. 73,
Sal Mancuso, W6SAL
