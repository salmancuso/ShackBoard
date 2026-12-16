// ADDED for the family calendar: smooth (anti-aliased) text and soft shapes on the RGB565 frame buffer.
#pragma once
#include <stdint.h>

typedef struct afont_s afont_t;
extern const afont_t *AFONT_XS, *AFONT_S, *AFONT_SB, *AFONT_M, *AFONT_L, *AFONT_XL, *AFONT_CLK, *AFONT_CLKS, *AFONT_MONO, *AFONT_MONOB;


uint16_t af_mix(uint16_t bg, uint16_t fg, int alpha);  // alpha 0..255
int af_text_w(const char *utf8, const afont_t *f);
int af_text(uint16_t *fb, int x, int y, const char *utf8, uint16_t c, const afont_t *f);  // y = top of the line; returns width
int af_height(const afont_t *f);
void af_blend_rect(uint16_t *fb, int x, int y, int w, int h, uint16_t c, int alpha);
void af_rrect(uint16_t *fb, int x, int y, int w, int h, int r, uint16_t c, int alpha);  // rounded, smooth corners
void af_rrect_frame(uint16_t *fb, int x, int y, int w, int h, int r, int t, uint16_t c, int alpha);
void af_disc(uint16_t *fb, int cx, int cy, int r, uint16_t c, int alpha);
