// ShackBoard. See grey.h.  (ADDED: new file, 2026-12-15)
#include "grey.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static const double D = M_PI / 180.0;

static double wrap180(double x) {
  x = fmod(x + 180.0, 360.0);
  if (x < 0) x += 360.0;
  return x - 180.0;
}

// The Astronomical Almanac's low precision formulas for the sun, plus Greenwich sidereal time.
void grey_sun(int64_t t, double *lat, double *lon) {
  double n = (double)t / 86400.0 - 10957.5;                // days since J2000.0 (2000-01-01 12:00 UTC)
  double L = fmod(280.460 + 0.9856474 * n, 360.0);         // mean longitude
  double g = fmod(357.528 + 0.9856003 * n, 360.0) * D;     // mean anomaly
  double lam = (L + 1.915 * sin(g) + 0.020 * sin(2 * g)) * D;   // ecliptic longitude
  double eps = (23.439 - 0.0000004 * n) * D;               // tilt of the earth
  double dec = asin(sin(eps) * sin(lam));
  double ra = atan2(cos(eps) * sin(lam), cos(lam)) / D;    // right ascension, degrees
  double gmst = fmod(280.46061837 + 360.98564736629 * n, 360.0);   // Greenwich sidereal time, degrees
  *lat = dec / D;
  *lon = wrap180(ra - gmst);
}

double grey_elev(int64_t t, double lat, double lon) {
  double slat, slon;
  grey_sun(t, &slat, &slon);
  double s = sin(lat * D) * sin(slat * D) + cos(lat * D) * cos(slat * D) * cos((lon - slon) * D);
  if (s > 1) s = 1;
  if (s < -1) s = -1;
  return asin(s) / D;
}

int64_t grey_cross(int64_t from, int64_t to, double lat, double lon, double level, int dir) {
  const int64_t STEP = 120;   // the sun moves at most half a degree in two minutes
  double prev = grey_elev(from, lat, lon) - level;
  for (int64_t t = from + STEP; t <= to; t += STEP) {
    double cur = grey_elev(t, lat, lon) - level;
    if ((dir > 0 && prev < 0 && cur >= 0) || (dir < 0 && prev > 0 && cur <= 0)) {
      int64_t lo = t - STEP, hi = t;   // halve the gap down to a second
      while (hi - lo > 1) {
        int64_t mid = lo + (hi - lo) / 2;
        double m = grey_elev(mid, lat, lon) - level;
        if ((dir > 0) ? (m < 0) : (m > 0)) lo = mid;
        else hi = mid;
      }
      return hi;
    }
    prev = cur;
  }
  return -1;
}

bool grey_window(int64_t now, double lat, double lon, grey_window_t *w) {
  memset(w, 0, sizeof *w);
  const int64_t BACK = 3 * 3600, AHEAD = 36 * 3600;   // a window is at most a couple of hours outside the poles
  int64_t start = now - BACK;
  // Morning: below the band rising into it, then out the top. Evening: the reverse.
  int64_t dawn_from = grey_cross(start, now + AHEAD, lat, lon, -GREY_BAND, +1);
  int64_t dawn_to = dawn_from >= 0 ? grey_cross(dawn_from, dawn_from + 6 * 3600, lat, lon, GREY_BAND, +1) : -1;
  int64_t dusk_from = grey_cross(start, now + AHEAD, lat, lon, GREY_BAND, -1);
  int64_t dusk_to = dusk_from >= 0 ? grey_cross(dusk_from, dusk_from + 6 * 3600, lat, lon, -GREY_BAND, -1) : -1;
  // If a window ended before now, look for the next one of that kind.
  if (dawn_to >= 0 && dawn_to <= now) {
    dawn_from = grey_cross(dawn_to, now + AHEAD, lat, lon, -GREY_BAND, +1);
    dawn_to = dawn_from >= 0 ? grey_cross(dawn_from, dawn_from + 6 * 3600, lat, lon, GREY_BAND, +1) : -1;
  }
  if (dusk_to >= 0 && dusk_to <= now) {
    dusk_from = grey_cross(dusk_to, now + AHEAD, lat, lon, GREY_BAND, -1);
    dusk_to = dusk_from >= 0 ? grey_cross(dusk_from, dusk_from + 6 * 3600, lat, lon, -GREY_BAND, -1) : -1;
  }
  bool has_dawn = dawn_from >= 0 && dawn_to > now, has_dusk = dusk_from >= 0 && dusk_to > now;
  if (!has_dawn && !has_dusk) return false;
  bool pick_dawn = has_dawn && (!has_dusk || dawn_from < dusk_from);
  w->valid = true;
  w->dawn = pick_dawn;
  w->from = pick_dawn ? dawn_from : dusk_from;
  w->to = pick_dawn ? dawn_to : dusk_to;
  return true;
}

