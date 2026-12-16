// ShackBoard. See night.h.  (ADDED: new file, 2026-12-16)
#include "night.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "grey.h"
#include "sw_theme.h"

#define PI_F 3.14159265f

bool night_hours(int h) { return h >= NIGHT_FROM_HOUR || h < NIGHT_TO_HOUR; }

bool night_show(int local_hour, int64_t now, int64_t wake_until) {
  return night_hours(local_hour) && now >= wake_until;
}

// ---------------------------------------------------------------- places
static float px_x(double lon) { return (float)((lon + 180.0) * LCD_W / 360.0); }
static float px_y(double lat) { return (float)((90.0 - lat) * LCD_H / 180.0); }

// Well-known DX places, so the night map looks like a real band even before the first PSK pull.
static const float DX[][2] = {   // lat, lon
    {35.7f, 139.7f},  {-33.9f, 151.2f}, {-36.8f, 174.8f}, {21.3f, -157.8f}, {61.2f, -149.9f}, {51.5f, -0.1f},
    {50.1f, 8.7f},    {59.3f, 18.1f},   {40.4f, -3.7f},   {41.9f, 12.5f},   {-23.5f, -46.6f}, {-34.6f, -58.4f},
    {19.4f, -99.1f},  {45.5f, -73.6f},  {40.7f, -74.0f},  {29.8f, -95.4f},  {-26.2f, 28.0f},  {55.8f, 37.6f},
    {1.35f, 103.8f},  {14.6f, 121.0f},  {37.6f, 127.0f},  {25.0f, 121.5f},  {-4.0f, -79.0f},  {64.1f, -21.9f},
    {13.5f, 144.8f},  {-17.7f, 168.3f}, {53.3f, -6.3f},   {18.5f, -66.1f},  {49.3f, -123.1f}, {-12.0f, -77.0f},
};

static uint32_t rnd(night_t *n) {   // xorshift32: small, fast, and repeatable for tests
  uint32_t x = n->rng;
  x ^= x << 13; x ^= x >> 17; x ^= x << 5;
  return n->rng = x ? x : 0x9E3779B9u;
}
static float rndf(night_t *n) { return (rnd(n) >> 8) * (1.0f / 16777216.0f); }   // 0..1

static void launch(night_t *n, night_sig_t *s, bool first) {
  static const uint16_t COLORS[] = {C_AMBER, C_OPEN, C_SKY, C_AMBER, C_SKY, RGB(220, 200, 255)};
  float ax, ay, bx, by;
  int a = n->ndest ? (int)(rnd(n) % (uint32_t)n->ndest) : 0;
  if (rnd(n) % 2 || n->ndest < 2) {   // half the time from home, the other half between two far places
    ax = n->home_x; ay = n->home_y;
    bx = n->dest_x[a]; by = n->dest_y[a];
  } else {
    int b = (a + 1 + (int)(rnd(n) % (uint32_t)(n->ndest - 1))) % n->ndest;
    ax = n->dest_x[a]; ay = n->dest_y[a];
    bx = n->dest_x[b]; by = n->dest_y[b];
  }
  if (rnd(n) % 2) { float t = ax; ax = bx; bx = t; t = ay; ay = by; by = t; }   // either direction
  float dx = bx - ax;
  if (dx > LCD_W / 2) dx -= LCD_W;      // the short way round, across the date line if need be
  if (dx < -LCD_W / 2) dx += LCD_W;
  float len = sqrtf(dx * dx + (by - ay) * (by - ay));
  s->ax = ax; s->ay = ay; s->dx = dx; s->dy = by - ay;
  s->hops = (int)(len / 170.0f + 0.5f);
  if (s->hops < 1) s->hops = 1;
  if (s->hops > 4) s->hops = 4;
  s->arch = len / s->hops * 0.22f;
  if (s->arch > 46) s->arch = 46;
  if (s->arch < 10) s->arch = 10;
  s->dur_ms = 1800 + (int)(len * 4.0f);   // a long path takes longer
  s->t_ms = 0;
  s->ping_ms = -1;
  s->wait_ms = first ? (int)(rnd(n) % 4000) : 300 + (int)(rnd(n) % 1500);
  s->color = COLORS[rnd(n) % (sizeof COLORS / sizeof COLORS[0])];
}

