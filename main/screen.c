// ShackBoard. See screen.h.  (ADDED: new file, 2026-12-15)
// Layout and colours carried over from test/mock.c screen_bands_slim (the approved mockup).
#include "screen.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include "sw_theme.h"

#define DOT "  \xc2\xb7  "   // the middle dot separator the mockups use

// ---------------------------------------------------------------- small helpers
void screen_hist_add(screen_hist_t *h, int64_t when, int spots) {
  int64_t key = when / 3600;
  int i = (int)(key % SCREEN_HOURS);
  if (h->hour[i] != key) { h->hour[i] = key; h->sum[i] = 0; h->cnt[i] = 0; }
  h->sum[i] += spots;
  h->cnt[i]++;
  h->last = spots;
}

static int hist_at(const screen_hist_t *h, int64_t key) {   // the hour's average, or -1 if no pulls
  int i = (int)(key % SCREEN_HOURS);
  return (h && h->hour[i] == key && h->cnt[i]) ? h->sum[i] / h->cnt[i] : -1;
}

const char *screen_prefix(const char *dxcc, char *buf, int cap) {
  static const char *const MAP[][2] = {
      {"United States", "W"}, {"Canada", "VE"}, {"Mexico", "XE"}, {"Japan", "JA"}, {"Australia", "VK"},
      {"New Zealand", "ZL"}, {"Hawaii", "KH6"}, {"Alaska", "KL7"}, {"Brazil", "PY"}, {"Argentina", "LU"},
      {"Chile", "CE"}, {"Germany", "DL"}, {"Fed. Rep. of Germany", "DL"}, {"England", "G"}, {"Scotland", "GM"},
      {"Wales", "GW"}, {"Ireland", "EI"}, {"France", "F"}, {"Spain", "EA"}, {"Italy", "I"}, {"Netherlands", "PA"},
      {"Belgium", "ON"}, {"Switzerland", "HB"}, {"Austria", "OE"}, {"Sweden", "SM"}, {"Norway", "LA"},
      {"Finland", "OH"}, {"Denmark", "OZ"}, {"Poland", "SP"}, {"Czech Republic", "OK"}, {"Hungary", "HA"},
      {"European Russia", "UA"}, {"Asiatic Russia", "UA0"}, {"Ukraine", "UR"}, {"China", "BY"}, {"Taiwan", "BV"},
      {"Republic of Korea", "HL"}, {"South Korea", "HL"}, {"Philippines", "DU"}, {"Indonesia", "YB"},
      {"Thailand", "HS"}, {"India", "VU"}, {"South Africa", "ZS"}, {"Puerto Rico", "KP4"}, {"Cuba", "CO"},
      {"Costa Rica", "TI"}, {"Panama", "HP"}, {"Colombia", "HK"}, {"Venezuela", "YV"}, {"Peru", "OA"},
      {"Ecuador", "HC"}, {"Uruguay", "CX"}, {"Guam", "KH2"}, {"Israel", "4X"}, {"Turkey", "TA"}, {"Greece", "SV"},
      {"Portugal", "CT"}, {"Romania", "YO"}, {"Bulgaria", "LZ"}, {"Croatia", "9A"}, {"Slovenia", "S5"},
      {"Serbia", "YU"}, {"Lithuania", "LY"}, {"Latvia", "YL"}, {"Estonia", "ES"}, {"Iceland", "TF"},
      {"Singapore", "9V"}, {"Malaysia", "9M2"}, {"West Malaysia", "9M2"}, {"Vietnam", "XV"}, {"Hong Kong", "VR"},
  };
  if (!dxcc || !dxcc[0] || !strcasecmp(dxcc, "unknown")) { snprintf(buf, cap, "?"); return buf; }
  for (size_t i = 0; i < sizeof MAP / sizeof MAP[0]; i++)
    if (!strcasecmp(dxcc, MAP[i][0])) { snprintf(buf, cap, "%s", MAP[i][1]); return buf; }
  int n = 0;   // not in the list: the first three letters, so it is at least recognisable
  for (const char *p = dxcc; *p && n < 3 && n < cap - 1; p++)
    if ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z')) buf[n++] = (char)(*p & ~32);
  buf[n] = 0;
  return buf;
}

