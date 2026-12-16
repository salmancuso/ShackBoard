// Shack board mockups, drawn with the real firmware drawing code. 1024 x 600.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "../main/sw_theme.h"

static uint16_t fb[LCD_W * LCD_H];
static void save(const char *p) { FILE *f = fopen(p, "wb"); fwrite(fb, 2, LCD_W * LCD_H, f); fclose(f); }
static void clear(void) { for (int i = 0; i < LCD_W * LCD_H; i++) fb[i] = C_BG; }

typedef struct { const char *band; int out; int in; const char *where; int snr; int delta; } band_t;   // out: CM97bg was heard there. in: we heard them.
static const band_t BANDS[] = {
    {"160m",  0,   2, "quiet",            0,   0}, {"80m",   4,  11, "CA, NV, AZ",      -9,  -3},
    {"60m",   2,   3, "CA",             -14,   0}, {"40m",  18,  54, "W/VE, XE, KH6",    3,  +6},
    {"30m",  12,  31, "W/VE, JA",        -2,  +4}, {"20m",  42, 118, "JA, VK, EU",       8, +23},
    {"17m",  27,  76, "JA, VK, ZL",       5, +14}, {"15m",  21,  69, "JA, VK, PY",       4,  +9},
    {"12m",   9,  24, "JA, KH6",          1,  -4}, {"10m",  14,  38, "JA, VK, LU",       6,  +5},
    {"6m",    1,   1, "none",             0,   0}, {"2m",    0,   0, "line of sight",    0,   0},
};
#define NB 12
static int band_score(const band_t *b) { return b->out * 2 + b->in; }   // being heard counts double: it proves the path both ways
static float heard_frac(int n) { return n ? logf((float)n) / logf(240.0f) : 0.0f; }

static void arrow(uint16_t *d, int x, int y, int dir) {
  uint16_t c = dir > 0 ? C_OPEN : dir < 0 ? C_HOT : C_DIM2;
  if (!dir) { af_blend_rect(d, x, y + 5, 9, 2, c, 255); return; }
  // rising: narrow at the top, wide at the bottom, so the point is up.
  // falling: wide at the top, narrow at the bottom, so the point is down.
  for (int i = 0; i < 6; i++) {
    int w = dir > 0 ? i : 5 - i;
    af_blend_rect(d, x + 4 - w, y + i, w * 2 + 1, 1, c, 255);
  }
}

static int g_alert = 1;   // 0 = nothing active, so the slot shows what is coming instead
static void header(const char *page) {
  af_rrect(fb, 0, 0, LCD_W, 64, 0, C_PANEL2, 255);
  sw_rule(fb, 0, 63, LCD_W);
  af_text(fb, 14, 6, "W6SAL", C_TEXT, AFONT_L);
  af_text(fb, 14 + af_text_w("W6SAL", AFONT_L) + 10, 16, "CM97bg", C_SKY, AFONT_S);
  af_text(fb, 14, 38, "Willow Glen, San Jose", C_DIM, AFONT_XS);
  if (g_alert) {
    af_rrect(fb, 190, 8, 212, 48, 6, RGB(40, 32, 16), 255);
    af_rrect(fb, 190, 8, 4, 48, 2, C_SOME, 255);
    af_text(fb, 204, 12, "DENSE FOG ADVISORY", C_SOME, AFONT_XS);
    af_text(fb, 204, 26, "until 10 AM", C_TEXT, AFONT_S);
    af_text(fb, 204, 41, "Santa Clara Valley  \xc2\xb7  NWS", C_DIM, AFONT_XS);
  } else {   // nothing to warn about: the next two things worth knowing
    af_rrect(fb, 190, 8, 212, 48, 6, RGB(16, 26, 36), 255);
    af_rrect(fb, 190, 8, 4, 48, 2, C_OPEN, 255);
    af_text(fb, 204, 12, "ALL CLEAR", C_OPEN, AFONT_XS);
    af_text(fb, 204, 26, "Greyline in 35 min", C_TEXT, AFONT_S);
    af_text(fb, 204, 41, "SWR net 19:30  \xc2\xb7  in 5 h 49 m", C_DIM, AFONT_XS);
  }
  af_text(fb, 418, 4, "05:41", C_TEXT, AFONT_CLK);
  af_text(fb, 418 + af_text_w("05:41", AFONT_CLK) + 8, 32, "PST", C_DIM, AFONT_XS);
  af_text(fb, 596, 8, "13:41", C_AMBER, AFONT_CLKS);
  af_text(fb, 596 + af_text_w("13:41", AFONT_CLKS) + 6, 14, "UTC", C_DIM, AFONT_XS);
  af_text(fb, 596, 38, "Mon 15 Dec 2026", C_DIM, AFONT_XS);
  (void)page;
  // activity through the day: total reports per hour, so you can see conditions building or fading
  af_text(fb, 744, 6, "ACTIVITY LAST 12 H", C_DIM, AFONT_XS);
  static const int ACT[12] = {38, 30, 26, 22, 31, 52, 88, 140, 196, 268, 352, 427};
  int bx = 744, by = 22, bh = 32;
  for (int i = 0; i < 12; i++) {
    int h = 3 + ACT[i] * (bh - 3) / 430;
    af_rrect(fb, bx + i * 16, by + bh - h, 11, h, 2, i == 11 ? C_OPEN : af_mix(C_SKY, C_PANEL2, 110), 255);
  }
  af_text(fb, 948, 22, "427", C_OPEN, AFONT_M);
  af_text(fb, 948, 42, "now, rising", C_DIM, AFONT_XS);
}

