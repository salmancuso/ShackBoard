// Minimal RGB565 drawing on a 1024x600 frame buffer. Every call clips.
#pragma once
#include <stdint.h>

#define RGB(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))

typedef struct {
  const uint8_t *data;
  uint8_t w, h, bpr;  // glyph cell size, bytes per glyph row
} font_t;

extern const font_t F_SMALL;  // 8x16
extern const font_t F_MED;    // 12x24
extern const font_t F_BIG;    // 16x32

// An icon is an n x n grid of '#' (solid) and '.' (empty), drawn pointing up at 0 degrees.
typedef struct {
  uint8_t n;
  const char *px;
} icon_t;

void gfx_fill(uint16_t *fb, uint16_t c);
void gfx_rect(uint16_t *fb, int x, int y, int w, int h, uint16_t c);
void gfx_shade(uint16_t *fb, int x, int y, int w, int h);  // 50% darker, for panels over the map
void gfx_frame(uint16_t *fb, int x, int y, int w, int h, uint16_t c);
void gfx_line(uint16_t *fb, int x0, int y0, int x1, int y1, uint16_t c);
void gfx_circle(uint16_t *fb, int cx, int cy, int r, uint16_t c);
void gfx_dot(uint16_t *fb, int cx, int cy, int r, uint16_t c);
int gfx_text(uint16_t *fb, int x, int y, const char *s, uint16_t c, const font_t *f);  // returns width
int gfx_text_w(const char *s, const font_t *f);
// Text enlarged by an integer factor (each font pixel becomes a scale x scale block).
void gfx_text_scaled(uint16_t *fb, int x, int y, const char *s, uint16_t c, const font_t *f, int scale);
void gfx_icon(uint16_t *fb, int cx, int cy, const icon_t *ic, int deg, uint16_t c, uint16_t outline);
