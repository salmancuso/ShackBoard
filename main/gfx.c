#include "gfx.h"

#include <math.h>
#include <stdlib.h>   // ADDED 2026-12-16: abs() in gfx_line; newer gcc (GitHub's runner) refuses it undeclared
#include <string.h>

#include "board.h"
#include "fonts.h"

const font_t F_SMALL = {font_8x16_data, 8, 16, 1};
const font_t F_MED = {font_12x24_data, 12, 24, 2};
const font_t F_BIG = {font_16x32_data, 16, 32, 2};

static inline void put(uint16_t *fb, int x, int y, uint16_t c) {
  if ((unsigned)x < LCD_W && (unsigned)y < LCD_H) fb[y * LCD_W + x] = c;
}

// Clip a rectangle to the screen; returns 0 if nothing is left.
static int clip(int *x, int *y, int *w, int *h) {
  if (*x < 0) { *w += *x; *x = 0; }
  if (*y < 0) { *h += *y; *y = 0; }
  if (*x + *w > LCD_W) *w = LCD_W - *x;
  if (*y + *h > LCD_H) *h = LCD_H - *y;
  return *w > 0 && *h > 0;
}

void gfx_fill(uint16_t *fb, uint16_t c) {
  if ((c >> 8) == (c & 0xFF)) {
    memset(fb, c & 0xFF, LCD_W * LCD_H * 2);
    return;
  }
  for (int i = 0; i < LCD_W * LCD_H; i++) fb[i] = c;
}

void gfx_rect(uint16_t *fb, int x, int y, int w, int h, uint16_t c) {
  if (!clip(&x, &y, &w, &h)) return;
  for (int j = 0; j < h; j++) {
    uint16_t *p = fb + (y + j) * LCD_W + x;
    for (int i = 0; i < w; i++) p[i] = c;
  }
}

void gfx_shade(uint16_t *fb, int x, int y, int w, int h) {
  if (!clip(&x, &y, &w, &h)) return;
  for (int j = 0; j < h; j++) {
    uint16_t *p = fb + (y + j) * LCD_W + x;
    for (int i = 0; i < w; i++) p[i] = (p[i] >> 1) & 0x7BEF;  // halve each channel
  }
}

void gfx_frame(uint16_t *fb, int x, int y, int w, int h, uint16_t c) {
  gfx_rect(fb, x, y, w, 1, c);
  gfx_rect(fb, x, y + h - 1, w, 1, c);
  gfx_rect(fb, x, y, 1, h, c);
  gfx_rect(fb, x + w - 1, y, 1, h, c);
}

void gfx_line(uint16_t *fb, int x0, int y0, int x1, int y1, uint16_t c) {
  int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
  int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
  int err = dx + dy;
  for (;;) {
    put(fb, x0, y0, c);
    if (x0 == x1 && y0 == y1) break;
    int e2 = 2 * err;
    if (e2 >= dy) { err += dy; x0 += sx; }
    if (e2 <= dx) { err += dx; y0 += sy; }
  }
}

void gfx_circle(uint16_t *fb, int cx, int cy, int r, uint16_t c) {
  int x = r, y = 0, err = 1 - r;
  while (x >= y) {
    put(fb, cx + x, cy + y, c); put(fb, cx - x, cy + y, c);
    put(fb, cx + x, cy - y, c); put(fb, cx - x, cy - y, c);
    put(fb, cx + y, cy + x, c); put(fb, cx - y, cy + x, c);
    put(fb, cx + y, cy - x, c); put(fb, cx - y, cy - x, c);
    y++;
    if (err < 0) err += 2 * y + 1;
    else { x--; err += 2 * (y - x) + 1; }
  }
}

void gfx_dot(uint16_t *fb, int cx, int cy, int r, uint16_t c) {
  for (int j = -r; j <= r; j++)
    for (int i = -r; i <= r; i++)
      if (i * i + j * j <= r * r) put(fb, cx + i, cy + j, c);
}

int gfx_text_w(const char *s, const font_t *f) { return (int)strlen(s) * f->w; }

int gfx_text(uint16_t *fb, int x, int y, const char *s, uint16_t c, const font_t *f) {
  int x0 = x;
  for (; *s; s++, x += f->w) {
    unsigned ch = (unsigned char)*s;
    if (ch < 32 || ch > 127) ch = '?';
    const uint8_t *g = f->data + (ch - 32) * f->h * f->bpr;
    for (int row = 0; row < f->h; row++, g += f->bpr) {
      for (int col = 0; col < f->w; col++)
        if (g[col >> 3] & (0x80 >> (col & 7))) put(fb, x + col, y + row, c);
    }
  }
  return x - x0;
}

void gfx_text_scaled(uint16_t *fb, int x, int y, const char *s, uint16_t c, const font_t *f, int scale) {
  for (; *s; s++, x += f->w * scale) {
    unsigned ch = (unsigned char)*s;
    if (ch < 32 || ch > 127) ch = '?';
    const uint8_t *g = f->data + (ch - 32) * f->h * f->bpr;
    for (int row = 0; row < f->h; row++, g += f->bpr)
      for (int col = 0; col < f->w; col++)
        if (g[col >> 3] & (0x80 >> (col & 7))) gfx_rect(fb, x + col * scale, y + row * scale, scale, scale, c);
  }
}

static inline int icon_px(const icon_t *ic, int sx, int sy) {
  return (unsigned)sx < ic->n && (unsigned)sy < ic->n && ic->px[sy * ic->n + sx] == '#';
}

void gfx_icon(uint16_t *fb, int cx, int cy, const icon_t *ic, int deg, uint16_t c, uint16_t outline) {
  // Inverse-map each destination pixel into the icon, so rotation leaves no holes.
  float a = deg * (float)M_PI / 180.0f, cs = cosf(a), sn = sinf(a);
  float half = (ic->n - 1) / 2.0f;
  int R = ic->n * 3 / 4 + 1;
  for (int dy = -R; dy <= R; dy++) {
    for (int dx = -R; dx <= R; dx++) {
      int sx = (int)lroundf(dx * cs + dy * sn + half);
      int sy = (int)lroundf(-dx * sn + dy * cs + half);
      if (icon_px(ic, sx, sy)) put(fb, cx + dx, cy + dy, c);
      else if (icon_px(ic, sx + 1, sy) || icon_px(ic, sx - 1, sy) || icon_px(ic, sx, sy + 1) || icon_px(ic, sx, sy - 1))
        put(fb, cx + dx, cy + dy, outline);
    }
  }
}