static void statusbar(bool on_setup) {
  af_rrect(fb, 0, 572, LCD_W, 28, 0, C_PANEL2, 255);
  sw_rule(fb, 0, 572, LCD_W);
  af_disc(fb, 20, 586, 3, C_OPEN, 255);
  af_text(fb, 32, 579, "PSK Reporter 13:39Z, 2 min ago   \xc2\xb7   NOAA 13:40Z   \xc2\xb7   NWS 13:35Z   \xc2\xb7   up 3 d 7 h   \xc2\xb7   192.168.4.41", C_DIM2, AFONT_XS);
  sw_chip(fb, LCD_W - 92, 576, 80, 20, on_setup ? "BANDS" : "SETUP", on_setup ? C_AMBER : C_DIM, on_setup);
}

// ---- shared cards -------------------------------------------------------
static void card_solar(int x, int y, int w) {
  sw_panel(fb, x, y, w, 126, "SOLAR AND GEOMAGNETIC", "NOAA 13:40Z");
  int cx = x + 14, vy = y + 34;
  cx += sw_kv(fb, cx, vy, "SFI", "168", C_OPEN) + 28;
  cx += sw_kv(fb, cx, vy, "SSN", "98", C_TEXT) + 28;
  cx += sw_kv(fb, cx, vy, "A", "12", C_TEXT) + 28;
  cx += sw_kv(fb, cx, vy, "K", "3", C_SOME) + 28;
  sw_kv(fb, cx, vy, "X-RAY", "C2.1", C_TEXT);
  sw_rule(fb, x + 12, y + 74, w - 24);
  af_text(fb, x + 14, y + 80, "Kp next 24 h", C_DIM, AFONT_XS);
  static const int KP[8] = {2, 2, 3, 3, 4, 3, 2, 2};
  for (int i = 0; i < 8; i++) {
    int bh = 4 + KP[i] * 5;
    af_rrect(fb, x + 104 + i * 15, y + 108 - bh, 10, bh, 2, KP[i] >= 5 ? C_HOT : KP[i] >= 4 ? C_SOME : C_SKY, 255);
  }
  af_text(fb, x + 236, y + 80, "Solar wind", C_DIM, AFONT_XS);
  af_text(fb, x + 236, y + 94, "482 km/s", C_TEXT, AFONT_MONOB);
  af_text(fb, x + 14, y + 98, "settled", C_DIM2, AFONT_XS);
}

static void card_greyline(int x, int y, int w) {
  sw_panel(fb, x, y, w, 64, NULL, NULL);
  af_rrect(fb, x, y, 4, 64, 2, C_AMBER, 255);
  af_text(fb, x + 14, y + 8, "GREYLINE", C_DIM, AFONT_XS);
  af_text(fb, x + 14, y + 22, "Sunrise 6:16 to 7:21 AM", C_AMBER, AFONT_M);
  af_text(fb, x + 14, y + 44, "in 35 min  \xc2\xb7  try 160m, 80m, 40m", C_DIM, AFONT_XS);
  sw_chip(fb, x + w - 96, y + 20, 82, 22, "IN 35 MIN", C_AMBER, false);
}

