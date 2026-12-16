// Shack board: a tactical dark console. No scenery, every pixel carries information.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "afont.h"
#include "board.h"
#include "gfx.h"

// Ionosphere dark, shifted toward a console look
#define C_BG       RGB(9, 13, 18)
#define C_PANEL    RGB(18, 25, 35)
#define C_PANEL2   RGB(24, 33, 45)
#define C_LINE     RGB(34, 48, 64)
#define C_TEXT     RGB(228, 236, 243)
#define C_DIM      RGB(126, 142, 158)
#define C_DIM2     RGB(84, 99, 114)
#define C_OPEN     RGB(46, 214, 126)
#define C_SOME     RGB(240, 180, 48)
#define C_SHUT     RGB(70, 84, 100)
#define C_SKY      RGB(86, 196, 248)
#define C_HOT      RGB(236, 86, 72)
#define C_VIOLET   RGB(166, 134, 248)
#define C_AMBER    RGB(248, 176, 72)

void sw_panel(uint16_t *fb, int x, int y, int w, int h, const char *title, const char *right);
void sw_label(uint16_t *fb, int x, int y, const char *s);
int  sw_kv(uint16_t *fb, int x, int y, const char *label, const char *value, uint16_t vc);
void sw_chip(uint16_t *fb, int x, int y, int w, int h, const char *s, uint16_t c, bool filled);
void sw_bar(uint16_t *fb, int x, int y, int w, int h, float frac, uint16_t c, uint16_t track);
void sw_rule(uint16_t *fb, int x, int y, int w);
uint16_t sw_status_color(int stations);     // Open 10+, Some paths 3 to 9, Closed under 3
const char *sw_status_word(int stations);

// A small equirectangular world map with night shading and the greyline band.
// sun_lat and sun_lon are the point the sun is overhead. Markers are drawn as dots.
typedef struct { float lat, lon; uint16_t color; const char *label; } sw_marker_t;
void sw_worldmap(uint16_t *fb, int x, int y, int w, int h, float sun_lat, float sun_lon,
                 const sw_marker_t *marks, int nmarks);
