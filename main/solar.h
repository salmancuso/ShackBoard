// ShackBoard: solar and geomagnetic conditions from NOAA SWPC.  (ADDED: new file, 2026-12-15)
// Pure logic, tested on a computer against saved NOAA answers (test/data/solar/). No network here.
//
// Where each number comes from (all services.swpc.noaa.gov):
//   SFI         products/summary/10cm-flux.json                   46 B, every pull
//   Kp now/next products/noaa-planetary-k-index-forecast.json     7 KB, every pull
//   X-ray class json/goes/primary/xrays-6-hour.json               163 KB, oldest first: read to the end
//   Solar wind  json/rtsw/rtsw_wind_1m.json                       3 MB, newest first: first active record, then stop
//   Bt, Bz      json/rtsw/rtsw_mag_1m.json                        1.7 MB, same
//   SSN         text/daily-solar-indices.txt                      3 KB, once a day
//   A index     text/daily-geomagnetic-indices.txt                4 KB, once a day
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SOLAR_KP_NEXT 8   // the next 24 hours in 3 hour steps: the eight bars on the board

typedef struct {
  bool has_sfi;   int sfi;           // 10.7 cm flux
  bool has_ssn;   int ssn;           // sunspot number, yesterday (NOAA posts it once a day)
  bool has_a;     int a_index;       // planetary A, today's running value or yesterday's
  bool has_kp;    float kp_now;      // latest observed or estimated planetary Kp
  int kp_next_n;  float kp_next[SOLAR_KP_NEXT];   // starting with the 3 hour slot we are in now
  float kp_next_max;
  bool has_xray;  float xray_flux;   // W/m2, GOES 0.1-0.8 nm, latest
  char xray_class[8];                // "B3.1", "M2.4", "X12"
  bool has_wind;  float wind_speed, wind_density;   // km/s, protons per cm3
  int64_t wind_time;                 // time of that reading (UTC seconds), to spot a stale feed
  bool has_mag;   float bt, bz;      // nT; bz is GSM. Southward (negative) Bz is what stirs things up
  int64_t when;                      // time(NULL) of the last pull, set by the caller
} solar_t;

// "2026-12-15T22:05:00" or with a trailing Z, read as UTC. Returns -1 if it is not that shape.
int64_t solar_time(const char *iso);

// Reading the JSON feeds. Call solar_begin, feed the answer (in pieces is fine, as it arrives),
// then solar_end. Each feed only touches its own fields in *s; solar_begin clears just those.
// solar_feed returns true once it has what it needs, so the caller may hang up early
// (the two real-time solar wind feeds are megabytes long and the answer is the first record).
typedef enum { SOLAR_SFI, SOLAR_KP, SOLAR_XRAY, SOLAR_WIND, SOLAR_MAG } solar_feed_t;

typedef struct {
  solar_feed_t kind;
  solar_t *s;
  int64_t now;          // for the Kp forecast: which slot we are in
  bool done;
  char tail[1024];      // one part-finished record (largest seen: 744 bytes in rtsw_wind_1m)
  size_t tail_len;
} solar_reader_t;       // about 1 KB: keep it on the heap or in a static, not on a small task stack

void solar_begin(solar_reader_t *r, solar_feed_t kind, solar_t *s, int64_t now);
bool solar_feed(solar_reader_t *r, const char *chunk, size_t len);
bool solar_end(solar_reader_t *r);     // true if this feed produced its numbers

// The two daily text files, read whole (they are small).
bool solar_parse_ssn(const char *txt, solar_t *s);   // daily-solar-indices.txt
bool solar_parse_a(const char *txt, solar_t *s);     // daily-geomagnetic-indices.txt

// Helpers for the screen.
void solar_xray_class(float flux, char *out, size_t cap);   // 3.1e-7 -> "B3.1"
const char *solar_kp_word(float kp);   // NOAA's words: quiet, unsettled, active, storm G1..G5
