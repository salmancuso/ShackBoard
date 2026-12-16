// ShackBoard. See alerts.h.  (ADDED: new file, 2026-12-15)
#include "alerts.h"
#include "solar.h"   // solar_time: the date arithmetic, without timegm
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

int alerts_build_url(char *out, size_t cap, float lat, float lon) {
  if (lat < -90 || lat > 90 || lon < -180 || lon > 180 || (lat == 0 && lon == 0)) return 0;
  return snprintf(out, cap, "https://api.weather.gov/alerts/active?point=%.4f,%.4f", lat, lon);
}

int64_t alerts_time(const char *iso) {
  int64_t t = solar_time(iso);
  if (t < 0) return -1;
  const char *p = iso + 19;              // after "YYYY-MM-DDTHH:MM:SS"
  if (*p == '.') while (*++p >= '0' && *p <= '9') {}   // fractional seconds, if any
  if (*p == 'Z' || *p == 0 || *p == '"') return t;
  int hh, mm;
  if ((*p == '+' || *p == '-') && sscanf(p + 1, "%2d:%2d", &hh, &mm) == 2)
    return *p == '-' ? t + (hh * 3600 + mm * 60) : t - (hh * 3600 + mm * 60);
  return -1;
}

bool alerts_in_effect(const alert_t *a, int64_t now) {
  return (a->onset < 0 || a->onset <= now) && (a->ends < 0 || now < a->ends);
}