void night_begin(night_t *n, uint32_t seed, double home_lat, double home_lon, const psk_result_t *psk) {
  memset(n, 0, sizeof *n);
  n->rng = seed ? seed : 1;
  n->home_x = px_x(home_lon);
  n->home_y = px_y(home_lat);
  // far ends: squares that really heard us (well away from home), then the well-known places
  if (psk)
    for (int i = 0; i < psk->heard_at_n && n->ndest < 12; i++) {
      double la, lo;
      if (!grey_grid(psk->heard_at[i].grid, &la, &lo)) continue;
      float x = px_x(lo), y = px_y(la);
      if (fabsf(x - n->home_x) + fabsf(y - n->home_y) < 60) continue;   // next door: no arc to see
      n->dest_x[n->ndest] = x; n->dest_y[n->ndest] = y; n->ndest++;
    }
  for (size_t i = 0; i < sizeof DX / sizeof DX[0] && n->ndest < 32; i++) {
    n->dest_x[n->ndest] = px_x(DX[i][1]); n->dest_y[n->ndest] = px_y(DX[i][0]); n->ndest++;
  }
  for (int i = 0; i < NIGHT_SIGNALS; i++) launch(n, &n->s[i], true);
}

// ---------------------------------------------------------------- the still picture
void night_draw_clock(uint16_t *base, int64_t now, night_rect_t *r) {
  const int x = LCD_W - 230, y = LCD_H - 62, w = 218, h = 50;
  for (int j = y; j < y + h; j++)   // the map shows through: redraw just this corner on a dark plate
    for (int i = x; i < x + w; i++) base[j * LCD_W + i] = af_mix(base[j * LCD_W + i], RGB(0, 0, 0), 170);
  char t[24];
  time_t tt = (time_t)now;
  struct tm lt;
  localtime_r(&tt, &lt);
  snprintf(t, sizeof t, "%d:%02d %s", lt.tm_hour % 12 ? lt.tm_hour % 12 : 12, lt.tm_min, lt.tm_hour < 12 ? "AM" : "PM");
  af_text(base, x + w - 10 - af_text_w(t, AFONT_M), y + 4, t, C_DIM, AFONT_M);
  const char *hint = "Tap for the board";
  af_text(base, x + w - 10 - af_text_w(hint, AFONT_XS), y + 30, hint, C_DIM2, AFONT_XS);
  if (r) *r = (night_rect_t){x, y, w, h};
}

void night_draw_base(uint16_t *base, const night_in_t *in) {
  for (int i = 0; i < LCD_W * LCD_H; i++) base[i] = C_BG;
  sw_worldmap(base, 0, 0, LCD_W, LCD_H, (float)in->sun_lat, (float)in->sun_lon, NULL, 0);
  for (int i = 0; i < LCD_W * LCD_H; i++) base[i] = af_mix(base[i], RGB(0, 0, 0), 60);   // a touch darker overall
  // home: a bright dot with a soft halo, the callsign beside it and the grid under that
  int hx = (int)px_x(in->home_lon), hy = (int)px_y(in->home_lat);
  af_disc(base, hx, hy, 10, RGB(255, 255, 255), 40);
  af_disc(base, hx, hy, 5, RGB(255, 255, 255), 255);
  int tx = hx + 16, ty = hy - 26;
  if (tx + 170 > LCD_W) tx = hx - 16 - 170;
  if (ty < 8) ty = 8;
  af_text(base, tx, ty, in->callsign, C_TEXT, AFONT_L);
  af_text(base, tx + 2, ty + 32, in->grid, C_SKY, AFONT_S);
  night_draw_clock(base, in->now, NULL);
}