static void card_weather(int x, int y, int w) {
  sw_panel(fb, x, y, w, 112, "WEATHER", "SAN JOSE  \xc2\xb7  NWS");
  af_text(fb, x + 14, y + 32, "52\xc2\xb0", C_TEXT, AFONT_XL);
  af_text(fb, x + 78, y + 36, "Fog", C_TEXT, AFONT_M);
  af_text(fb, x + 78, y + 58, "H 64\xc2\xb0  L 47\xc2\xb0  \xc2\xb7  NW 4 mph  \xc2\xb7  93%", C_DIM, AFONT_XS);
  sw_rule(fb, x + 12, y + 78, w - 24);
  static const char *DN[3] = {"TUE", "WED", "THU"};
  static const int HI[3] = {66, 63, 58}, LO[3] = {46, 45, 44}, POP[3] = {0, 20, 70};
  for (int i = 0; i < 3; i++) {
    int dx = x + 14 + i * ((w - 28) / 3);
    af_text(fb, dx, y + 82, DN[i], C_DIM, AFONT_XS);
    char t[24]; snprintf(t, sizeof t, "%d\xc2\xb0/%d\xc2\xb0", HI[i], LO[i]);
    af_text(fb, dx, y + 94, t, C_TEXT, AFONT_MONO);
    if (POP[i]) { char r[8]; snprintf(r, sizeof r, "%d%%", POP[i]); af_text(fb, dx + 70, y + 94, r, C_SKY, AFONT_MONO); }
  }
}

static void card_alerts(int x, int y, int w) {
  sw_panel(fb, x, y, w, 78, "ALERTS", "NWS  \xc2\xb7  USGS");
  af_rrect(fb, x + 12, y + 34, 5, 32, 2, C_SOME, 255);
  af_text(fb, x + 26, y + 32, "Dense Fog Advisory", C_SOME, AFONT_M);
  af_text(fb, x + 26, y + 54, "until 10 AM  \xc2\xb7  Santa Clara Valley", C_DIM, AFONT_XS);
}

// ---- concept A: the band table ------------------------------------------
static void delta_tag(int x, int y, int d) {
  uint16_t c = d > 0 ? C_OPEN : d < 0 ? C_HOT : C_DIM2;
  arrow(fb, x, y, d > 0 ? 1 : d < 0 ? -1 : 0);
  char t[12];
  if (d) snprintf(t, sizeof t, "%+d", d); else snprintf(t, sizeof t, "--");
  af_text(fb, x + 14, y - 1, t, c, AFONT_MONO);
}

static void concept_a(void) {
  clear();
  header("BANDS");
  af_rrect(fb, 12, 70, 1000, 68, 8, C_PANEL, 255);
  af_rrect(fb, 12, 70, 5, 68, 2, C_OPEN, 255);
  af_text(fb, 30, 72, "20M WIDE OPEN TO JAPAN", C_TEXT, AFONT_XL);
  af_text(fb, 30, 116, "42 stations heard CM97bg and we heard 118  \xc2\xb7  best +8 dB JA1XYZ  \xc2\xb7  biggest riser of the hour", C_DIM, AFONT_S);
  af_text(fb, 824, 80, "SPOTS IN 15 MIN", C_DIM, AFONT_XS);
  af_text(fb, 824, 94, "146 out  \xc2\xb7  427 in", C_TEXT, AFONT_M);
  af_text(fb, 824, 116, "Movers: 20m +23, 17m +14", C_SKY, AFONT_XS);

  int x = 12, y = 146, w = 616, rowh = 31;
  sw_panel(fb, x, y, w, 404, NULL, NULL);
  af_text(fb, x + 14, y + 7, "BAND", C_DIM, AFONT_XS);
  af_text(fb, x + 74, y + 7, "OUT", C_DIM, AFONT_XS);
  af_text(fb, x + 118, y + 7, "IN", C_DIM, AFONT_XS);
  af_text(fb, x + 160, y + 7, "ACTIVITY", C_DIM, AFONT_XS);
  af_text(fb, x + 268, y + 7, "STATUS", C_DIM, AFONT_XS);
  af_text(fb, x + 334, y + 7, "PATHS", C_DIM, AFONT_XS);
  af_text(fb, x + 494, y + 7, "BEST", C_DIM, AFONT_XS);
  af_text(fb, x + 548, y + 7, "SINCE LAST", C_DIM, AFONT_XS);
  sw_rule(fb, x + 1, y + 26, w - 2);
  for (int i = 0; i < NB; i++) {
    const band_t *b = &BANDS[i];
    int ry = y + 28 + i * rowh, sc = band_score(b);
    uint16_t c = sw_status_color(b->out >= 3 ? b->out : (b->in >= 10 ? 3 : 0));
    bool live = b->out || b->in;
    if (i % 2) af_blend_rect(fb, x + 1, ry, w - 2, rowh, RGB(255, 255, 255), 6);
    af_blend_rect(fb, x + 1, ry, 3, rowh, c, live ? 255 : 80);
    af_text(fb, x + 14, ry + 6, b->band, b->out >= 10 ? C_TEXT : C_DIM, AFONT_M);
    char t[12];
    snprintf(t, sizeof t, b->out ? "%d" : "-", b->out);
    af_text(fb, x + 104 - af_text_w(t, AFONT_MONOB), ry + 8, t, c, AFONT_MONOB);
    snprintf(t, sizeof t, b->in ? "%d" : "-", b->in);
    af_text(fb, x + 150 - af_text_w(t, AFONT_MONO), ry + 9, t, live ? C_DIM : C_DIM2, AFONT_MONO);
    sw_bar(fb, x + 160, ry + 11, 96, 9, heard_frac(sc), c, RGB(28, 38, 50));
    af_text(fb, x + 268, ry + 8, (i >= 10 && b->out < 3) ? "LOCAL" : sw_status_word(b->out >= 3 ? b->out : (b->in >= 10 ? 3 : 0)), c, AFONT_XS);
    af_text(fb, x + 334, ry + 7, b->where, b->out >= 3 ? C_TEXT : C_DIM2, AFONT_S);
    bool has_snr = b->out >= 1 || b->in >= 3;
    snprintf(t, sizeof t, has_snr ? "%+d" : "--", b->snr);
    af_text(fb, x + 534 - af_text_w(t, AFONT_MONO), ry + 8, t, has_snr ? C_TEXT : C_DIM2, AFONT_MONO);
    delta_tag(x + 556, ry + 9, b->delta);
  }
  int rx = 640, rw = 372;
  card_solar(rx, 146, rw);
  card_weather(rx, 280, rw);
  // greyline, now with a map
  sw_panel(fb, rx, 400, rw, 150, "GREYLINE", "SUNRISE IN 35 MIN");
  static const sw_marker_t M[4] = {{37.3f, -121.9f, RGB(255, 255, 255), "US"}, {35.7f, 139.7f, RGB(46, 214, 126), "JA"},
                                   {-33.9f, 151.2f, RGB(46, 214, 126), "VK"}, {50.1f, 8.7f, RGB(240, 180, 48), "EU"}};
  sw_worldmap(fb, rx + 12, 432, rw - 24, 86, -23.1f, 24.0f, M, 4);
  af_text(fb, rx + 12, 524, "Sunrise 6:16 to 7:21 AM  \xc2\xb7  try 160m, 80m, 40m", C_AMBER, AFONT_S);
  statusbar(false);
  save("out/a_bands.raw");
}


