// ADDED for the family calendar. See afont.h.
#include "afont.h"
#include <math.h>
#include <string.h>
#include "board.h"
#include "afont_data.h"

const afont_t *AFONT_XS = &AF_XS, *AFONT_S = &AF_S, *AFONT_SB = &AF_SB, *AFONT_M = &AF_M, *AFONT_L = &AF_L,
               *AFONT_XL = &AF_XL, *AFONT_CLK = &AF_CLK, *AFONT_CLKS = &AF_CLKS, *AFONT_MONO = &AF_MONO, *AFONT_MONOB = &AF_MONOB;

uint16_t af_mix(uint16_t bg, uint16_t fg, int a) {
  if (a <= 0) return bg;
  if (a >= 255) return fg;
  int br = (bg >> 11) & 31, bgc = (bg >> 5) & 63, bb = bg & 31;
  int fr = (fg >> 11) & 31, fgc = (fg >> 5) & 63, fb_ = fg & 31;
  int r = br + ((fr - br) * a) / 255, g = bgc + ((fgc - bgc) * a) / 255, b = bb + ((fb_ - bb) * a) / 255;
  return (uint16_t)((r << 11) | (g << 5) | b);
}

static const afglyph_t *find(const afont_t *f, uint32_t cp) {
  for (int i = 0; i < f->n; i++) if (f->gl[i].cp == cp) return &f->gl[i];
  return 0;
}
static uint32_t next_cp(const char **s) {  // tiny UTF-8 decoder (up to 3 bytes is all the table uses)
  const unsigned char *p = (const unsigned char *)*s;
  uint32_t c = *p++;
  if (c >= 0xE0) { c = ((c & 0x0F) << 12) | ((p[0] & 0x3F) << 6) | (p[1] & 0x3F); p += 2; }
  else if (c >= 0xC0) { c = ((c & 0x1F) << 6) | (p[0] & 0x3F); p += 1; }
  *s = (const char *)p;
  return c;
}
int af_height(const afont_t *f) { return f->height; }
int af_text_w(const char *s, const afont_t *f) {
  int w = 0;
  while (*s) { const afglyph_t *g = find(f, next_cp(&s)); if (!g) g = find(f, '?'); if (g) w += g->adv; }
  return w;
}
int af_text(uint16_t *fb, int x, int y, const char *s, uint16_t c, const afont_t *f) {
  int x0 = x, base = y + f->ascent;
  while (*s) {
    const afglyph_t *g = find(f, next_cp(&s));
    if (!g) g = find(f, '?');
    if (!g) continue;
    const uint8_t *px = f->px + g->off;
    for (int j = 0; j < g->h; j++) {
      int yy = base + g->yoff + j;
      if (yy < 0 || yy >= LCD_H) continue;
      for (int i = 0; i < g->w; i++) {
        int xx = x + g->xoff + i, a = px[j * g->w + i];
        if (!a || xx < 0 || xx >= LCD_W) continue;
        fb[yy * LCD_W + xx] = af_mix(fb[yy * LCD_W + xx], c, a);
      }
    }
    x += g->adv;
  }
  return x - x0;
}

void af_blend_rect(uint16_t *fb, int x, int y, int w, int h, uint16_t c, int alpha) {
  for (int j = y < 0 ? 0 : y; j < y + h && j < LCD_H; j++)
    for (int i = x < 0 ? 0 : x; i < x + w && i < LCD_W; i++) fb[j * LCD_W + i] = af_mix(fb[j * LCD_W + i], c, alpha);
}

// Coverage (0..255) of a pixel at (px,py) for a rounded rectangle, 1 px soft edge.
static int rr_cov(int px, int py, int w, int h, int r) {
  float cx = px + 0.5f, cy = py + 0.5f, d;
  if (cx < r && cy < r) d = hypotf(r - cx, r - cy) - r;
  else if (cx > w - r && cy < r) d = hypotf(cx - (w - r), r - cy) - r;
  else if (cx < r && cy > h - r) d = hypotf(r - cx, cy - (h - r)) - r;
  else if (cx > w - r && cy > h - r) d = hypotf(cx - (w - r), cy - (h - r)) - r;
  else return 255;
  float cov = 0.5f - d;
  return cov <= 0 ? 0 : cov >= 1 ? 255 : (int)(cov * 255);
}
void af_rrect(uint16_t *fb, int x, int y, int w, int h, int r, uint16_t c, int alpha) {
  for (int j = 0; j < h; j++) {
    int yy = y + j; if (yy < 0 || yy >= LCD_H) continue;
    for (int i = 0; i < w; i++) {
      int xx = x + i; if (xx < 0 || xx >= LCD_W) continue;
      int a = rr_cov(i, j, w, h, r) * alpha / 255;
      if (a) fb[yy * LCD_W + xx] = af_mix(fb[yy * LCD_W + xx], c, a);
    }
  }
}
void af_rrect_frame(uint16_t *fb, int x, int y, int w, int h, int r, int t, uint16_t c, int alpha) {
  for (int j = 0; j < h; j++) {
    int yy = y + j; if (yy < 0 || yy >= LCD_H) continue;
    for (int i = 0; i < w; i++) {
      int xx = x + i; if (xx < 0 || xx >= LCD_W) continue;
      int outer = rr_cov(i, j, w, h, r), inner = 0;
      if (i >= t && j >= t && i < w - t && j < h - t) inner = rr_cov(i - t, j - t, w - 2 * t, h - 2 * t, r > t ? r - t : 0);
      int a = (outer - inner) > 0 ? (outer - inner) * alpha / 255 : 0;
      if (a) fb[yy * LCD_W + xx] = af_mix(fb[yy * LCD_W + xx], c, a);
    }
  }
}
void af_disc(uint16_t *fb, int cx, int cy, int r, uint16_t c, int alpha) {
  af_rrect(fb, cx - r, cy - r, 2 * r, 2 * r, r, c, alpha);
}