// Text cut down to fit a width, ending "..." if it had to be shortened.
static const char *fit(const char *s, int w, const afont_t *f, char *buf, int cap) {
  snprintf(buf, cap, "%s", s);
  if (af_text_w(buf, f) <= w) return buf;
  int n = (int)strlen(buf);
  while (n > 0) {
    n--;
    while (n > 0 && (buf[n] & 0xC0) == 0x80) n--;   // never cut a UTF-8 character in half
    if (n + 4 > cap) continue;
    memcpy(buf + n, "...", 4);
    if (af_text_w(buf, f) <= w) return buf;
  }
  return buf;
}

static void clock_local(int64_t t, const char *fmt, char *out, size_t cap) {
  time_t tt = (time_t)t;
  struct tm lt;
  localtime_r(&tt, &lt);
  strftime(out, cap, fmt, &lt);
}

static void clock_utc(int64_t t, char *out, size_t cap) {   // "03:44Z", or "--" if never
  if (t <= 0) { snprintf(out, cap, "--"); return; }
  time_t tt = (time_t)t;
  struct tm g;
  gmtime_r(&tt, &g);
  strftime(out, cap, "%H:%MZ", &g);
}

static void span(int64_t secs, char *out, size_t cap) {   // "35 min", "2 h 10 min", "3 d 7 h"
  if (secs < 0) secs = 0;
  int64_t m = (secs + 59) / 60;
  if (m < 60) snprintf(out, cap, "%d min", (int)m);
  else if (m < 24 * 60) snprintf(out, cap, "%d h %d min", (int)(m / 60), (int)(m % 60));
  else snprintf(out, cap, "%d d %d h", (int)(m / 1440), (int)(m % 1440 / 60));
}

static uint16_t status_color(psk_status_t s) { return s == PSK_OPEN ? C_OPEN : s == PSK_SOME ? C_SOME : C_SHUT; }
static const char *status_word(psk_status_t s) { return s == PSK_OPEN ? "OPEN" : s == PSK_SOME ? "SOME" : "CLOSED"; }
static float heard_frac(int n) { return n > 0 ? logf((float)n) / logf(240.0f) : 0.0f; }   // as the mockup

static void arrow(uint16_t *fb, int x, int y, int dir) {
  uint16_t c = dir > 0 ? C_OPEN : dir < 0 ? C_HOT : C_DIM2;
  if (!dir) { af_blend_rect(fb, x, y + 5, 9, 2, c, 255); return; }
  for (int i = 0; i < 6; i++) {   // rising points up, falling points down
    int w = dir > 0 ? i : 5 - i;
    af_blend_rect(fb, x + 4 - w, y + i, w * 2 + 1, 1, c, 255);
  }
}

static void delta_tag(uint16_t *fb, int x, int y, int d, bool known) {
  uint16_t c = d > 0 ? C_OPEN : d < 0 ? C_HOT : C_DIM2;
  arrow(fb, x, y, known ? (d > 0) - (d < 0) : 0);
  char t[12];
  if (known && d) snprintf(t, sizeof t, "%+d", d);
  else snprintf(t, sizeof t, "--");
  af_text(fb, x + 14, y - 1, t, c, AFONT_MONO);
}

// Up to three places for a band, as prefixes: "JA, VK, W".
static void paths_text(const char names[][PSK_PLACE_LEN], int used, char *out, int cap) {
  out[0] = 0;
  char seen[PSK_TOP_PLACES][8];
  int ns = 0;
  for (int i = 0; i < used && i < PSK_TOP_PLACES; i++) {
    char p[8];
    screen_prefix(names[i], p, sizeof p);
    bool dup = false;   // two names can map to one prefix: show it once
    for (int k = 0; k < ns; k++) dup |= !strcmp(seen[k], p);
    if (dup) continue;
    snprintf(seen[ns++], sizeof seen[0], "%s", p);
    int n = (int)strlen(out);
    snprintf(out + n, cap - n, "%s%s", n ? ", " : "", p);
  }
}

