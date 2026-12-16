// ShackBoard: render the real screen code from saved answers, so the layout can be judged before flashing.
// (ADDED: new file, 2026-12-15)  Run: sh test/preview.sh   -> test/out/screen_alert.png, screen_clear.png
//
// Real: PSK Reporter (CM97, 2026-12-15 18:35Z), NOAA (22:05Z), NWS (22:22Z), the sun maths.
// Sample, marked as such: the weather (no Open-Meteo answer was saved), the 12 hour activity trace,
// and the previous PSK pull (a copy scaled down, so the SINCE LAST arrows have something to show).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../main/screen.h"
#include "../main/board.h"

static char *slurp(const char *path, size_t *len) {
  FILE *f = fopen(path, "rb");
  if (!f) { printf("cannot open %s (run from shack-board-fw)\n", path); exit(1); }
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

static uint16_t fb[LCD_W * LCD_H];
static feeds_t F;
static psk_parser_t P;
static solar_reader_t R;

static void save(const char *path) {
  FILE *f = fopen(path, "wb");
  fwrite(fb, 2, LCD_W * LCD_H, f);
  fclose(f);
  printf("wrote %s\n", path);
}

int main(void) {
  setenv("TZ", "PST8PDT,M3.2.0,M11.1.0", 1);
  tzset();
  const int64_t NOW = 1797373320;   // 2026-12-15 14:22 PST
  const double LAT = 37.27, LON = -121.875;   // the middle of CM97bg
  size_t len;
  char *b;

  snprintf(F.grid, sizeof F.grid, "CM97bg");
  // PSK Reporter, real
  b = slurp("test/data/psk/psk-cm97.xml", &len);
  psk_begin(&P, "CM97bg");
  psk_feed(&P, b, len);
  psk_end(&P);
  free(b);
  P.r.when = NOW - 120;
  psk_result_t before = P.r;   // sample previous pull: about 80% of this one, a few bands busier
  for (int i = 0; i < PSK_BANDS; i++) { before.band[i].out = before.band[i].out * 8 / 10; before.band[i].in = before.band[i].in * 8 / 10; }
  before.band[3].out += 6;
  psk_apply_deltas(&P.r, &before);
  F.psk = P.r;
  F.psk_ok = true;
  F.psk_last = 659243;

  // NOAA, real
  static const struct { solar_feed_t k; const char *p; } S[] = {
      {SOLAR_SFI, "test/data/solar/f107.json"}, {SOLAR_KP, "test/data/solar/kp_forecast.json"},
      {SOLAR_XRAY, "test/data/solar/xray.json"}, {SOLAR_WIND, "test/data/solar/wind_head.json"},
      {SOLAR_MAG, "test/data/solar/mag_head.json"}};
  for (size_t i = 0; i < sizeof S / sizeof S[0]; i++) {
    b = slurp(S[i].p, &len);
    solar_begin(&R, S[i].k, &F.solar, 1797372300);
    solar_feed(&R, b, len);
    solar_end(&R);
    free(b);
  }
  b = slurp("test/data/solar/daily_indices.txt", NULL); solar_parse_ssn(b, &F.solar); free(b);
  b = slurp("test/data/solar/daily_geomag.txt", NULL); solar_parse_a(b, &F.solar); free(b);
  F.solar.when = 1797372300;
  F.solar_daily_when = 1797372300;

  // NWS, real
  b = slurp("test/data/nws/alerts_home.json", NULL);
  alerts_parse(b, NOW, &F.alerts);
  free(b);
  F.alerts.when = NOW - 60;
  F.alerts_ok = true;

  // the sun, worked out
  grey_sun(NOW, &F.sun_lat, &F.sun_lon);
  grey_window(NOW, LAT, LON, &F.grey);
  grey_rise_set(NOW, LAT, LON, &F.rise, &F.set);

  // weather: SAMPLE
  weather_t wx = {0};
  wx.valid = true;
  wx.temp = 54; wx.cond = "Clear"; wx.hi = 58; wx.lo = 36; wx.wind = 3; wx.wind_dir = 315; wx.humidity = 61;
  const char *dn[3] = {"WED", "THU", "FRI"};
  int hi[3] = {57, 59, 61}, lo[3] = {35, 38, 42}, pop[3] = {0, 0, 20};
  for (int i = 0; i < 3; i++) { snprintf(wx.day[i].name, 4, "%s", dn[i]); wx.day[i].hi = hi[i]; wx.day[i].lo = lo[i]; wx.day[i].pop = pop[i]; }

  // activity trace: SAMPLE, one average per hour building to now
  screen_hist_t h = {0};
  static const int act[12] = {310, 280, 260, 300, 420, 610, 880, 1120, 1290, 1380, 1440, 1510};
  for (int i = 0; i < 12; i++) screen_hist_add(&h, NOW - (11 - i) * 3600, act[i]);

  screen_in_t in = {.f = &F, .wx = &wx, .hist = &h, .now = NOW, .uptime_s = 2 * 3600 + 14 * 60, .ip = "192.168.1.50",
                    .callsign = "W6SAL", .grid = "CM97bg", .place = "Willow Glen, San Jose"};
  screen_draw(fb, &in);
  save("test/out/screen_alert.raw");

  F.alerts.n = 0;   // the same afternoon with nothing from NWS
  screen_draw(fb, &in);
  save("test/out/screen_clear.raw");

  in.setup = true;  // the SETUP chip tapped
  screen_draw(fb, &in);
  save("test/out/screen_setup.raw");
  return 0;
}