void grey_rise_set(int64_t now, double lat, double lon, int64_t *rise, int64_t *set) {
  *rise = grey_cross(now, now + 36 * 3600, lat, lon, GREY_RISE, +1);
  *set = grey_cross(now, now + 36 * 3600, lat, lon, GREY_RISE, -1);
}

bool grey_grid(const char *loc, double *lat, double *lon) {
  if (!loc) return false;
  size_t n = strlen(loc);
  if (n != 4 && n != 6 && n != 8) return false;
  int A = toupper((unsigned char)loc[0]) - 'A', B = toupper((unsigned char)loc[1]) - 'A';
  if (A < 0 || A > 17 || B < 0 || B > 17 || !isdigit((unsigned char)loc[2]) || !isdigit((unsigned char)loc[3])) return false;
  double lo = -180.0 + A * 20.0 + (loc[2] - '0') * 2.0, la = -90.0 + B * 10.0 + (loc[3] - '0') * 1.0;
  double wlo = 2.0, wla = 1.0;   // size of the square so far
  if (n >= 6) {
    int a = tolower((unsigned char)loc[4]) - 'a', b = tolower((unsigned char)loc[5]) - 'a';
    if (a < 0 || a > 23 || b < 0 || b > 23) return false;
    lo += a * (2.0 / 24);
    la += b * (1.0 / 24);
    wlo = 2.0 / 24;
    wla = 1.0 / 24;
  }
  if (n == 8) {   // extended square, which PSK Reporter sometimes sends
    if (!isdigit((unsigned char)loc[6]) || !isdigit((unsigned char)loc[7])) return false;
    lo += (loc[6] - '0') * (wlo / 10);
    la += (loc[7] - '0') * (wla / 10);
    wlo /= 10;
    wla /= 10;
  }
  *lon = lo + wlo / 2;
  *lat = la + wla / 2;
  return true;
}

// ADDED 2026-12-15
bool grey_locator(double lat, double lon, char *out) {
  if (!(lat >= -90 && lat <= 90 && lon >= -180 && lon <= 180)) return false;
  double x = lon + 180.0, y = lat + 90.0;
  if (x >= 360.0) x = 359.999999;   // the last square, not off the edge
  if (y >= 180.0) y = 179.999999;
  int A = (int)(x / 20), B = (int)(y / 10);
  x -= A * 20; y -= B * 10;
  int c = (int)(x / 2), d = (int)y;
  x -= c * 2; y -= d;
  int e = (int)(x * 12), f = (int)(y * 24);
  out[0] = (char)('A' + A); out[1] = (char)('A' + B);
  out[2] = (char)('0' + c); out[3] = (char)('0' + d);
  out[4] = (char)('a' + e); out[5] = (char)('a' + f);
  out[6] = 0;
  return true;
}

void grey_clock(int64_t t, char *out, size_t cap) {
  time_t tt = (time_t)t;
  struct tm lt;
  localtime_r(&tt, &lt);
  snprintf(out, cap, "%d:%02d %s", lt.tm_hour % 12 ? lt.tm_hour % 12 : 12, lt.tm_min, lt.tm_hour < 12 ? "AM" : "PM");
}
