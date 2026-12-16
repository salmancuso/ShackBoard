// ShackBoard: the one screen, drawn from live data.  (ADDED: new file, 2026-12-15)
// The approved layout (shack-board-mockups/approved/01-board-main.png, test/mock.c screen_bands_slim),
// with every made-up number replaced by what the feeds and the weather actually say.
// Pure drawing into a 1024 x 600 RGB565 buffer: it runs the same on a computer, so a preview can be
// rendered from saved answers before anything is flashed (test/screen_preview.c).
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "feeds.h"
#include "wx.h"

// The header's 12 hour activity trace: the average spot count of the pulls in each hour.
#define SCREEN_HOURS 12
typedef struct {
  int64_t hour[SCREEN_HOURS];   // which hour (UTC seconds / 3600) each slot holds
  int32_t sum[SCREEN_HOURS];
  int16_t cnt[SCREEN_HOURS];
  int last;                     // the latest pull's spot count
} screen_hist_t;
void screen_hist_add(screen_hist_t *h, int64_t when, int spots);

typedef struct {
  const feeds_t *f;
  const weather_t *wx;          // may be NULL or not yet valid
  const screen_hist_t *hist;
  int64_t now;                  // UTC seconds
  int64_t uptime_s;
  const char *ip;
  const char *callsign, *grid, *place;
  bool setup;                   // the SETUP chip was tapped: show where the settings page is
} screen_in_t;

void screen_draw(uint16_t *fb, const screen_in_t *in);

// The SETUP chip, for touch: true if (x, y) is on it.
bool screen_hit_setup(int x, int y);

// Short form of a DXCC entity name for the PATHS column: "Japan" -> "JA", "United States" -> "W".
const char *screen_prefix(const char *dxcc, char *buf, int cap);
