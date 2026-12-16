// ShackBoard: the sun maths, checked against published tables.  (ADDED: new file, 2026-12-15)
// San Jose, 2026-12-15: sunrise 7:14 AM, sunset 4:51 PM PST (sunrise-sunset.org, timeanddate.com).
// December solstice 2026: 20:50 UTC on the 21st (timeanddate.com).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "../main/grey.c"

#define CK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); return 1; } } while (0)

int main(void) {
  setenv("TZ", "PST8PDT,M3.2.0,M11.1.0", 1);   // the board runs in local time too
  tzset();
  const double LAT = 37.3080, LON = -121.8980;  // Willow Glen
  const int64_t MIDNIGHT = 1797321600;          // 2026-12-15 00:00 PST
  const int64_t AFTERNOON = 1797373320;         // 2026-12-15 14:22 PST
  char s[16], e[16];

  // ---- where the sun is overhead
  double slat, slon;
  grey_sun(1797886200, &slat, &slon);           // the solstice: as far south as it goes
  CK(fabs(slat - -23.44) < 0.02);
  double before_lat, after_lat;
  grey_sun(1797886200 - 3 * 86400, &before_lat, &slon);
  grey_sun(1797886200 + 3 * 86400, &after_lat, &slon);
  CK(before_lat > slat && after_lat > slat);    // and it turns back north either side
  grey_sun(1797364950, &slat, &slon);           // 12:02:30 PST, halfway between sunrise and sunset:
  CK(fabs(slon - LON) < 0.5);                   // the sun is due south of San Jose, so overhead on our longitude
  grey_sun(1797366000 + 12 * 3600, &slat, &slon);
  CK(slon >= -180 && slon <= 180);              // always on the map

  // ---- sunrise and sunset, against the tables
  int64_t rise, set;
  grey_rise_set(MIDNIGHT, LAT, LON, &rise, &set);
  grey_clock(rise, s, sizeof s);
  grey_clock(set, e, sizeof e);
  CK(!strcmp(s, "7:14 AM"));
  CK(!strcmp(e, "4:51 PM"));
  CK(llabs(set - (MIDNIGHT + 16 * 3600 + 51 * 60 + 23)) < 60);   // within a minute of 4:51:23 PM
  CK(fabs(grey_elev(rise, LAT, LON) - GREY_RISE) < 0.01);

  // ---- the greyline window
  grey_window_t w;
  CK(grey_window(MIDNIGHT, LAT, LON, &w) && w.dawn);     // at midnight the next one is the morning
  CK(w.from < rise && rise < w.to);                      // sunrise falls inside it
  CK(w.to - w.from > 50 * 60 && w.to - w.from < 90 * 60);
  grey_clock(w.from, s, sizeof s);
  CK(!strcmp(s, "6:45 AM"));                             // civil twilight begins
  CK(grey_window(AFTERNOON, LAT, LON, &w) && !w.dawn);   // at 2:22 PM, the evening one
  CK(w.from > AFTERNOON && w.from < set && set < w.to);
  CK((w.from - AFTERNOON) / 60 == 108);                  // "Greyline in 108 min"
  int64_t inside = w.from + 600;
  grey_window_t w2;
  CK(grey_window(inside, LAT, LON, &w2) && w2.from == w.from && w2.to == w.to);   // during it: the same one
  CK(grey_window(w.to + 60, LAT, LON, &w2) && w2.dawn && w2.from > w.to);         // just after: tomorrow's dawn
  CK(fabs(grey_elev(w.from, LAT, LON) - GREY_BAND) < 0.01 && fabs(grey_elev(w.to, LAT, LON) + GREY_BAND) < 0.01);

  // ---- the poles: no window, no crash
  CK(!grey_window(MIDNIGHT, 89.5, 0, &w));               // polar night in December
  grey_rise_set(MIDNIGHT, 89.5, 0, &rise, &set);
  CK(rise == -1 && set == -1);

  // ---- grid squares
  double la, lo;
  CK(grey_grid("CM97bg", &la, &lo) && fabs(la - 37.2708) < 0.001 && fabs(lo - -121.875) < 0.001);
  CK(grey_grid("CM97", &la, &lo) && la == 37.5 && lo == -121.0);
  CK(grey_grid("cm97BG", &la, &lo) && fabs(la - 37.2708) < 0.001);      // either case
  CK(grey_grid("PM95", &la, &lo) && la == 35.5 && lo == 139.0);         // Tokyo
  CK(grey_grid("JO40", &la, &lo) && la == 50.5 && lo == 9.0);           // Frankfurt
  CK(grey_grid("CM97bg42", &la, &lo) && fabs(lo - -121.8792) < 0.001);  // extended: 4/10 across bg
  CK(!grey_grid("CM9", &la, &lo) && !grey_grid("ZZ99", &la, &lo) && !grey_grid("CM97zz", &la, &lo));
  CK(!grey_grid(NULL, &la, &lo) && !grey_grid("", &la, &lo));

  // ---- ADDED 2026-12-15: a place to its locator
  char loc[7];
  CK(grey_locator(37.27, -121.875, loc) && !strcmp(loc, "CM97bg"));         // the middle of CM97bg
  CK(grey_locator(LAT, LON, loc) && !strcmp(loc, "CM97bh"));               // Willow Glen centre, one square north
  CK(grey_locator(35.68, 139.69, loc) && !strncmp(loc, "PM95", 4));        // Tokyo
  CK(grey_locator(-33.87, 151.21, loc) && !strncmp(loc, "QF56", 4));       // Sydney
  CK(grey_locator(90, 180, loc) && !strcmp(loc, "RR99xx"));               // the far corner stays on the map
  CK(!grey_locator(91, 0, loc) && !grey_locator(0, 200, loc));
  for (double la = -80; la < 80; la += 7.3)                               // round trip lands back in the square
    for (double lo = -170; lo < 170; lo += 11.1) {
      double la2, lo2;
      CK(grey_locator(la, lo, loc) && grey_grid(loc, &la2, &lo2));
      CK(fabs(la2 - la) <= 1.0 / 48 + 1e-9 && fabs(lo2 - lo) <= 1.0 / 24 + 1e-9);
    }

  puts("GREY TESTS PASSED");
  return 0;
}
