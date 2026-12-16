// ShackBoard. See solar.h.  (ADDED: new file, 2026-12-15)
#include "solar.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>

// ---------------------------------------------------------------- time
// Days since 1970-01-01 for a civil date (Howard Hinnant's method). Avoids timegm, which newlib lacks.
static int64_t days_from_civil(int y, int m, int d) {
  y -= m <= 2;
  int64_t era = (y >= 0 ? y : y - 399) / 400;
  int64_t yoe = y - era * 400;
  int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}

int64_t solar_time(const char *iso) {
  int y, mo, d, h, mi, s;
  if (!iso || sscanf(iso, "%4d-%2d-%2dT%2d:%2d:%2d", &y, &mo, &d, &h, &mi, &s) != 6) return -1;
  if (mo < 1 || mo > 12 || d < 1 || d > 31 || h > 23 || mi > 59 || s > 60) return -1;
  return days_from_civil(y, mo, d) * 86400 + h * 3600 + mi * 60 + s;
}

// ---------------------------------------------------------------- screen helpers
void solar_xray_class(float flux, char *out, size_t cap) {
  static const char L[] = "ABCMX";
  if (!(flux > 0)) { snprintf(out, cap, "--"); return; }
  int i = (int)floor(log10(flux)) + 8;      // 1e-8 is A, 1e-7 is B ... 1e-4 is X
  if (i < 0) i = 0;
  if (i > 4) i = 4;
  double m = flux / pow(10.0, i - 8);
  if (i < 4 && m >= 9.95) { i++; m /= 10.0; }   // 9.96 rounds up to the next letter, not "B10.0"
  if (i == 4 && m >= 9.95) snprintf(out, cap, "X%.0f", m);
  else snprintf(out, cap, "%c%.1f", L[i], m);
}

const char *solar_kp_word(float kp) {
  static const char *storm[] = {"storm G1", "storm G2", "storm G3", "storm G4", "storm G5"};
  int k = (int)(kp + 0.5f);   // 2.67 is NOAA's "3-", so it counts as 3
  if (k <= 2) return "quiet";
  if (k == 3) return "unsettled";
  if (k == 4) return "active";
  if (k > 9) k = 9;
  return storm[k - 5];
}

// ---------------------------------------------------------------- one flat JSON record
// The NOAA feeds are arrays of flat objects: no nesting, no braces inside strings.
static const char *after_key(const char *rec, const char *key) {
  char needle[40];
  int n = snprintf(needle, sizeof needle, "\"%s\":", key);
  const char *p = strstr(rec, needle);
  if (!p) return NULL;
  p += n;
  while (*p == ' ') p++;
  return p;
}

static bool jnum(const char *rec, const char *key, double *out) {
  const char *p = after_key(rec, key);
  if (!p || *p == 'n') return false;   // null
  char *e;
  double v = strtod(p, &e);
  if (e == p) return false;
  *out = v;
  return true;
}

static bool jstr(const char *rec, const char *key, char *out, size_t cap) {
  const char *p = after_key(rec, key);
  if (!p || *p != '"') return false;
  p++;
  const char *e = strchr(p, '"');
  if (!e) return false;
  size_t len = (size_t)(e - p);
  if (len >= cap) len = cap - 1;
  memcpy(out, p, len);
  out[len] = 0;
  return true;
}

static bool jtrue(const char *rec, const char *key) {
  const char *p = after_key(rec, key);
  return p && !strncmp(p, "true", 4);
}

static void record(solar_reader_t *r, const char *rec) {
  solar_t *s = r->s;
  double v;
  char buf[32];
  switch (r->kind) {
    case SOLAR_SFI:
      if (jnum(rec, "flux", &v)) { s->sfi = (int)lround(v); s->has_sfi = true; r->done = true; }
      break;
    case SOLAR_KP: {
      if (!jnum(rec, "kp", &v)) break;
      char obs[16] = "";
      jstr(rec, "observed", obs, sizeof obs);
      if (strcmp(obs, "predicted")) { s->kp_now = (float)v; s->has_kp = true; }   // observed or estimated
      int64_t t = jstr(rec, "time_tag", buf, sizeof buf) ? solar_time(buf) : -1;
      if (t >= 0 && t + 3 * 3600 > r->now && s->kp_next_n < SOLAR_KP_NEXT) {   // this slot or later
        s->kp_next[s->kp_next_n++] = (float)v;
        if (v > s->kp_next_max) s->kp_next_max = (float)v;
      }
      break;
    }
    case SOLAR_XRAY:   // oldest first, so the last long-wave reading wins
      if (jstr(rec, "energy", buf, sizeof buf) && !strcmp(buf, "0.1-0.8nm") && jnum(rec, "flux", &v) && v > 0) {
        s->xray_flux = (float)v;
        s->has_xray = true;
      }
      break;
    case SOLAR_WIND:   // newest first, several spacecraft interleaved: the first active one is the answer
      if (jtrue(rec, "active") && jnum(rec, "proton_speed", &v)) {
        s->wind_speed = (float)v;
        s->wind_density = jnum(rec, "proton_density", &v) ? (float)v : 0;
        s->wind_time = jstr(rec, "time_tag", buf, sizeof buf) ? solar_time(buf) : -1;
        s->has_wind = true;
        r->done = true;
      }
      break;
    case SOLAR_MAG:
      if (jtrue(rec, "active") && jnum(rec, "bz_gsm", &v)) {
        s->bz = (float)v;
        s->bt = jnum(rec, "bt", &v) ? (float)v : 0;
        s->has_mag = true;
        r->done = true;
      }
      break;
  }
}