// ---- settings ------------------------------------------------------------
static void field(int x, int y, int w, const char *label, const char *value, const char *hint, bool focus) {
  af_text(fb, x, y, label, C_DIM, AFONT_XS);
  af_rrect(fb, x, y + 16, w, 34, 5, RGB(13, 19, 27), 255);
  af_rrect_frame(fb, x, y + 16, w, 34, 5, focus ? 2 : 1, focus ? C_SKY : C_LINE, 255);
  af_text(fb, x + 10, y + 24, value, C_TEXT, AFONT_M);
  if (hint) af_text(fb, x, y + 53, hint, C_DIM2, AFONT_XS);
}

static void screen_setup(void) {
  clear();
  header("SETUP");
  af_text(fb, 14, 76, "STATION", C_AMBER, AFONT_M);
  af_text(fb, 14, 98, "Everything the board needs to know. No radio settings: the band table always shows the full picture.", C_DIM, AFONT_XS);

  sw_panel(fb, 12, 120, 496, 212, "WHO AND WHERE", NULL);
  field(26, 152, 180, "CALLSIGN", "W6SAL", NULL, false);
  field(222, 152, 180, "GRID SQUARE", "CM97bg", "4 or 6 characters. CM97 works too.", true);
  field(26, 232, 180, "WEATHER LOCATION", "95125", "ZIP code, or coordinates below", false);
  field(222, 152 + 80, 272, "OR COORDINATES", "37.27000, -121.87500", "Right-click your spot in Google Maps to copy", false);

  sw_panel(fb, 520, 120, 492, 212, "DISPLAY", NULL);
  field(534, 152, 150, "TIME ZONE", "US Pacific", NULL, false);
  field(700, 152, 130, "UNITS", "Miles, F", NULL, false);
  field(846, 152, 152, "BRIGHTNESS", "100%", NULL, false);
  field(534, 232, 150, "NIGHT DIM", "11 PM to 5 AM", NULL, false);
  field(700, 232, 130, "SCROLL", "Every 30 s", NULL, false);
  field(846, 232, 152, "REFRESH", "5 min", "PSK Reporter's limit", false);

  sw_panel(fb, 12, 344, 1000, 128, "DATA SOURCES", "ALL FREE, NO ACCOUNTS");
  static const char *SRC[4][3] = {
      {"PSK REPORTER", "Who heard CM97bg and who we heard", "13:39Z  \xc2\xb7  every 5 min"},
      {"NOAA SWPC", "Solar flux, sunspots, A and K, X-ray, solar wind", "13:40Z  \xc2\xb7  every 15 min"},
      {"NATIONAL WEATHER SERVICE", "Conditions, three-day forecast, alerts", "13:35Z  \xc2\xb7  every 10 min"},
      {"ON THE BOARD", "Greyline and sun angles, worked out here", "continuous"}};
  for (int i = 0; i < 4; i++) {
    int ry = 376 + i * 23;
    af_disc(fb, 28, ry + 7, 3, C_OPEN, 255);
    af_text(fb, 42, ry, SRC[i][0], C_TEXT, AFONT_SB);
    af_text(fb, 250, ry, SRC[i][1], C_DIM, AFONT_S);
    af_text(fb, 1000 - af_text_w(SRC[i][2], AFONT_XS), ry + 1, SRC[i][2], C_DIM2, AFONT_XS);
  }
  sw_panel(fb, 12, 482, 1000, 60, NULL, NULL);
  af_text(fb, 26, 492, "FIRMWARE", C_DIM, AFONT_XS);
  af_text(fb, 26, 506, "ShackBoard 0.1.0  \xc2\xb7  W6SAL  \xc2\xb7  up 3 d 7 h  \xc2\xb7  192.168.4.41", C_TEXT, AFONT_S);
  sw_chip(fb, 700, 496, 140, 28, "CHECK FOR UPDATE", C_SKY, false);
  sw_chip(fb, 856, 496, 140, 28, "SAVE AND RESTART", C_AMBER, true);
  statusbar(true);
  save("out/c_setup.raw");
}