// ---------------------------------------------------------------- header
static void header(uint16_t *fb, const screen_in_t *in) {
  const feeds_t *f = in->f;
  char t[96], u[96];
  af_rrect(fb, 0, 0, LCD_W, 64, 0, C_PANEL2, 255);
  sw_rule(fb, 0, 63, LCD_W);
  af_text(fb, 14, 6, in->callsign, C_TEXT, AFONT_L);
  af_text(fb, 14 + af_text_w(in->callsign, AFONT_L) + 10, 16, in->grid, C_SKY, AFONT_S);
  af_text(fb, 14, 38, fit(in->place, 168, AFONT_XS, t, sizeof t), C_DIM, AFONT_XS);

  // the slot: the live NWS alert, or ALL CLEAR and the next greyline
  if (f->alerts_ok && f->alerts.n) {
    const alert_t *a = &f->alerts.a[0];
    uint16_t c = a->severity >= ALERT_SEVERE ? C_HOT : a->severity == ALERT_MODERATE ? C_SOME : C_SKY;
    af_rrect(fb, 190, 8, 212, 48, 6, af_mix(C_PANEL2, c, 40), 255);
    af_rrect(fb, 190, 8, 4, 48, 2, c, 255);
    int k = 0;
    for (const char *p = a->event; *p && k < (int)sizeof u - 1; p++) u[k++] = (char)((*p >= 'a' && *p <= 'z') ? *p - 32 : *p);
    u[k] = 0;
    af_text(fb, 204, 12, fit(u, 192, AFONT_XS, t, sizeof t), c, AFONT_XS);
    alerts_when(a, in->now, u, sizeof u);
    af_text(fb, 204, 26, fit(u, 192, AFONT_S, t, sizeof t), C_TEXT, AFONT_S);
    char area[48];
    snprintf(area, sizeof area, "%.47s", a->area);
    char *semi = strchr(area, ';');
    if (semi) *semi = 0;
    snprintf(u, sizeof u, "%s" DOT "NWS", area);
    af_text(fb, 204, 41, fit(u, 192, AFONT_XS, t, sizeof t), C_DIM, AFONT_XS);
  } else {
    af_rrect(fb, 190, 8, 212, 48, 6, RGB(16, 26, 36), 255);
    af_rrect(fb, 190, 8, 4, 48, 2, C_OPEN, 255);
    af_text(fb, 204, 12, f->alerts_ok ? "ALL CLEAR" : "NWS: WAITING", f->alerts_ok ? C_OPEN : C_DIM, AFONT_XS);
    char sp[24];
    if (f->grey.valid && in->now >= f->grey.from) { grey_clock(f->grey.to, sp, sizeof sp); snprintf(t, sizeof t, "Greyline now, to %s", sp); }
    else if (f->grey.valid) { span(f->grey.from - in->now, sp, sizeof sp); snprintf(t, sizeof t, "Greyline in %s", sp); }
    else snprintf(t, sizeof t, "Greyline: working it out");
    af_text(fb, 204, 26, t, C_TEXT, AFONT_S);
    if (f->rise > 0 && f->set > 0) {
      char r[16], s[16];
      grey_clock(f->rise, r, sizeof r);
      grey_clock(f->set, s, sizeof s);
      snprintf(u, sizeof u, "Sunrise %s" DOT "Sunset %s", r, s);
      af_text(fb, 204, 41, fit(u, 192, AFONT_XS, t, sizeof t), C_DIM, AFONT_XS);
    }
  }

  // clocks
  clock_local(in->now, "%H:%M", t, sizeof t);
  af_text(fb, 418, 4, t, C_TEXT, AFONT_CLK);
  int cw = af_text_w(t, AFONT_CLK);
  clock_local(in->now, "%Z", u, sizeof u);
  af_text(fb, 418 + cw + 8, 32, u, C_DIM, AFONT_XS);
  time_t tt = (time_t)in->now;
  struct tm g;
  gmtime_r(&tt, &g);
  strftime(t, sizeof t, "%H:%M", &g);
  af_text(fb, 596, 8, t, C_AMBER, AFONT_CLKS);
  af_text(fb, 596 + af_text_w(t, AFONT_CLKS) + 6, 14, "UTC", C_DIM, AFONT_XS);
  clock_local(in->now, "%a %d %b %Y", t, sizeof t);
  af_text(fb, 596, 38, t, C_DIM, AFONT_XS);

  // activity, last 12 hours
  af_text(fb, 744, 6, "ACTIVITY LAST 12 H", C_DIM, AFONT_XS);
  int64_t key = in->now / 3600;
  int top = 1;
  for (int i = 0; i < SCREEN_HOURS; i++) { int v = hist_at(in->hist, key - 11 + i); if (v > top) top = v; }
  int bx = 744, by = 22, bh = 32;
  for (int i = 0; i < SCREEN_HOURS; i++) {
    int v = hist_at(in->hist, key - 11 + i);
    int h = v < 0 ? 2 : 3 + v * (bh - 3) / top;
    uint16_t c = v < 0 ? C_LINE : i == SCREEN_HOURS - 1 ? C_OPEN : af_mix(C_SKY, C_PANEL2, 110);
    af_rrect(fb, bx + i * 16, by + bh - h, 11, h, 2, c, 255);
  }
  if (in->hist && in->hist->last > 0) {
    snprintf(t, sizeof t, "%d", in->hist->last);
    af_text(fb, 948, 22, t, C_OPEN, AFONT_M);
    int now_v = hist_at(in->hist, key), before = hist_at(in->hist, key - 1);
    const char *trend = before <= 0 ? "now" : now_v * 10 > before * 11 ? "now, rising" : now_v * 10 < before * 9 ? "now, falling" : "now, steady";
    af_text(fb, 948, 42, trend, C_DIM, AFONT_XS);
  } else {
    af_text(fb, 948, 26, "--", C_DIM2, AFONT_M);
  }
}

