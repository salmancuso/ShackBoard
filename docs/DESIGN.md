# Shack board: design notes

A wall display for W6SAL that answers one question from across the room: which bands are open, and is it worth
getting on the air. Waveshare ESP32-S3-Touch-LCD-7B, 1024 x 600. Built on the PlaneRadar firmware foundation
(display driver, setup hotspot, web settings page, over-the-air updates with rollback, Wi-Fi supervisor, daily restart).

## Decided

- **One screen.** No tabs to cycle, no scroll button. A small SETUP chip bottom right is the only other page.
  Paths and Sky were mocked and dropped: Sal wants a glance, not a tool to explore.
- **Look:** dark console, Roboto Condensed for text, JetBrains Mono for anything that must line up. No scenery.
- **Header:** callsign, grid and town; a slot that shows the live NWS alert, or "ALL CLEAR" with what is coming
  next when there is none; a large local clock with UTC beside it; and a 12-hour activity trace showing whether
  the day is building or fading.
- **Strip:** best three bands as chips, which bands are rising with their numbers, and the spot counts.
- **Band table:** all twelve bands, 160m to 2m. OUT is stations that heard CM97bg, IN is stations we heard.
  The bar is combined activity with OUT weighted double, since being heard proves the path in the useful direction.
  Status uses SkipWatch's thresholds: Open at 10 or more, Some paths at 3 to 9, Closed below that.
  SINCE LAST shows the change against the previous pull, with a rising or falling arrow.
- **Right rail:** solar and geomagnetic with a Kp forecast; weather now plus three days; greyline with a world map
  (Natural Earth 110m coastlines, 8.7 KB embedded), night shading, the terminator drawn bright, and dots where
  our signal is landing.
- **Status bar:** when each source last updated, uptime, and the board's address.
- **No radio settings anywhere.** The board shows the whole picture rather than what one rig could work.
- **No POTA.** Its feed says who is transmitting, not who is hearing, so it adds nothing to the band picture.

## Settings

Web page at the board's address is the main route: callsign, grid (4 or 6 characters), weather location as a ZIP
or coordinates, time zone, units, brightness, night dim, refresh. On the device itself, taps only.

## PSK Reporter

One request every 5 minutes, counting everything from this address. One query returns BOTH directions, so the
board never needs a second request:

    https://retrieve.pskreporter.info/query?callsign=CM97&modify=grid&flowStartSeconds=-300&rronly=1

**The query must use the FOUR character grid.** Asking for CM97bg returned 0 spots on 2026-12-15 while CM97
returned 1,510, because only a fraction of stations report a six character locator. Settings may hold six
characters for display; the query truncates to four.

Each `<receptionReport>` carries senderCallsign, receiverCallsign, senderLocator, receiverLocator, frequency (Hz),
flowStartSeconds, mode and sNR (sometimes missing). Split them by locator against the configured grid:

- **OUT**: senderLocator is in our grid, receiverLocator is not. Somebody out there heard our grid.
- **IN**: receiverLocator is in our grid, senderLocator is not. Somebody in our grid heard the world.
- Both ends inside the grid is local chatter and counts for neither.

Matching uses the first 4 characters, so a 6-character grid in settings still catches the whole square.
An answer near 1,519 spots means it was cut off. A 15 minute window on CM97 hit the cap, so the board uses a
**300 second window**, which matches the 5 minute refresh.

Country names come from `senderDXCC` and `receiverDXCC` ("United States", "Japan"), which is how SkipWatch words
the Now list. `senderRegion` even gives the county, which may be worth using later for nearby activity.

**Measured on 2026-12-15 18:35Z, CM97, 15 minutes:** 292 out, 1,216 in. 17m had 0 out but 146 in, so SkipWatch
called it Closed while the board calls it Some paths. That is the case this design exists for.

## Open before building

- **The big assumption:** OUT depends on other hams in CM97 being on the air. Needs a probe against PSK Reporter
  to see what a grid actually returns across a day, and whether OUT is too sparse to be useful on its own.
- Real net names and times for the "what is coming" slot.
- Data sources: PSK Reporter (one request per 5 minutes, total), NOAA SWPC, NWS. All free, no accounts.