// ---------------------------------------------------------------- one string value
// Within one alert's slice of the answer. A key always starts with an unescaped quote, so text inside
// descriptions (where quotes are \") can never be mistaken for a key.
static const char *find_key(const char *from, const char *to, const char *key) {
  char needle[32];
  int n = snprintf(needle, sizeof needle, "\"%s\":", key);
  const char *p = strstr(from, needle);
  if (!p || p >= to) return NULL;
  p += n;
  while (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t') p++;
  return p;
}

// Copy a JSON string, undoing the escapes. \uXXXX becomes the character for plain ASCII, '?' otherwise
// (the board's fonts are ASCII). Returns false for null or a missing key.
static bool get_str(const char *from, const char *to, const char *key, char *out, size_t cap) {
  out[0] = 0;
  const char *p = find_key(from, to, key);
  if (!p || *p != '"') return false;
  p++;
  size_t n = 0;
  while (*p && *p != '"') {
    char c = *p++;
    if (c == '\\' && *p) {
      char e = *p++;
      switch (e) {
        case 'n': case 'r': case 't': c = ' '; break;
        case 'u': {
          unsigned v = 0;
          int k = 0;
          for (; k < 4 && p[k]; k++) {
            char h = p[k];
            v = v * 16 + (unsigned)(h >= 'a' ? h - 'a' + 10 : h >= 'A' ? h - 'A' + 10 : h - '0');
          }
          p += k;
          c = (v >= 0x20 && v < 0x7f) ? (char)v : '?';
          break;
        }
        default: c = e;   // \" \\ \/
      }
    }
    if (n + 1 < cap) out[n++] = c;
  }
  out[n] = 0;
  return true;
}

static int rank_of(const char *s, const char *const *names, int count) {
  for (int i = 0; i < count; i++)
    if (!strcmp(s, names[i])) return i;
  return 0;
}

// ---------------------------------------------------------------- ordering
static bool before(const alert_t *x, const alert_t *y, int64_t now) {   // x is more important than y
  if (x->severity != y->severity) return x->severity > y->severity;
  bool ex = alerts_in_effect(x, now), ey = alerts_in_effect(y, now);
  if (ex != ey) return ex;
  if (x->urgency != y->urgency) return x->urgency > y->urgency;
  return x->onset < y->onset;
}

static void keep(alerts_t *out, const alert_t *a, int64_t now) {
  for (int i = 0; i < out->n; i++) {   // one per event name: tonight's and tomorrow's advisory are one line
    if (!strcmp(out->a[i].event, a->event)) {
      if (before(a, &out->a[i], now)) out->a[i] = *a;
      goto sort;
    }
  }
  if (out->n < ALERTS_MAX) out->a[out->n++] = *a;
  else if (before(a, &out->a[ALERTS_MAX - 1], now)) out->a[ALERTS_MAX - 1] = *a;
  else return;
sort:
  for (int i = 1; i < out->n; i++)
    for (int j = i; j > 0 && before(&out->a[j], &out->a[j - 1], now); j--) {
      alert_t t = out->a[j]; out->a[j] = out->a[j - 1]; out->a[j - 1] = t;
    }
}

// ---------------------------------------------------------------- the answer
bool alerts_parse(const char *json, int64_t now, alerts_t *out) {
  static const char *const SEV[] = {"Unknown", "Minor", "Moderate", "Severe", "Extreme"};
  static const char *const URG[] = {"Unknown", "Future", "Expected", "Immediate"};
  memset(out, 0, sizeof *out);
  if (!json || !strstr(json, "\"FeatureCollection\"") || !strstr(json, "\"features\"")) return false;
  const char *end = json + strlen(json);
  const char *p = strstr(json, "\"properties\":");
  while (p) {
    const char *next = strstr(p + 13, "\"properties\":");   // this alert's slice runs to the next one
    const char *to = next ? next : end;
    out->seen++;
    char buf[48];
    alert_t a;
    memset(&a, 0, sizeof a);
    bool real = get_str(p, to, "status", buf, sizeof buf) && !strcmp(buf, "Actual");
    if (get_str(p, to, "messageType", buf, sizeof buf) && !strcmp(buf, "Cancel")) real = false;
    get_str(p, to, "event", a.event, sizeof a.event);
    get_str(p, to, "headline", a.headline, sizeof a.headline);
    get_str(p, to, "areaDesc", a.area, sizeof a.area);
    get_str(p, to, "senderName", a.sender, sizeof a.sender);
    a.severity = get_str(p, to, "severity", buf, sizeof buf) ? rank_of(buf, SEV, 5) : 0;
    a.urgency = get_str(p, to, "urgency", buf, sizeof buf) ? rank_of(buf, URG, 4) : 0;
    a.onset = get_str(p, to, "onset", buf, sizeof buf) ? alerts_time(buf) : -1;
    if (a.onset < 0) a.onset = get_str(p, to, "effective", buf, sizeof buf) ? alerts_time(buf) : -1;
    // "expires" is when this message goes stale (NWS reissues), which can be before the event even starts,
    // so the event's own end wins and expires is only the fallback.
    a.ends = get_str(p, to, "ends", buf, sizeof buf) ? alerts_time(buf) : -1;
    if (a.ends < 0) a.ends = get_str(p, to, "expires", buf, sizeof buf) ? alerts_time(buf) : -1;
    bool over = a.ends >= 0 && a.ends <= now;
    if (real && !over && a.event[0]) keep(out, &a, now);
    p = next;
  }
  return true;
}

// ---------------------------------------------------------------- for the header
void alerts_when(const alert_t *a, int64_t now, char *out, size_t cap) {
  static const char *const DOW[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
  bool on = alerts_in_effect(a, now);
  int64_t t = on ? a->ends : a->onset;
  if (t < 0) { snprintf(out, cap, on ? "in effect" : "coming"); return; }
  time_t tt = (time_t)t, tn = (time_t)now;
  struct tm lt, ln;
  localtime_r(&tt, &lt);
  localtime_r(&tn, &ln);
  int h12 = lt.tm_hour % 12 ? lt.tm_hour % 12 : 12;
  const char *ampm = lt.tm_hour < 12 ? "AM" : "PM";
  bool today = lt.tm_year == ln.tm_year && lt.tm_yday == ln.tm_yday;
  if (today) snprintf(out, cap, "%s %d:%02d %s", on ? "until" : "from", h12, lt.tm_min, ampm);
  else snprintf(out, cap, "%s %d:%02d %s %s", on ? "until" : "from", h12, lt.tm_min, ampm, DOW[lt.tm_wday]);
}