// ---- bands, slim version: no headline banner -----------------------------
static void screen_bands_slim(void) {
  clear();
  g_alert = 0;
  header("BANDS");
  // one slim strip instead of the big banner
  af_rrect(fb, 12, 70, 1000, 34, 6, C_PANEL, 255);
  af_text(fb, 26, 78, "BEST NOW", C_DIM, AFONT_XS);
  int cx = 92;
  static const char *BEST[3] = {"20m", "17m", "15m"};
  for (int i = 0; i < 3; i++) { sw_chip(fb, cx, 76, 52, 22, BEST[i], C_OPEN, i == 0); cx += 58; }
  af_text(fb, cx + 8, 79, "JA  VK  EU reachable", C_TEXT, AFONT_S);
  af_text(fb, 560, 79, "RISING", C_DIM, AFONT_XS);
  af_text(fb, 610, 79, "20m +23   17m +14   15m +9", C_OPEN, AFONT_S);
  af_text(fb, 818, 79, "SPOTS 15 MIN", C_DIM, AFONT_XS);
  af_text(fb, 906, 79, "146 out  \xc2\xb7  427 in", C_TEXT, AFONT_S);

  int x = 12, y = 112, w = 616, rowh = 35;
  sw_panel(fb, x, y, w, 454, NULL, NULL);   // the heading plus twelve rows of 35
  af_text(fb, x + 14, y + 7, "BAND", C_DIM, AFONT_XS);
  af_text(fb, x + 74, y + 7, "OUT", C_DIM, AFONT_XS);
  af_text(fb, x + 118, y + 7, "IN", C_DIM, AFONT_XS);
  af_text(fb, x + 160, y + 7, "ACTIVITY", C_DIM, AFONT_XS);
  af_text(fb, x + 268, y + 7, "STATUS", C_DIM, AFONT_XS);
  af_text(fb, x + 334, y + 7, "PATHS", C_DIM, AFONT_XS);
  af_text(fb, x + 494, y + 7, "BEST", C_DIM, AFONT_XS);
  af_text(fb, x + 548, y + 7, "SINCE LAST", C_DIM, AFONT_XS);
  sw_rule(fb, x + 1, y + 26, w - 2);
  for (int i = 0; i < NB; i++) {
    const band_t *b = &BANDS[i];
    int ry = y + 28 + i * rowh, sc = band_score(b);
    uint16_t c = sw_status_color(b->out >= 3 ? b->out : (b->in >= 10 ? 3 : 0));
    bool live = b->out || b->in;
    if (i % 2) af_blend_rect(fb, x + 1, ry, w - 2, rowh, RGB(255, 255, 255), 6);
    af_blend_rect(fb, x + 1, ry, 3, rowh, c, live ? 255 : 80);
    af_text(fb, x + 14, ry + 8, b->band, b->out >= 10 ? C_TEXT : C_DIM, AFONT_M);
    char t[12];
    snprintf(t, sizeof t, b->out ? "%d" : "-", b->out);
    af_text(fb, x + 104 - af_text_w(t, AFONT_MONOB), ry + 10, t, c, AFONT_MONOB);
    snprintf(t, sizeof t, b->in ? "%d" : "-", b->in);
    af_text(fb, x + 150 - af_text_w(t, AFONT_MONO), ry + 11, t, live ? C_DIM : C_DIM2, AFONT_MONO);
    sw_bar(fb, x + 160, ry + 13, 96, 10, heard_frac(sc), c, RGB(28, 38, 50));
    af_text(fb, x + 268, ry + 10, (i >= 10 && b->out < 3) ? "LOCAL" : sw_status_word(b->out >= 3 ? b->out : (b->in >= 10 ? 3 : 0)), c, AFONT_XS);
    af_text(fb, x + 334, ry + 9, b->where, b->out >= 3 ? C_TEXT : C_DIM2, AFONT_S);
    bool has_snr = b->out >= 1 || b->in >= 3;
    snprintf(t, sizeof t, has_snr ? "%+d" : "--", b->snr);
    af_text(fb, x + 534 - af_text_w(t, AFONT_MONO), ry + 10, t, has_snr ? C_TEXT : C_DIM2, AFONT_MONO);
    delta_tag(x + 556, ry + 11, b->delta);
  }
  int rx = 640, rw = 372;
  card_solar(rx, 112, rw);
  card_weather(rx, 246, rw);
  sw_panel(fb, rx, 366, rw, 200, "GREYLINE AND WHERE WE LAND", "SUNRISE IN 35 MIN");
  static const sw_marker_t M[7] = {{37.3f, -121.9f, RGB(255, 255, 255), "CM97bg"}, {35.7f, 139.7f, RGB(46, 214, 126), "JA"},
                                   {-33.9f, 151.2f, RGB(46, 214, 126), "VK"}, {50.1f, 8.7f, RGB(240, 180, 48), "EU"},
                                   {21.3f, -157.8f, RGB(46, 214, 126), "KH6"}, {-23.5f, -46.6f, RGB(86, 196, 248), "PY"},
                                   {19.4f, -99.1f, RGB(86, 196, 248), "XE"}};
  sw_worldmap(fb, rx + 12, 398, rw - 24, 134, -23.1f, 24.0f, M, 7);
  af_text(fb, rx + 12, 538, "Sunrise 6:16 to 7:21 AM  \xc2\xb7  try 160m, 80m, 40m", C_AMBER, AFONT_S);
  statusbar(false);
  g_alert = 1;
  save("out/d_bands_slim.raw");
}

