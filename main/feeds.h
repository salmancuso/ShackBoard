// ShackBoard: the background task that fetches everything the screen shows.  (ADDED: new file, 2026-12-15)
//
//   PSK Reporter   every 5 minutes, exactly (their rule: one request per 5 minutes per address, failures too)
//   NWS alerts     every 5 minutes
//   NOAA SWPC      every 15 minutes: SFI, Kp and forecast, X-ray, solar wind, Bt/Bz
//                  every 3 hours: SSN and the A index (daily files)
//   Sun            worked out here: where it is overhead every minute, the greyline window every 10 minutes
//
// Weather stays in wx.c, as before. Each source keeps its last good answer if a fetch fails.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "alerts.h"
#include "grey.h"
#include "psk.h"
#include "solar.h"

typedef struct {
  char grid[7];             // the locator the PSK query used ("CM97bg"; the query sends CM97)

  bool psk_ok;              // at least one good pull
  psk_result_t psk;         // band table, spots, squares that heard us (psk.when = time of the pull)
  int psk_last;             // result of the last attempt: bytes, or <0 for an HTTP or network error

  solar_t solar;            // each field has its own has_* flag; solar.when = last 15 minute pull
  int64_t solar_daily_when; // last pull of the daily SSN and A files
  int solar_last_fail;      // how many of the last pull's feeds failed (0 is all good)

  bool alerts_ok;
  alerts_t alerts;          // alerts.n == 0 is ALL CLEAR; alerts.when = time of the pull
  int alerts_last;

  double sun_lat, sun_lon;  // where the sun is overhead, for the map
  int64_t sun_when;
  grey_window_t grey;       // the greyline at home: on now, or next
  int64_t rise, set;        // next sunrise and sunset at home
  int64_t grey_when;
} feeds_t;                  // about 6 KB: keep copies in a static or on the heap, never on a task stack

void feeds_start(void);

// Copies the latest into *out if anything changed since *seq. Returns true on a copy.
bool feeds_get(feeds_t *out, uint32_t *seq);

// ADDED 2026-12-16: ask for NWS and NOAA now (night mode calls this when a touch wakes the board).
// PSK Reporter is not hurried: its next pull still waits for the full 5 minutes since the last one.
void feeds_refresh(void);

// A JSON fragment for /status, ending with the closing brace of the whole object.
int feeds_status_json(char *out, size_t cap);
