#include "sw_theme.h"
#include <stdlib.h>
#include <string.h>

void sw_rule(uint16_t *fb, int x, int y, int w) { af_blend_rect(fb, x, y, w, 1, C_LINE, 255); }

void sw_panel(uint16_t *fb, int x, int y, int w, int h, const char *title, const char *right) {
  af_rrect(fb, x, y, w, h, 8, C_PANEL, 255);
  af_rrect_frame(fb, x, y, w, h, 8, 1, C_LINE, 255);
  if (title) {
    af_text(fb, x + 12, y + 7, title, C_DIM, AFONT_XS);
    if (right) af_text(fb, x + w - 12 - af_text_w(right, AFONT_XS), y + 7, right, C_DIM2, AFONT_XS);
    sw_rule(fb, x + 1, y + 26, w - 2);
  }
}
void sw_label(uint16_t *fb, int x, int y, const char *s) { af_text(fb, x, y, s, C_DIM, AFONT_XS); }

int sw_kv(uint16_t *fb, int x, int y, const char *label, const char *value, uint16_t vc) {
  af_text(fb, x, y, label, C_DIM, AFONT_XS);
  af_text(fb, x, y + 14, value, vc, AFONT_MONOB);
  int w = af_text_w(value, AFONT_MONOB), lw = af_text_w(label, AFONT_XS);
  return w > lw ? w : lw;
}

void sw_chip(uint16_t *fb, int x, int y, int w, int h, const char *s, uint16_t c, bool filled) {
  if (filled) af_rrect(fb, x, y, w, h, h / 2, c, 255);
  else { af_rrect(fb, x, y, w, h, h / 2, c, 36); af_rrect_frame(fb, x, y, w, h, h / 2, 1, c, 220); }
  af_text(fb, x + (w - af_text_w(s, AFONT_XS)) / 2, y + (h - af_height(AFONT_XS)) / 2, s, filled ? C_BG : c, AFONT_XS);
}

void sw_bar(uint16_t *fb, int x, int y, int w, int h, float frac, uint16_t c, uint16_t track) {
  af_rrect(fb, x, y, w, h, h / 2, track, 255);
  if (frac < 0) frac = 0;
  if (frac > 1) frac = 1;
  int fw = (int)(w * frac);
  if (fw < h) fw = frac > 0 ? h : 0;
  if (fw) af_rrect(fb, x, y, fw, h, h / 2, c, 255);
}

uint16_t sw_status_color(int n) { return n >= 10 ? C_OPEN : n >= 3 ? C_SOME : C_SHUT; }
const char *sw_status_word(int n) { return n >= 10 ? "OPEN" : n >= 3 ? "SOME" : "CLOSED"; }

#include <math.h>
#include "world_data.h"

static float sun_elev(float lat, float lon, float slat, float slon) {
  const float D = (float)M_PI / 180.0f;
  float h = (lon - slon) * D;
  return asinf(sinf(lat * D) * sinf(slat * D) + cosf(lat * D) * cosf(slat * D) * cosf(h)) / D;
}

void sw_worldmap(uint16_t *fb, int x, int y, int w, int h, float slat, float slon,
                 const sw_marker_t *marks, int nmarks) {
  const uint16_t OCEAN = RGB(12, 22, 34), LAND = RGB(30, 48, 62), COAST = RGB(84, 136, 160);
  for (int j = 0; j < h; j++) {
    float lat = 90.0f - (j + 0.5f) * 180.0f / h;
    for (int i = 0; i < w; i++) {
      float lon = -180.0f + (i + 0.5f) * 360.0f / w;
      float e = sun_elev(lat, lon, slat, slon);
      uint16_t c = OCEAN;
      if (e < -6.0f) c = af_mix(OCEAN, RGB(0, 0, 0), 120);            // night
      else if (e <= 6.0f) c = af_mix(OCEAN, RGB(248, 176, 72), 70);   // the greyline band
      fb[(y + j) * LCD_W + x + i] = c;
    }
  }
  // land: a filled-looking outline (stroke twice, once darker inside)
  for (int r = 0; r < WORLD_RINGS; r++) {
    int off = world_rings[r][0], n = world_rings[r][1];
    for (int k = 0; k < n; k++) {
      const int16_t *a = &world_pts[(off + k) * 2], *b = &world_pts[(off + (k + 1) % n) * 2];
      int x1 = x + (int)((a[0] / 10.0f + 180.0f) * w / 360.0f), y1 = y + (int)((90.0f - a[1] / 10.0f) * h / 180.0f);
      int x2 = x + (int)((b[0] / 10.0f + 180.0f) * w / 360.0f), y2 = y + (int)((90.0f - b[1] / 10.0f) * h / 180.0f);
      if (abs(x1 - x2) > w / 2) continue;   // the ring wraps the date line: skip that segment
      if (y1 < y || y1 >= y + h || y2 < y || y2 >= y + h) continue;
      gfx_line(fb, x1, y1 + 1, x2, y2 + 1, LAND);
      gfx_line(fb, x1, y1, x2, y2, COAST);
    }
  }
  // the greyline itself, drawn as a bright line where the sun is on the horizon
  for (int i = 0; i < w; i++) {
    float lon = -180.0f + (i + 0.5f) * 360.0f / w;
    for (int j = 1; j < h; j++) {
      float latA = 90.0f - (j - 0.5f) * 180.0f / h, latB = 90.0f - (j + 0.5f) * 180.0f / h;
      float a = sun_elev(latA, lon, slat, slon), b = sun_elev(latB, lon, slat, slon);
      if ((a > 0) != (b > 0)) {
        fb[(y + j) * LCD_W + x + i] = RGB(255, 214, 140);
        if (j + 1 < h) fb[(y + j + 1) * LCD_W + x + i] = af_mix(fb[(y + j + 1) * LCD_W + x + i], RGB(255, 214, 140), 120);
      }
    }
  }
  for (int m = 0; m < nmarks; m++) {
    int mx = x + (int)((marks[m].lon + 180.0f) * w / 360.0f), my = y + (int)((90.0f - marks[m].lat) * h / 180.0f);
    af_disc(fb, mx, my, 4, marks[m].color, 70);
    af_disc(fb, mx, my, 2, marks[m].color, 255);
    if (marks[m].label) af_text(fb, mx + 6, my - 7, marks[m].label, marks[m].color, AFONT_XS);
  }
  af_rrect_frame(fb, x, y, w, h, 3, 1, C_LINE, 255);
}
