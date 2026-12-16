// ShackBoard: the NWS alert reader, tested against api.weather.gov answers saved 2026-12-15 22:22Z.  (ADDED: new file)
// That afternoon San Jose had a real Cold Weather Advisory starting at 11 PM, which makes a good fixture.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../main/solar.c"
#include "../main/alerts.c"

#define CK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); return 1; } } while (0)

static char *slurp(const char *path) {
  FILE *f = fopen(path, "rb");
  if (!f) { printf("FAIL: cannot open %s (run from shack-board-fw)\n", path); exit(1); }
  fseek(f, 0, SEEK_END);
  long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  char *b = malloc((size_t)n + 1);
  size_t got = fread(b, 1, (size_t)n, f);
  fclose(f);
  b[got] = 0;
  return b;
}

// A minimal feature, shaped like the real ones.
#define FEAT(status, type, sev, urg, event, onset, ends, expires, headline)                                    \
  "{\"type\": \"Feature\", \"properties\": {\"areaDesc\": \"Test Zone\", \"references\": [], "                  \
  "\"effective\": \"2026-12-15T08:00:00-08:00\", \"onset\": " onset ", \"expires\": " expires ", \"ends\": " ends \
  ", \"status\": \"" status "\", \"messageType\": \"" type "\", \"severity\": \"" sev "\", \"urgency\": \"" urg  \
  "\", \"event\": \"" event "\", \"senderName\": \"NWS Test\", \"headline\": " headline "}}"
#define COLL(...) "{\"type\": \"FeatureCollection\", \"features\": [" __VA_ARGS__ "], \"title\": \"t\"}"

static alerts_t A;