// ---------------------------------------------------------------- moving
void night_copy_rect(uint16_t *fb, const uint16_t *base, night_rect_t r) {
  int x0 = r.x < 0 ? 0 : r.x, y0 = r.y < 0 ? 0 : r.y;
  int x1 = r.x + r.w > LCD_W ? LCD_W : r.x + r.w, y1 = r.y + r.h > LCD_H ? LCD_H : r.y + r.h;
  if (x1 <= x0 || y1 <= y0) return;
  for (int j = y0; j < y1; j++) memcpy(&fb[j * LCD_W + x0], &base[j * LCD_W + x0], (size_t)(x1 - x0) * 2);
}

void night_erase(night_t *n, uint16_t *fb, const uint16_t *base) {
  for (int i = 0; i < n->ndrawn; i++) night_copy_rect(fb, base, n->drawn[i]);
  n->ndrawn = 0;
}

// Where a signal is at fraction u of its trip: along the line, lifted by an arc for each hop.
static void at(const night_sig_t *s, float u, float *x, float *y) {
  float hop = u * s->hops, v = hop - floorf(hop);
  *x = s->ax + s->dx * u;
  *y = s->ay + s->dy * u - s->arch * sinf(PI_F * v);
  while (*x < 0) *x += LCD_W;
  while (*x >= LCD_W) *x -= LCD_W;
}

static void dot(night_t *n, uint16_t *fb, int x, int y, int r, uint16_t c, int alpha) {
  af_disc(fb, x, y, r, c, alpha);
  if (n->ndrawn < (int)(sizeof n->drawn / sizeof n->drawn[0]))
    n->drawn[n->ndrawn++] = (night_rect_t){x - r - 2, y - r - 2, 2 * r + 4, 2 * r + 4};
}

void night_step(night_t *n, uint16_t *fb, const uint16_t *base, int dt_ms) {
  night_erase(n, fb, base);   // first put everything back, so crossing signals never erase each other
  for (int i = 0; i < NIGHT_SIGNALS; i++) {
    night_sig_t *s = &n->s[i];
    if (s->wait_ms > 0) { s->wait_ms -= dt_ms; continue; }
    if (s->ping_ms >= 0) {   // arrived: a ring opens at the far end, then a new trip
      s->ping_ms += dt_ms;
      if (s->ping_ms > 700) { launch(n, s, false); continue; }
      float k = s->ping_ms / 700.0f;
      int r = 3 + (int)(k * 12), cx, cy;
      float fx, fy;
      at(s, 1.0f, &fx, &fy);
      cx = (int)fx; cy = (int)fy;
      af_rrect_frame(fb, cx - r, cy - r, 2 * r, 2 * r, r, 1, s->color, (int)(220 * (1 - k)));
      if (n->ndrawn < (int)(sizeof n->drawn / sizeof n->drawn[0]))
        n->drawn[n->ndrawn++] = (night_rect_t){cx - r - 2, cy - r - 2, 2 * r + 4, 2 * r + 4};
      continue;
    }
    s->t_ms += dt_ms;
    float u = (float)s->t_ms / s->dur_ms;
    if (u >= 1.0f) { s->ping_ms = 0; continue; }
    for (int k = NIGHT_TRAIL - 1; k >= 0; k--) {   // tail first, head last, so the head sits on top
      float uk = u - k * 0.022f;   // the tail covers about a third of the trip, so the arcs show
      if (uk < 0) continue;
      float x, y;
      at(s, uk, &x, &y);
      int alpha = k == 0 ? 255 : 240 - k * 13;   // bright enough to read at 25% backlight
      int r = k == 0 ? 4 : k < 4 ? 3 : k < 10 ? 2 : 1;
      dot(n, fb, (int)x, (int)y, r, k == 0 ? RGB(255, 255, 255) : s->color, alpha);
    }
  }
}
