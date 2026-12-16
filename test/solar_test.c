// ShackBoard: the solar reader, tested against NOAA answers saved on 2026-12-15 around 22:05Z.  (ADDED: new file)
// Fixtures live in test/data/solar/ under fixed names, so re-running tools/fetch_solar.py never breaks this.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "../main/solar.c"

#define CK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); return 1; } } while (0)
#define NEAR(a, b) (fabs((double)(a) - (double)(b)) < 0.005)

static char *slurp(const char *path, size_t *len) {
  FILE *f = fopen(path, "rb");
  if (!f) { printf("FAIL: cannot open %s (run from shack-board-fw)\n", path); exit(1); }
  fseek(f, 0, SEEK_END);
  long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  char *b = malloc((size_t)n + 1);
  size_t got = fread(b, 1, (size_t)n, f);
  fclose(f);
  b[got] = 0;
  if (len) *len = got;
  return b;
}

// Feed a whole buffer in pieces of `step` bytes, the way it arrives off the network.
// Returns how many bytes went in before the reader said it had enough.
static size_t feed_steps(solar_reader_t *r, const char *buf, size_t len, size_t step) {
  size_t off = 0;
  while (off < len) {
    size_t n = len - off < step ? len - off : step;
    off += n;
    if (solar_feed(r, buf + off - n, n)) break;
  }
  return off;
}

static solar_reader_t R;   // about 1 KB: kept off the stack, as the board will