// ---------------------------------------------------------------- the strip under the header
static void strip(uint16_t *fb, const screen_in_t *in) {
  const psk_result_t *r = &in->f->psk;
  char t[96], u[96];
  af_rrect(fb, 12, 70, 1000, 34, 6, C_PANEL, 255);
  af_text(fb, 26, 78, "BEST NOW", C_DIM, AFONT_XS);
  if (!in->f->psk_ok) { af_text(fb, 92, 79, "Waiting for the first PSK Reporter pull...", C_DIM, AFONT_S); return; }
  // the three most active bands that are not closed
  int best[3] = {-1, -1, -1}, nb = 0;
  for (int k = 0; k < 3; k++) {
    int pick = -1, score = 0;
    for (int i = 0; i < PSK_BANDS; i++) {
      if (i == best[0] || i == best[1] || psk_status(&r->band[i]) == PSK_CLOSED) continue;
      int s = psk_activity(&r->band[i]);
      if (s > score) { score = s; pick = i; }
    }
    if (pick < 0) break;
    best[nb++] = pick;
  }
  int cx = 92;
  for (int i = 0; i < nb; i++) { sw_chip(fb, cx, 76, 52, 22, psk_band_name[best[i]], C_OPEN, i == 0); cx += 58; }
  if (!nb) af_text(fb, cx, 79, "Nothing open right now", C_DIM, AFONT_S);
  else {
    paths_text(r->band[best[0]].heard_us, r->band[best[0]].places_us, u, sizeof u);
    char line[128];
    if (u[0]) { snprintf(line, sizeof line, "%s reachable", u); af_text(fb, cx + 8, 79, fit(line, 540 - cx - 8, AFONT_S, t, sizeof t), C_TEXT, AFONT_S); }
  }
  // the biggest risers since the last pull
  af_text(fb, 548, 79, "RISING", C_DIM, AFONT_XS);
  t[0] = 0;
  int used[3] = {-1, -1, -1};
  for (int k = 0; k < 3; k++) {
    int pick = -1, d = 0;
    for (int i = 0; i < PSK_BANDS; i++)
      if (i != used[0] && i != used[1] && r->band[i].delta > d) { d = r->band[i].delta; pick = i; }
    if (pick < 0) break;
    used[k] = pick;
    char item[24];
    snprintf(item, sizeof item, "%s%s %+d", t[0] ? "   " : "", psk_band_name[pick], d);
    strncat(t, item, sizeof t - strlen(t) - 1);
  }
  af_text(fb, 596, 79, t[0] ? fit(t, 196, AFONT_S, u, sizeof u) : "--", t[0] ? C_OPEN : C_DIM2, AFONT_S);
  af_text(fb, 800, 79, "SPOTS", C_DIM, AFONT_XS);
  snprintf(t, sizeof t, "%d out" DOT "%d in", r->total_out, r->total_in);
  af_text(fb, 846, 79, fit(t, 160, AFONT_S, u, sizeof u), r->truncated ? C_SOME : C_TEXT, AFONT_S);
}

