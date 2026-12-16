// ShackBoard: night mode.  (ADDED: new file, 2026-12-16)
//
// From 11 PM to 8 AM local the board shows a full-screen world map at 25% brightness: home marked with
// the callsign and grid, and signals skipping around the world in arcs (one arc per ionospheric hop).
// A touch wakes the full board at the daytime brightness for five minutes.
//
// Pure drawing and timing, tested on a computer (test/night_test.c) and previewed (sh test/preview.sh).
// The animation only ever touches small rectangles: each frame puts back the pixels under the last
// frame's dots from the base picture, then draws the new dots.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "psk.h"

#define NIGHT_FROM_HOUR 23     // 11 PM local
#define NIGHT_TO_HOUR    8     // 8 AM local
#define NIGHT_BRIGHTNESS 25    // percent
#define NIGHT_WAKE_S   300     // a touch shows the board for five minutes

bool night_hours(int local_hour);                                    // 23..7 is night
bool night_show(int local_hour, int64_t now, int64_t wake_until);    // true: show night mode, not the board

typedef struct {
  double sun_lat, sun_lon;    // where the sun is overhead (night shading and the greyline)
  double home_lat, home_lon;
  const char *callsign, *grid;
  int64_t now;                // for the clock in the corner
} night_in_t;

typedef struct { int x, y, w, h; } night_rect_t;

#define NIGHT_SIGNALS 7
#define NIGHT_TRAIL  16       // dots per signal: the head and a fading tail long enough to show the hop arcs
typedef struct {
  float ax, ay, dx, dy;       // start (pixels) and the way to the end (dx takes the short way round)
  int hops;
  float arch;                 // height of each hop's arc, pixels
  int dur_ms, t_ms;           // travel time, and how far along
  int ping_ms;                // after arriving: the ring at the far end, counting up
  int wait_ms;                // before starting: so they do not all set off together
  uint16_t color;
} night_sig_t;

typedef struct {
  uint32_t rng;
  float home_x, home_y;
  float dest_x[32], dest_y[32];   // far ends: squares that really heard us, then well-known DX places
  int ndest;
  night_sig_t s[NIGHT_SIGNALS];
  night_rect_t drawn[NIGHT_SIGNALS * (NIGHT_TRAIL + 1)];   // what the last frame drew, to put back
  int ndrawn;
} night_t;                    // about 1.5 KB: static, not on a task stack

// Pick the far ends (psk may be NULL) and launch the signals.
void night_begin(night_t *n, uint32_t seed, double home_lat, double home_lon, const psk_result_t *psk);

// The still picture everything moves over: map, night shading, greyline, home, callsign, clock.
void night_draw_base(uint16_t *base, const night_in_t *in);

// Redraw just the clock in the base picture (once a minute). *r says which rectangle to copy across.
void night_draw_clock(uint16_t *base, int64_t now, night_rect_t *r);

// One frame: put back what the last frame drew, move every signal on by dt_ms, draw them.
void night_step(night_t *n, uint16_t *fb, const uint16_t *base, int dt_ms);

// Put back everything the last frame drew (so fb matches base again).
void night_erase(night_t *n, uint16_t *fb, const uint16_t *base);

// Copy one rectangle from base to fb, clipped to the screen.
void night_copy_rect(uint16_t *fb, const uint16_t *base, night_rect_t r);