// ---- PATHS: where the signals actually went ------------------------------
static void screen_paths(void) {
  clear();
  header("PATHS");
  af_rrect(fb, 12, 70, 1000, 30, 6, C_PANEL, 255);
  af_text(fb, 26, 76, "SHOWING", C_DIM, AFONT_XS);
  static const char *F[6] = {"ALL", "40m", "30m", "20m", "17m", "15m"};
  int cx = 84;
  for (int i = 0; i < 6; i++) { sw_chip(fb, cx, 74, 50, 22, F[i], i == 3 ? C_OPEN : C_DIM, i == 3); cx += 56; }
  af_text(fb, 440, 77, "OUT: who heard CM97bg", C_OPEN, AFONT_XS);
  af_text(fb, 600, 77, "IN: who we heard", C_SKY, AFONT_XS);
  af_text(fb, 740, 77, "last 15 min  \xc2\xb7  427 reports", C_DIM2, AFONT_XS);

  sw_panel(fb, 12, 108, 700, 442, NULL, NULL);
  static const sw_marker_t MM[10] = {
      {37.3f, -121.9f, RGB(255, 255, 255), "CM97bg"}, {35.7f, 139.7f, RGB(46, 214, 126), "JA"},
      {-33.9f, 151.2f, RGB(46, 214, 126), "VK"},      {-41.3f, 174.8f, RGB(46, 214, 126), "ZL"},
      {50.1f, 8.7f, RGB(240, 180, 48), "DL"},         {60.2f, 24.9f, RGB(240, 180, 48), "OH"},
      {21.3f, -157.8f, RGB(46, 214, 126), "KH6"},     {-23.5f, -46.6f, RGB(86, 196, 248), "PY"},
      {19.4f, -99.1f, RGB(86, 196, 248), "XE"},       {64.1f, -21.9f, RGB(86, 196, 248), "TF"}};
  sw_worldmap(fb, 24, 120, 676, 338, -23.1f, 24.0f, MM, 10);
  af_text(fb, 24, 466, "Great-circle paths from CM97bg, colored by band  \xc2\xb7  night shaded  \xc2\xb7  greyline in amber", C_DIM, AFONT_XS);
  af_text(fb, 24, 486, "Longest: VK3 at 7,912 mi on 20m  \xc2\xb7  Shortest hop out: XE2 at 1,480 mi on 40m", C_DIM, AFONT_XS);
  af_text(fb, 24, 512, "Tap the map to aim: bearing, distance and long path to any point", C_DIM2, AFONT_XS);

  sw_panel(fb, 724, 108, 288, 216, "HEARD CM97bg", "OUT  \xc2\xb7  15 MIN");
  static const char *OUT[6][3] = {{"JA1XYZ", "20m", "+8"}, {"VK3ABC", "20m", "+3"}, {"ZL2DEF", "17m", "-1"},
                                  {"DL4GHI", "20m", "-6"}, {"KH6JKL", "15m", "+11"}, {"OH2MNO", "20m", "-12"}};
  for (int i = 0; i < 6; i++) {
    int ry = 140 + i * 29;
    af_text(fb, 738, ry, OUT[i][0], C_TEXT, AFONT_SB);
    af_text(fb, 830, ry, OUT[i][1], C_OPEN, AFONT_XS);
    af_text(fb, 880, ry, OUT[i][2], C_DIM, AFONT_MONO);
    sw_bar(fb, 930, ry + 5, 66, 7, (i == 4 ? 0.95f : 0.8f - i * 0.12f), C_OPEN, RGB(28, 38, 50));
  }
  sw_panel(fb, 724, 334, 288, 216, "WE HEARD", "IN  \xc2\xb7  15 MIN");
  static const char *IN[6][3] = {{"JA7PQR", "20m", "+14"}, {"BG2STU", "20m", "+9"}, {"VK6VWX", "17m", "+4"},
                                 {"UA9YZA", "20m", "-2"},  {"LU3BCD", "15m", "-5"}, {"ZS6EFG", "17m", "-9"}};
  for (int i = 0; i < 6; i++) {
    int ry = 366 + i * 29;
    af_text(fb, 738, ry, IN[i][0], C_TEXT, AFONT_SB);
    af_text(fb, 830, ry, IN[i][1], C_SKY, AFONT_XS);
    af_text(fb, 880, ry, IN[i][2], C_DIM, AFONT_MONO);
    sw_bar(fb, 930, ry + 5, 66, 7, 0.9f - i * 0.11f, C_SKY, RGB(28, 38, 50));
  }
  statusbar(false);
  save("out/e_paths.raw");
}