// ---------------------------------------------------------------- the band table
static void bands(uint16_t *fb, const screen_in_t *in) {
  const psk_result_t *r = &in->f->psk;
  int x = 12, y = 112, w = 616, rowh = 35;
  sw_panel(fb, x, y, w, 454, NULL, NULL);
  af_text(fb, x + 14, y + 7, "BAND", C_DIM, AFONT_XS);
  af_text(fb, x + 74, y + 7, "OUT", C_DIM, AFONT_XS);
  af_text(fb, x + 118, y + 7, "IN", C_DIM, AFONT_XS);
  af_text(fb, x + 160, y + 7, "ACTIVITY", C_DIM, AFONT_XS);
  af_text(fb, x + 268, y + 7, "STATUS", C_DIM, AFONT_XS);
  af_text(fb, x + 334, y + 7, "PATHS", C_DIM, AFONT_XS);
  af_text(fb, x + 494, y + 7, "BEST", C_DIM, AFONT_XS);
  af_text(fb, x + 548, y + 7, "SINCE LAST", C_DIM, AFONT_XS);
  sw_rule(fb, x + 1, y + 26, w - 2);
  for (int i = 0; i < PSK_BANDS; i++) {
    const psk_band_t *b = &r->band[i];
    int ry = y + 28 + i * rowh;
    psk_status_t st = psk_status(b);
    uint16_t c = status_color(st);
    bool live = b->out || b->in;
    if (i % 2) af_blend_rect(fb, x + 1, ry, w - 2, rowh, RGB(255, 255, 255), 6);
    af_blend_rect(fb, x + 1, ry, 3, rowh, c, live ? 255 : 80);
    af_text(fb, x + 14, ry + 8, psk_band_name[i], b->out >= 10 ? C_TEXT : C_DIM, AFONT_M);
    char t[64], u[64];
    snprintf(t, sizeof t, b->out ? "%d" : "-", b->out);
    af_text(fb, x + 104 - af_text_w(t, AFONT_MONOB), ry + 10, t, c, AFONT_MONOB);
    snprintf(t, sizeof t, b->in ? "%d" : "-", b->in);
    af_text(fb, x + 150 - af_text_w(t, AFONT_MONO), ry + 11, t, live ? C_DIM : C_DIM2, AFONT_MONO);
    sw_bar(fb, x + 160, ry + 13, 96, 10, heard_frac(psk_activity(b)), c, RGB(28, 38, 50));
    bool vhf_local = i >= 10 && b->out < 3;   // 6m and 2m without real DX: say so rather than CLOSED
    af_text(fb, x + 268, ry + 10, vhf_local && live ? "LOCAL" : status_word(st), c, AFONT_XS);
    // PATHS: who heard us; failing that, who we heard (dimmer); failing that, quiet
    if (b->places_us) paths_text(b->heard_us, b->places_us, t, sizeof t);
    else if (b->places_them) paths_text(b->we_heard, b->places_them, t, sizeof t);
    else snprintf(t, sizeof t, "quiet");
    af_text(fb, x + 334, ry + 9, fit(t, 150, AFONT_S, u, sizeof u), b->places_us ? (b->out >= 3 ? C_TEXT : C_DIM) : C_DIM2, AFONT_S);
    bool has = b->has_out_snr || b->has_in_snr;
    snprintf(t, sizeof t, has ? "%+d" : "--", b->has_out_snr ? b->best_out : b->best_in);
    af_text(fb, x + 534 - af_text_w(t, AFONT_MONO), ry + 10, t, has ? C_TEXT : C_DIM2, AFONT_MONO);
    delta_tag(fb, x + 556, ry + 11, b->delta, in->f->psk_ok);
  }
}