// ---------------------------------------------------------------- streaming
void solar_begin(solar_reader_t *r, solar_feed_t kind, solar_t *s, int64_t now) {
  memset(r, 0, sizeof *r);
  r->kind = kind;
  r->s = s;
  r->now = now;
  switch (kind) {   // clear only what this feed owns
    case SOLAR_SFI:  s->has_sfi = false; s->sfi = 0; break;
    case SOLAR_KP:   s->has_kp = false; s->kp_now = 0; s->kp_next_n = 0; s->kp_next_max = 0;
                     memset(s->kp_next, 0, sizeof s->kp_next); break;
    case SOLAR_XRAY: s->has_xray = false; s->xray_flux = 0; s->xray_class[0] = 0; break;
    case SOLAR_WIND: s->has_wind = false; s->wind_speed = s->wind_density = 0; s->wind_time = -1; break;
    case SOLAR_MAG:  s->has_mag = false; s->bt = s->bz = 0; break;
  }
}

// Pull out every {...} as it streams past. A part-finished record is carried into the next piece.
bool solar_feed(solar_reader_t *r, const char *chunk, size_t len) {
  while (len && !r->done) {
    size_t room = sizeof r->tail - 1 - r->tail_len;
    size_t take = len < room ? len : room;
    memcpy(r->tail + r->tail_len, chunk, take);
    r->tail_len += take;
    r->tail[r->tail_len] = 0;
    chunk += take;
    len -= take;
    while (!r->done) {
      char *start = strchr(r->tail, '{');
      if (!start) { r->tail_len = 0; r->tail[0] = 0; break; }   // between records: nothing worth keeping
      char *end = strchr(start, '}');
      if (!end) {
        size_t keep = r->tail_len - (size_t)(start - r->tail);
        memmove(r->tail, start, keep);
        r->tail_len = keep;
        r->tail[keep] = 0;
        if (keep >= sizeof r->tail - 1) { r->tail_len = 0; r->tail[0] = 0; }   // absurdly long: drop it
        break;
      }
      *end = 0;
      record(r, start);
      size_t used = (size_t)(end + 1 - r->tail);
      memmove(r->tail, r->tail + used, r->tail_len - used);
      r->tail_len -= used;
      r->tail[r->tail_len] = 0;
    }
  }
  return r->done;
}

bool solar_end(solar_reader_t *r) {
  solar_t *s = r->s;
  switch (r->kind) {
    case SOLAR_SFI:  return s->has_sfi;
    case SOLAR_KP:   return s->has_kp || s->kp_next_n > 0;
    case SOLAR_XRAY:
      if (s->has_xray) solar_xray_class(s->xray_flux, s->xray_class, sizeof s->xray_class);
      return s->has_xray;
    case SOLAR_WIND: return s->has_wind;
    case SOLAR_MAG:  return s->has_mag;
  }
  return false;
}

// ---------------------------------------------------------------- the daily text files
// Data lines start with the year; comment lines start with ':' or '#'.
static bool data_line(const char *p) { return isdigit((unsigned char)p[0]) && isdigit((unsigned char)p[3]); }

// daily-solar-indices.txt:  yyyy mm dd  SFI  SSN  area  new  ...   The last line is yesterday.
bool solar_parse_ssn(const char *txt, solar_t *s) {
  s->has_ssn = false;
  for (const char *p = txt; p && *p; ) {
    int y, m, d, sfi, ssn;
    if (data_line(p) && sscanf(p, "%d %d %d %d %d", &y, &m, &d, &sfi, &ssn) == 5 && ssn >= 0) {
      s->ssn = ssn;
      s->has_ssn = true;
    }
    p = strchr(p, '\n');
    if (p) p++;
  }
  return s->has_ssn;
}

// daily-geomagnetic-indices.txt: date, then Fredericksburg A + 8 K, College A + 8 K, Planetary A + 8 Kp.
// Read from the right: the last eight fields are the Kp values (they have a decimal point) and the
// one before them is planetary A. Missing values are -1, and NOAA's fixed-width columns sometimes glue
// them on ("2 1-1"), which shifts the left-hand fields but not the right-hand ones.
static int planetary_a(const char *line, size_t len) {
  char buf[200];
  if (len >= sizeof buf) len = sizeof buf - 1;
  memcpy(buf, line, len);
  buf[len] = 0;
  char *tok[48];
  int n = 0;
  for (char *t = strtok(buf, " \t\r"); t && n < 48; t = strtok(NULL, " \t\r")) tok[n++] = t;
  if (n < 12) return -1000;
  for (int i = n - 8; i < n; i++)
    if (!strchr(tok[i], '.')) return -1000;
  if (strchr(tok[n - 9], '.')) return -1000;
  return (int)strtol(tok[n - 9], NULL, 10);
}

bool solar_parse_a(const char *txt, solar_t *s) {
  int last = -1000, prev = -1000;
  for (const char *p = txt; p && *p; ) {
    const char *e = strchr(p, '\n');
    size_t len = e ? (size_t)(e - p) : strlen(p);
    if (data_line(p)) {
      int a = planetary_a(p, len);
      if (a > -1000) { prev = last; last = a; }
    }
    p = e ? e + 1 : NULL;
  }
  int a = last >= 0 ? last : prev;   // today's line can still be -1 early in the UTC day
  s->has_a = a >= 0;
  s->a_index = s->has_a ? a : 0;
  return s->has_a;
}