// ---- SKY: the sun, the moon, satellites and the net ----------------------
static void screen_sky(void) {
  clear();
  header("SKY");
  sw_panel(fb, 12, 70, 500, 214, "SUN AND GREYLINE", "CM97bg");
  af_text(fb, 26, 100, "Sunrise", C_DIM, AFONT_XS);
  af_text(fb, 26, 114, "6:58 AM", C_TEXT, AFONT_M);
  af_text(fb, 140, 100, "Sunset", C_DIM, AFONT_XS);
  af_text(fb, 140, 114, "4:52 PM", C_TEXT, AFONT_M);
  af_text(fb, 254, 100, "Solar noon", C_DIM, AFONT_XS);
  af_text(fb, 254, 114, "11:55 AM", C_TEXT, AFONT_M);
  af_text(fb, 378, 100, "Daylight", C_DIM, AFONT_XS);
  af_text(fb, 378, 114, "9h 54m", C_TEXT, AFONT_M);
  sw_rule(fb, 24, 144, 476);
  af_rrect(fb, 24, 152, 476, 34, 5, RGB(13, 19, 27), 255);
  af_rrect(fb, 24 + 60, 152, 150, 34, 5, C_AMBER, 60);     // the greyline window on a 24 h strip
  af_rrect(fb, 24 + 352, 152, 96, 34, 5, C_AMBER, 60);
  af_blend_rect(fb, 24 + 118, 152, 2, 34, C_AMBER, 255);
  for (int h = 0; h <= 24; h += 6) { char t[8]; snprintf(t, sizeof t, "%02d", h % 24); af_text(fb, 24 + h * 19 - 6, 190, t, C_DIM2, AFONT_XS); }
  af_text(fb, 26, 212, "Greyline now in 35 min", C_AMBER, AFONT_M);
  af_text(fb, 26, 234, "Sunrise window 6:16 to 7:21 AM  \xc2\xb7  best on 160m, 80m and 40m", C_DIM, AFONT_XS);
  af_text(fb, 26, 252, "Evening window 4:21 to 5:26 PM", C_DIM2, AFONT_XS);

  sw_panel(fb, 524, 70, 488, 214, "NEXT SATELLITE PASSES", "AMATEUR  \xc2\xb7  VISIBLE FROM CM97bg");
  static const char *SAT[5][5] = {{"ISS", "FM voice", "06:12", "11 min", "68\xc2\xb0 NE"},
                                  {"SO-50", "FM", "07:44", "9 min", "34\xc2\xb0 SE"},
                                  {"RS-44", "SSB/CW", "09:02", "14 min", "52\xc2\xb0 NW"},
                                  {"AO-91", "FM", "10:30", "8 min", "21\xc2\xb0 S"},
                                  {"PO-101", "FM", "12:18", "10 min", "44\xc2\xb0 NE"}};
  af_text(fb, 538, 104, "SAT", C_DIM, AFONT_XS);
  af_text(fb, 624, 104, "MODE", C_DIM, AFONT_XS);
  af_text(fb, 720, 104, "AOS", C_DIM, AFONT_XS);
  af_text(fb, 800, 104, "LENGTH", C_DIM, AFONT_XS);
  af_text(fb, 900, 104, "MAX EL", C_DIM, AFONT_XS);
  for (int i = 0; i < 5; i++) {
    int ry = 124 + i * 30;
    if (i % 2) af_blend_rect(fb, 526, ry - 4, 484, 28, RGB(255, 255, 255), 6);
    af_text(fb, 538, ry, SAT[i][0], i == 0 ? C_OPEN : C_TEXT, AFONT_SB);
    af_text(fb, 624, ry, SAT[i][1], C_DIM, AFONT_S);
    af_text(fb, 720, ry, SAT[i][2], C_TEXT, AFONT_MONO);
    af_text(fb, 800, ry, SAT[i][3], C_DIM, AFONT_MONO);
    af_text(fb, 900, ry, SAT[i][4], C_SKY, AFONT_S);
  }

  sw_panel(fb, 12, 294, 500, 256, "NETS AND SKEDS", "SWR SOCIETY");
  static const char *NET[4][3] = {{"SWR Simplex Net", "Mon 19:30 PT  \xc2\xb7  146.550", "in 5 h 49 m"},
                                  {"SWR 2m Net", "Wed 20:00 PT  \xc2\xb7  147.330", "in 2 d"},
                                  {"Troop 233 check-in", "Thu 18:00 PT  \xc2\xb7  simplex", "in 3 d"},
                                  {"JOTA planning", "Sat 10:00 PT  \xc2\xb7  HF 40m", "in 5 d"}};
  for (int i = 0; i < 4; i++) {
    int ry = 328 + i * 52;
    af_rrect(fb, 24, ry, 476, 44, 6, i ? RGB(16, 23, 32) : RGB(28, 40, 32), 255);
    af_rrect(fb, 24, ry, 4, 44, 2, i ? C_DIM2 : C_OPEN, 255);
    af_text(fb, 40, ry + 6, NET[i][0], C_TEXT, AFONT_M);
    af_text(fb, 40, ry + 26, NET[i][1], C_DIM, AFONT_XS);
    af_text(fb, 486 - af_text_w(NET[i][2], AFONT_S), ry + 14, NET[i][2], i ? C_DIM : C_OPEN, AFONT_S);
  }

  sw_panel(fb, 524, 294, 488, 256, "MOON AND VHF", "EME  \xc2\xb7  TROPO");
  af_disc(fb, 596, 372, 44, RGB(214, 214, 196), 255);
  af_disc(fb, 614, 358, 40, C_PANEL, 255);
  af_text(fb, 664, 330, "Waning crescent", C_TEXT, AFONT_M);
  af_text(fb, 664, 352, "28% lit  \xc2\xb7  rise 3:12 AM  \xc2\xb7  set 2:05 PM", C_DIM, AFONT_XS);
  af_text(fb, 664, 370, "Declination +18\xc2\xb0  \xc2\xb7  good EME window tonight", C_DIM, AFONT_XS);
  sw_rule(fb, 538, 404, 460);
  af_text(fb, 538, 414, "2m tropo", C_DIM, AFONT_XS);
  sw_bar(fb, 620, 416, 180, 9, 0.25f, C_SOME, RGB(28, 38, 50));
  af_text(fb, 812, 412, "weak inland", C_DIM, AFONT_S);
  af_text(fb, 538, 440, "6m Es", C_DIM, AFONT_XS);
  sw_bar(fb, 620, 442, 180, 9, 0.05f, C_SHUT, RGB(28, 38, 50));
  af_text(fb, 812, 438, "out of season", C_DIM2, AFONT_S);
  af_text(fb, 538, 470, "Aurora", C_DIM, AFONT_XS);
  sw_bar(fb, 620, 472, 180, 9, 0.3f, C_SKY, RGB(28, 38, 50));
  af_text(fb, 812, 468, "Kp 3, no effect", C_DIM, AFONT_S);
  af_text(fb, 538, 500, "Nothing unusual on VHF. HF is where the action is today.", C_DIM2, AFONT_XS);
  statusbar(false);
  save("out/f_sky.raw");
}

int main(void) { concept_a(); screen_setup(); screen_bands_slim(); screen_paths(); screen_sky(); puts("rendered"); return 0; }