// ---------------------------------------------------------------- right rail
static void card_solar(uint16_t *fb, const screen_in_t *in, int x, int y, int w) {
  const solar_t *s = &in->f->solar;
  char t[32], when[16];
  clock_utc(s->when, when, sizeof when);
  snprintf(t, sizeof t, "NOAA %s", when);
  sw_panel(fb, x, y, w, 126, "SOLAR AND GEOMAGNETIC", t);
  int cx = x + 14, vy = y + 34;
  snprintf(t, sizeof t, s->has_sfi ? "%d" : "--", s->sfi);
  cx += sw_kv(fb, cx, vy, "SFI", t, !s->has_sfi ? C_DIM2 : s->sfi >= 120 ? C_OPEN : s->sfi < 80 ? C_DIM : C_TEXT) + 28;
  snprintf(t, sizeof t, s->has_ssn ? "%d" : "--", s->ssn);
  cx += sw_kv(fb, cx, vy, "SSN", t, s->has_ssn ? C_TEXT : C_DIM2) + 28;
  snprintf(t, sizeof t, s->has_a ? "%d" : "--", s->a_index);
  cx += sw_kv(fb, cx, vy, "A", t, !s->has_a ? C_DIM2 : s->a_index >= 50 ? C_HOT : s->a_index >= 20 ? C_SOME : C_TEXT) + 28;
  int k = (int)(s->kp_now + 0.5f);
  snprintf(t, sizeof t, s->has_kp ? "%d" : "--", k);
  cx += sw_kv(fb, cx, vy, "K", t, !s->has_kp ? C_DIM2 : k >= 5 ? C_HOT : k >= 4 ? C_SOME : C_TEXT) + 28;
  char cls = s->xray_class[0];
  sw_kv(fb, cx, vy, "X-RAY", s->has_xray ? s->xray_class : "--", !s->has_xray ? C_DIM2 : cls == 'X' ? C_HOT : cls == 'M' ? C_SOME : C_TEXT);
  sw_rule(fb, x + 12, y + 74, w - 24);
  af_text(fb, x + 14, y + 80, "Kp next 24 h", C_DIM, AFONT_XS);
  for (int i = 0; i < SOLAR_KP_NEXT; i++) {
    bool have = i < s->kp_next_n;
    float kp = have ? s->kp_next[i] : 0;
    int bh = have ? 4 + (int)(kp * 5 + 0.5f) : 2;
    if (bh > 40) bh = 40;
    int kk = (int)(kp + 0.5f);
    af_rrect(fb, x + 104 + i * 15, y + 112 - bh, 10, bh, 2, !have ? C_LINE : kk >= 5 ? C_HOT : kk >= 4 ? C_SOME : C_SKY, 255);
  }
  af_text(fb, x + 14, y + 98, s->kp_next_n ? solar_kp_word(s->kp_next_max) : "--", C_DIM2, AFONT_XS);
  af_text(fb, x + 236, y + 80, "Solar wind", C_DIM, AFONT_XS);
  if (s->has_wind) snprintf(t, sizeof t, "%d km/s", (int)lroundf(s->wind_speed));
  else snprintf(t, sizeof t, "--");
  af_text(fb, x + 236, y + 94, t, s->has_wind && s->wind_speed >= 600 ? C_SOME : C_TEXT, AFONT_MONOB);
  if (s->has_mag) {   // southward Bz is what stirs up the field: colour it when it is strongly south
    int tenths = (int)lroundf(s->bz * 10), at = tenths < 0 ? -tenths : tenths;   // sign kept for -0.6
    snprintf(t, sizeof t, "Bz %c%d.%d", tenths < 0 ? '-' : '+', at / 10, at % 10);
    af_text(fb, x + w - 14 - af_text_w(t, AFONT_XS), y + 80, t, s->bz <= -10 ? C_HOT : s->bz <= -5 ? C_SOME : C_DIM, AFONT_XS);
  }
}