int main(void) {
  solar_t s;
  memset(&s, 0, sizeof s);
  size_t len;
  char *buf;

  // ---- time
  CK(solar_time("1970-01-01T00:00:00") == 0);
  CK(solar_time("2000-03-01T00:00:00") == 951868800);
  CK(solar_time("2026-12-15T22:02:00Z") == solar_time("2026-12-15T22:02:00"));
  CK(solar_time("15 Dec 2026") == -1 && solar_time(NULL) == -1 && solar_time("2026-13-01T00:00:00") == -1);
  const int64_t NOW = solar_time("2026-12-15T22:05:00");
  CK(NOW == 1797372300);

  // ---- SFI: 46 bytes, one record
  buf = slurp("test/data/solar/f107.json", &len);
  solar_begin(&R, SOLAR_SFI, &s, NOW);
  CK(solar_feed(&R, buf, len));
  CK(solar_end(&R) && s.has_sfi && s.sfi == 93);
  free(buf);

  // ---- Kp: latest observed/estimated, then the next eight slots starting with the one we are in
  buf = slurp("test/data/solar/kp_forecast.json", &len);
  solar_begin(&R, SOLAR_KP, &s, NOW);
  solar_feed(&R, buf, len);
  CK(solar_end(&R));
  CK(s.has_kp && NEAR(s.kp_now, 2.33));                 // 21:00 slot, "estimated"
  CK(s.kp_next_n == 8);
  CK(NEAR(s.kp_next[0], 2.33) && NEAR(s.kp_next[1], 2.67) && NEAR(s.kp_next[5], 1.00) && NEAR(s.kp_next[7], 2.33));
  CK(NEAR(s.kp_next_max, 2.67));
  CK(!strcmp(solar_kp_word(s.kp_next_max), "unsettled"));
  CK(s.sfi == 93 && s.has_sfi);                          // reading Kp left SFI alone
  for (size_t step = 1; step < 200; step += 13) {        // every way the answer can arrive in pieces
    solar_t t;
    memset(&t, 0, sizeof t);
    solar_begin(&R, SOLAR_KP, &t, NOW);
    feed_steps(&R, buf, len, step);
    solar_end(&R);
    if (!NEAR(t.kp_now, 2.33) || t.kp_next_n != 8 || !NEAR(t.kp_next_max, 2.67)) {
      printf("FAIL: kp in %zu byte pieces gave now=%.2f n=%d max=%.2f\n", step, t.kp_now, t.kp_next_n, t.kp_next_max);
      return 1;
    }
  }
  solar_begin(&R, SOLAR_KP, &s, solar_time("2027-01-01T00:00:00"));   // clock far past the forecast
  solar_feed(&R, buf, len);
  CK(solar_end(&R) && s.has_kp && s.kp_next_n == 0);
  free(buf);

  // ---- X-ray: 163 KB, oldest first, two energies interleaved; the last 0.1-0.8 nm reading wins
  buf = slurp("test/data/solar/xray.json", &len);
  solar_begin(&R, SOLAR_XRAY, &s, NOW);
  CK(feed_steps(&R, buf, len, 1460) == len);             // never stops early: the answer is at the end
  CK(solar_end(&R) && s.has_xray);
  CK(fabs(s.xray_flux - 3.1157739e-7) < 1e-10);
  CK(!strcmp(s.xray_class, "B3.1"));                     // hamqsl said B3.1 at the same minute
  free(buf);

  // ---- solar wind: newest first, so the first active record is the answer and we hang up
  buf = slurp("test/data/solar/wind_head.json", &len);    // first 20 KB of a 3 MB answer, cut mid-record
  solar_begin(&R, SOLAR_WIND, &s, NOW);
  CK(feed_steps(&R, buf, len, 512) <= 1024);             // had it within the first two pieces
  CK(solar_end(&R) && s.has_wind);
  CK(NEAR(s.wind_speed, 418.8) && NEAR(s.wind_density, 1.85));
  CK(s.wind_time == solar_time("2026-12-15T22:06:00"));
  free(buf);

  buf = slurp("test/data/solar/mag_head.json", &len);
  solar_begin(&R, SOLAR_MAG, &s, NOW);
  CK(feed_steps(&R, buf, len, 512) <= 1024);
  CK(solar_end(&R) && s.has_mag && NEAR(s.bt, 6.41) && NEAR(s.bz, 0.62));
  free(buf);

  // inactive spacecraft first, and a null reading, are both skipped
  static const char *W =
      "[{\"time_tag\": \"2026-12-15T22:01:00\", \"active\": false, \"source\": \"IMAP\", \"proton_speed\": 999.0},"
      " {\"time_tag\": \"2026-12-15T22:00:30\", \"active\": true, \"source\": \"SOLAR1\", \"proton_speed\": null},"
      " {\"time_tag\": \"2026-12-15T22:00:00\", \"active\": true, \"source\": \"SOLAR1\", \"proton_speed\": 500.5, \"proton_density\": null}]";
  solar_begin(&R, SOLAR_WIND, &s, NOW);
  CK(solar_feed(&R, W, strlen(W)));
  CK(solar_end(&R) && NEAR(s.wind_speed, 500.5) && s.wind_density == 0);
  CK(s.wind_time == solar_time("2026-12-15T22:00:00"));

  // ---- empty, cut off and garbage answers: no numbers, no crash, and the old ones are cleared
  solar_begin(&R, SOLAR_XRAY, &s, NOW);
  solar_feed(&R, "[]", 2);
  CK(!solar_end(&R) && !s.has_xray && s.xray_class[0] == 0);
  solar_begin(&R, SOLAR_SFI, &s, NOW);
  solar_feed(&R, "[{\"flux\":9", 10);
  CK(!solar_end(&R) && !s.has_sfi);
  solar_begin(&R, SOLAR_MAG, &s, NOW);
  solar_feed(&R, "<html>502 Bad Gateway</html>", 28);
  CK(!solar_end(&R) && !s.has_mag);

  // ---- the daily text files
  buf = slurp("test/data/solar/daily_indices.txt", NULL);
  CK(solar_parse_ssn(buf, &s) && s.ssn == 42);           // 2026-12-14, the last line
  free(buf);
  buf = slurp("test/data/solar/daily_geomag.txt", NULL);
  CK(solar_parse_a(buf, &s) && s.a_index == 13);         // today's planetary A, despite the glued "1-1"
  free(buf);
  static const char *EARLY =                              // just after 00Z: today's planetary A is still -1
      ":Product: Daily Geomagnetic Data\n"
      "2026 12 14     8  2 2 3 2 2 2 2 2    12  0 1 1 4 4 3 3 2    10   2.67  2.67  2.33  2.33  2.00  2.67  2.33  2.67\n"
      "2026 12 15    -1 -1-1-1-1-1-1-1-1    -1 -1-1-1-1-1-1-1-1    -1  -1.00 -1.00 -1.00 -1.00 -1.00 -1.00 -1.00 -1.00\n";
  CK(solar_parse_a(EARLY, &s) && s.a_index == 10);       // falls back to yesterday
  CK(!solar_parse_a(":nothing here\n", &s) && !s.has_a);

  // ---- screen helpers
  char c[8];
  solar_xray_class(3.1157e-7f, c, sizeof c); CK(!strcmp(c, "B3.1"));
  solar_xray_class(2.4e-5f, c, sizeof c);    CK(!strcmp(c, "M2.4"));
  solar_xray_class(1.2e-3f, c, sizeof c);    CK(!strcmp(c, "X12"));
  solar_xray_class(1.0e-4f, c, sizeof c);    CK(!strcmp(c, "X1.0"));
  solar_xray_class(9.96e-7f, c, sizeof c);   CK(!strcmp(c, "C1.0"));
  solar_xray_class(5.0e-9f, c, sizeof c);    CK(!strcmp(c, "A0.5"));
  solar_xray_class(0, c, sizeof c);          CK(!strcmp(c, "--"));
  CK(!strcmp(solar_kp_word(2.33f), "quiet") && !strcmp(solar_kp_word(3.67f), "active"));
  CK(!strcmp(solar_kp_word(5.0f), "storm G1") && !strcmp(solar_kp_word(9.0f), "storm G5"));

  puts("SOLAR TESTS PASSED");
  return 0;
}