int main(void) {
  setenv("TZ", "PST8PDT,M3.2.0,M11.1.0", 1);   // the board runs in local time too
  tzset();
  char s[64];

  // ---- the query
  CK(alerts_build_url(s, sizeof s, 37.3080f, -121.8980f) > 0 && strstr(s, "point=37.3080,-121.8980"));
  CK(alerts_build_url(s, sizeof s, 0, 0) == 0);   // location not set yet

  // ---- times with offsets
  CK(alerts_time("2026-12-15T23:00:00-08:00") == 1797404400);   // 07:00Z on the 16th
  CK(alerts_time("2026-12-16T07:00:00Z") == 1797404400);
  CK(alerts_time("2026-12-16T12:30:00+05:30") == 1797404400);
  CK(alerts_time("2026-12-16T07:00:00.000Z") == 1797404400);
  CK(alerts_time("tonight") == -1);

  // ---- home, 2:22 PM PST: one advisory, starting tonight
  const int64_t NOW = 1797373320;   // 2026-12-15T22:22Z
  char *home = slurp("test/data/nws/alerts_home.json");
  CK(alerts_parse(home, NOW, &A));
  CK(A.seen == 1 && A.n == 1);
  alert_t *a = &A.a[0];
  CK(!strcmp(a->event, "Cold Weather Advisory"));
  CK(a->severity == ALERT_MODERATE && a->urgency == 2);
  CK(a->onset == 1797404400 && a->ends == 1797440400);   // 11 PM tonight to 9 AM tomorrow, not "expires" (10 PM)
  CK(!strcmp(a->sender, "NWS San Francisco CA"));
  CK(!strncmp(a->area, "Santa Clara Valley Including San Jose", 37));
  CK(!strncmp(a->headline, "Cold Weather Advisory issued December 15", 40));
  CK(!alerts_in_effect(a, NOW));
  alerts_when(a, NOW, s, sizeof s);
  CK(!strcmp(s, "from 11:00 PM"));

  CK(alerts_parse(home, 1797406200, &A) && A.n == 1);    // 11:30 PM Tuesday: in effect, ends Wednesday
  CK(alerts_in_effect(&A.a[0], 1797406200));
  alerts_when(&A.a[0], 1797406200, s, sizeof s);
  CK(!strcmp(s, "until 9:00 AM Wed"));
  CK(alerts_parse(home, 1797408000, &A) && A.n == 1);    // just after midnight: same day as the end
  alerts_when(&A.a[0], 1797408000, s, sizeof s);
  CK(!strcmp(s, "until 9:00 AM"));
  CK(alerts_parse(home, 1797440400, &A) && A.n == 0 && A.seen == 1);   // 9 AM: over, ALL CLEAR
  free(home);

  // ---- all of California: six alerts, four events, one line each
  char *ca = slurp("test/data/nws/alerts_ca.json");
  CK(alerts_parse(ca, NOW, &A));
  CK(A.seen == 6 && A.n == 4);
  CK(!strcmp(A.a[0].event, "Beach Hazards Statement") && alerts_in_effect(&A.a[0], NOW));   // already on
  CK(!strcmp(A.a[1].event, "Cold Weather Advisory") && A.a[1].onset == 1797404400);       // tonight's, not tomorrow's
  CK(!strcmp(A.a[2].event, "Dense Fog Advisory"));
  CK(!strcmp(A.a[3].event, "Lake Wind Advisory"));
  free(ca);

  // ---- severity wins; tests, drills and cancellations never reach the wall
  static const char *MIX = COLL(
      FEAT("Actual", "Alert", "Moderate", "Expected", "Wind Advisory",
           "\"2026-12-15T12:00:00-08:00\"", "\"2026-12-15T20:00:00-08:00\"", "\"2026-12-15T20:00:00-08:00\"", "\"Wind\"") ","
      FEAT("Actual", "Alert", "Extreme", "Immediate", "Tornado Warning",
           "\"2026-12-15T14:30:00-08:00\"", "\"2026-12-15T15:00:00-08:00\"", "\"2026-12-15T15:00:00-08:00\"",
           "\"Take \\\"cover\\\" now \\u2014 40\\u00b0F\"") ","
      FEAT("Test", "Alert", "Extreme", "Immediate", "Test Message",
           "null", "null", "\"2026-12-16T20:00:00-08:00\"", "\"test\"") ","
      FEAT("Actual", "Cancel", "Severe", "Immediate", "Flood Warning",
           "null", "null", "\"2026-12-16T20:00:00-08:00\"", "\"cancelled\"") ","
      FEAT("Actual", "Alert", "Minor", "Future", "Frost Advisory",
           "null", "null", "\"2026-12-16T09:00:00-08:00\"", "null"));
  CK(alerts_parse(MIX, NOW, &A));
  CK(A.seen == 5 && A.n == 3);
  CK(!strcmp(A.a[0].event, "Tornado Warning") && A.a[0].severity == ALERT_EXTREME);
  CK(!strcmp(A.a[0].headline, "Take \"cover\" now ? 40?F"));   // escapes undone, non-ASCII made safe
  CK(!strcmp(A.a[1].event, "Wind Advisory"));
  CK(!strcmp(A.a[2].event, "Frost Advisory"));
  CK(A.a[2].ends == alerts_time("2026-12-16T09:00:00-08:00"));   // no "ends": falls back to "expires"
  CK(A.a[2].onset == alerts_time("2026-12-15T08:00:00-08:00"));  // no "onset": falls back to "effective"
  CK(A.a[2].headline[0] == 0);                                    // null headline is empty, not a crash

  // ---- more events than slots: the least important falls off
  static const char *MANY = COLL(
      FEAT("Actual", "Alert", "Minor", "Expected", "A1", "null", "null", "\"2026-12-16T09:00:00-08:00\"", "\"\"") ","
      FEAT("Actual", "Alert", "Severe", "Expected", "A2", "null", "null", "\"2026-12-16T09:00:00-08:00\"", "\"\"") ","
      FEAT("Actual", "Alert", "Minor", "Expected", "A3", "null", "null", "\"2026-12-16T09:00:00-08:00\"", "\"\"") ","
      FEAT("Actual", "Alert", "Moderate", "Expected", "A4", "null", "null", "\"2026-12-16T09:00:00-08:00\"", "\"\"") ","
      FEAT("Actual", "Alert", "Extreme", "Expected", "A5", "null", "null", "\"2026-12-16T09:00:00-08:00\"", "\"\""));
  CK(alerts_parse(MANY, NOW, &A) && A.seen == 5 && A.n == ALERTS_MAX);
  CK(!strcmp(A.a[0].event, "A5") && !strcmp(A.a[1].event, "A2") && !strcmp(A.a[2].event, "A4"));
  CK(A.a[3].severity == ALERT_MINOR);

  // ---- an empty sky, and answers that are not answers
  CK(alerts_parse("{\"type\": \"FeatureCollection\", \"features\": [], \"title\": \"x\"}", NOW, &A) && A.n == 0);
  CK(!alerts_parse("<html>503 Service Unavailable</html>", NOW, &A));
  CK(!alerts_parse("{\"type\": \"FeatureColl", NOW, &A));
  CK(!alerts_parse(NULL, NOW, &A));

  puts("ALERTS TESTS PASSED");
  return 0;
}
