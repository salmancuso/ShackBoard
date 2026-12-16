// ShackBoard: the sun, worked out on the board. No network.  (ADDED: new file, 2026-12-15)
// Feeds sw_worldmap() (the point the sun is overhead) and the greyline lines on the board
// ("Greyline in 35 min", "Greyline 6:45 to 7:45 AM"). Pure logic, tested on a computer.
//
// The greyline here is the same band the map paints: the sun between 6 degrees below and 6 degrees
// above the horizon. Sunrise and sunset use the usual -0.833 degrees (refraction plus the sun's
// radius), so they match published tables.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define GREY_BAND 6.0      // degrees either side of the horizon
#define GREY_RISE -0.833   // sunrise and sunset, as the almanacs define them

// Where the sun is overhead at time t (UTC seconds). Good to about 0.01 degree for decades either side
// of 2000, far finer than a 1024 pixel map can show.
void grey_sun(int64_t t, double *lat, double *lon);

// The sun's height above the horizon at a place, in degrees (geometric, no refraction).
double grey_elev(int64_t t, double lat, double lon);

// The next time after `from` (and before `to`) that the sun crosses `level` degrees, rising (dir +1)
// or setting (dir -1). To the second. Returns -1 if it does not happen (polar day or night).
int64_t grey_cross(int64_t from, int64_t to, double lat, double lon, double level, int dir);

typedef struct {
  bool valid;
  bool dawn;            // true for the morning greyline, false for the evening one
  int64_t from, to;     // UTC seconds
} grey_window_t;

// The greyline window at a place that is on now, or else the next one (looks ahead 36 hours).
bool grey_window(int64_t now, double lat, double lon, grey_window_t *w);

// Next sunrise and next sunset after `now`. Either may be -1 near the poles.
void grey_rise_set(int64_t now, double lat, double lon, int64_t *rise, int64_t *set);

// Maidenhead locator, 4 or 6 characters ("CM97", "CM97bg"), to the middle of that square.
// Returns false if it is not a locator. This places PSK Reporter's spots on the map.
bool grey_grid(const char *loc, double *lat, double *lon);

// ADDED 2026-12-15: the other way, a place to its 6 character locator ("CM97bg"). out needs 7 bytes.
// Returns false for a place off the map.
bool grey_locator(double lat, double lon, char *out);

// Local clock time for the screen, in the TZ the board runs in: "7:21 AM".
void grey_clock(int64_t t, char *out, size_t cap);