static const char *compass(int deg) {
  static const char *const D[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
  return D[((deg % 360 + 360) % 360 + 22) / 45 % 8];
}

static void card_weather(uint16_t *fb, const screen_in_t *in, int x, int y, int w) {
  const weather_t *wx = in->wx;
  char right[48], t[96], u[96];
  int k = 0;
  for (const char *p = in->place; *p && *p != ',' && k < 24; p++) right[k++] = (char)((*p >= 'a' && *p <= 'z') ? *p - 32 : *p);
  right[k] = 0;
  snprintf(t, sizeof t, "%s" DOT "OPEN-METEO", right);
  sw_panel(fb, x, y, w, 112, "WEATHER", t);
  if (!wx || !wx->valid) { af_text(fb, x + 14, y + 40, "Waiting for the forecast...", C_DIM, AFONT_S); return; }
  snprintf(t, sizeof t, "%d\xc2\xb0", (int)lroundf(wx->temp));
  af_text(fb, x + 14, y + 32, t, C_TEXT, AFONT_XL);
  int tx = x + 22 + af_text_w(t, AFONT_XL);
  af_text(fb, tx, y + 36, wx->cond ? wx->cond : "", C_TEXT, AFONT_M);
  snprintf(t, sizeof t, "H %d\xc2\xb0  L %d\xc2\xb0" DOT "%s %d mph" DOT "%d%%", wx->hi, wx->lo, compass(wx->wind_dir),
           (int)lroundf(wx->wind), wx->humidity);
  af_text(fb, tx, y + 58, fit(t, x + w - 12 - tx, AFONT_XS, u, sizeof u), C_DIM, AFONT_XS);
  sw_rule(fb, x + 12, y + 78, w - 24);
  for (int i = 0; i < 3; i++) {
    int dx = x + 14 + i * ((w - 28) / 3);
    af_text(fb, dx, y + 82, wx->day[i].name, C_DIM, AFONT_XS);
    snprintf(t, sizeof t, "%d\xc2\xb0/%d\xc2\xb0", wx->day[i].hi, wx->day[i].lo);
    af_text(fb, dx, y + 94, t, C_TEXT, AFONT_MONO);
    if (wx->day[i].pop >= 10) { snprintf(t, sizeof t, "%d%%", wx->day[i].pop); af_text(fb, dx + 70, y + 94, t, C_SKY, AFONT_MONO); }
  }
}

static void card_greyline(uint16_t *fb, const screen_in_t *in, int x, int y, int w) {
  const feeds_t *f = in->f;
  char right[40], t[96], a[16], b[16];
  bool on = f->grey.valid && in->now >= f->grey.from;
  if (!f->grey.valid) snprintf(right, sizeof right, "--");
  else if (on) snprintf(right, sizeof right, "%s NOW", f->grey.dawn ? "DAWN" : "DUSK");
  else {
    char sp[24];
    span(f->grey.from - in->now, sp, sizeof sp);
    for (char *p = sp; *p; p++) if (*p >= 'a' && *p <= 'z') *p -= 32;
    snprintf(right, sizeof right, "%s IN %s", f->grey.dawn ? "DAWN" : "DUSK", sp);
  }
  // CHANGED 2026-12-16 (Sal): the PSK dots are gone; only home stays on the map. Title was
  // "GREYLINE AND WHERE WE LAND". The old version is in backups/screen-20261216.c.
  sw_panel(fb, x, y, w, 200, "GREYLINE", right);
  sw_marker_t home[1];
  int n = 0;
  double hl, ho;
  if (grey_grid(in->grid, &hl, &ho)) home[n++] = (sw_marker_t){(float)hl, (float)ho, RGB(255, 255, 255), in->grid};
  sw_worldmap(fb, x + 12, y + 32, w - 24, 134, (float)f->sun_lat, (float)f->sun_lon, home, n);
  if (f->grey.valid) {
    grey_clock(f->grey.from, a, sizeof a);
    grey_clock(f->grey.to, b, sizeof b);
    snprintf(t, sizeof t, "%s %s to %s" DOT "try 160m, 80m, 40m", f->grey.dawn ? "Dawn" : "Dusk", a, b);
    af_text(fb, x + 12, y + 172, t, C_AMBER, AFONT_S);
  }
}

// ---------------------------------------------------------------- status bar
static void statusbar(uint16_t *fb, const screen_in_t *in) {
  const feeds_t *f = in->f;
  char t[200], p[16], n[16], w[16], up[24], ago[24];
  af_rrect(fb, 0, 572, LCD_W, 28, 0, C_PANEL2, 255);
  sw_rule(fb, 0, 572, LCD_W);
  int64_t age = f->psk_ok ? in->now - f->psk.when : -1;
  af_disc(fb, 20, 586, 3, age < 0 ? C_DIM2 : age <= 11 * 60 ? C_OPEN : age <= 30 * 60 ? C_SOME : C_HOT, 255);
  clock_utc(f->psk_ok ? f->psk.when : 0, p, sizeof p);
  clock_utc(f->solar.when, n, sizeof n);
  clock_utc(f->alerts_ok ? f->alerts.when : 0, w, sizeof w);
  span(in->uptime_s, up, sizeof up);
  if (age >= 0) span(age, ago, sizeof ago); else snprintf(ago, sizeof ago, "not yet");
  snprintf(t, sizeof t, "PSK Reporter %s, %s ago" DOT "NOAA %s" DOT "NWS %s" DOT "up %s" DOT "%s", p, ago, n, w, up, in->ip ? in->ip : "");
  af_text(fb, 32, 579, t, C_DIM2, AFONT_XS);
  sw_chip(fb, LCD_W - 92, 576, 80, 20, in->setup ? "CLOSE" : "SETUP", in->setup ? C_AMBER : C_DIM, in->setup);
}

bool screen_hit_setup(int x, int y) { return x >= LCD_W - 100 && y >= 568; }   // a little bigger than the chip

static void setup_card(uint16_t *fb, const screen_in_t *in) {
  char t[96];
  af_rrect(fb, 262, 200, 500, 170, 10, C_PANEL2, 255);
  af_rrect_frame(fb, 262, 200, 500, 170, 10, 1, C_AMBER, 255);
  af_text(fb, 286, 216, "SETTINGS", C_AMBER, AFONT_XS);
  af_text(fb, 286, 236, "On a phone or computer on the same Wi-Fi, open", C_TEXT, AFONT_S);
  snprintf(t, sizeof t, "http://%s", in->ip ? in->ip : "");
  af_text(fb, 286, 266, t, C_SKY, AFONT_L);
  af_text(fb, 286, 314, "Callsign, grid, location, time zone, brightness,", C_DIM, AFONT_XS);
  af_text(fb, 286, 330, "Wi-Fi and firmware updates all live there.", C_DIM, AFONT_XS);
  af_text(fb, 286, 348, "Tap CLOSE to go back.", C_DIM2, AFONT_XS);
}

// ---------------------------------------------------------------- the whole screen
void screen_draw(uint16_t *fb, const screen_in_t *in) {
  for (int i = 0; i < LCD_W * LCD_H; i++) fb[i] = C_BG;
  header(fb, in);
  strip(fb, in);
  bands(fb, in);
  card_solar(fb, in, 640, 112, 372);
  card_weather(fb, in, 640, 246, 372);
  card_greyline(fb, in, 640, 366, 372);
  statusbar(fb, in);
  if (in->setup) setup_card(fb, in);
}
