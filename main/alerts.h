// ShackBoard: NWS alerts for the header slot.  (ADDED: new file, 2026-12-15)
// Pure logic, tested on a computer against saved api.weather.gov answers (test/data/nws/). No network here.
//
// Source: https://api.weather.gov/alerts/active?point=LAT,LON  (GeoJSON, about 5 KB per alert; send a
// User-Agent with contact details). The board fetches it whole into PSRAM and hands it to alerts_parse.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ALERTS_MAX 4   // more than the header can ever show; the first one is the one on screen

enum { ALERT_UNKNOWN = 0, ALERT_MINOR, ALERT_MODERATE, ALERT_SEVERE, ALERT_EXTREME };   // NWS severity

typedef struct {
  char event[40];       // "Cold Weather Advisory"
  char headline[160];   // NWS's one-liner
  char area[96];        // "Santa Clara Valley Including San Jose; ..."
  char sender[40];      // "NWS San Francisco CA"
  int severity;         // ALERT_*
  int urgency;          // 3 Immediate, 2 Expected, 1 Future, 0 Past or Unknown
  int64_t onset;        // UTC seconds; falls back to "effective" when onset is missing
  int64_t ends;         // UTC seconds; falls back to "expires" when ends is missing
} alert_t;

typedef struct {
  int n;                // live alerts kept, most important first (0 means ALL CLEAR)
  int seen;             // features in the answer, before filtering
  alert_t a[ALERTS_MAX];
  int64_t when;         // time(NULL) of the last pull, set by the caller
} alerts_t;

// Build the query. NWS wants no more than 4 decimal places.
int alerts_build_url(char *out, size_t cap, float lat, float lon);

// Read one answer. Keeps alerts that are real (status Actual, not a Cancel) and not over yet,
// one per event name, ordered by severity, then in effect now before coming later, then soonest.
// Returns false if the answer is not an alerts answer at all (keep showing the previous one);
// true with n == 0 means the sky is clear.
bool alerts_parse(const char *json, int64_t now, alerts_t *out);

// "2026-12-15T23:00:00-08:00" to UTC seconds, honouring the offset. -1 if not that shape.
int64_t alerts_time(const char *iso);

bool alerts_in_effect(const alert_t *a, int64_t now);

// For the header, in local time (the TZ the board runs in): "until 9:00 AM", "until 9:00 AM Wed",
// "from 11:00 PM", "from 11:00 PM Wed". The weekday appears only when it is not today.
void alerts_when(const alert_t *a, int64_t now, char *out, size_t cap);
