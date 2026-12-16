// ShackBoard. See screen_task.h.  (ADDED: new file, 2026-12-16)
//
// Draws the whole screen into a back buffer in PSRAM, then copies only the rows that changed onto the
// panel's frame buffer (board.h: a full-screen rewrite competes with the panel for PSRAM and makes the
// image jump). Redraws when the minute ticks over, when the feeds or the weather change, or on a tap.
#include "screen_task.h"
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "board.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "feeds.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "grey.h"    // ADDED 2026-12-16
#include "net.h"
#include "night.h"   // ADDED 2026-12-16
#include "screen.h"
#include "settings.h"
#include "sw_theme.h"
#include "version.h"
#include "wx.h"

static const char *TAG = "screen";
#define SETUP_CARD_S 60   // the settings card closes itself after a minute

static uint16_t *s_back;

// Copy the rows that differ from what the panel shows. Returns how many rows went across.
static int push(uint16_t *panel) {
  int rows = 0;
  for (int y = 0; y < LCD_H; y++) {
    uint16_t *a = &s_back[y * LCD_W], *b = &panel[y * LCD_W];
    if (memcmp(a, b, LCD_W * 2)) { memcpy(b, a, LCD_W * 2); rows++; }
  }
  return rows;
}

// Before there is anything to show: the same words the splash used.
static void message(const char *line) {
  for (int i = 0; i < LCD_W * LCD_H; i++) s_back[i] = C_BG;
  af_text(s_back, 64, 200, "ShackBoard", C_TEXT, AFONT_XL);
  af_text(s_back, 64, 262, "Firmware " SHACKBOARD_VERSION, C_DIM, AFONT_M);
  af_text(s_back, 64, 310, line, C_AMBER, AFONT_M);
}

// CHANGED 2026-12-16: night mode. Between NIGHT_FROM_HOUR and NIGHT_TO_HOUR (local) the board gives way to
// the night map at NIGHT_BRIGHTNESS; a touch wakes the board at the daytime brightness for NIGHT_WAKE_S and
// asks the feeds for fresh NWS and NOAA data. The previous version is in backups/screen_task-20261216.c.
enum { MODE_HOTSPOT, MODE_WAITING, MODE_BOARD, MODE_NIGHT };

static void task(void *arg) {
  static feeds_t f;              // about 6 KB each: static, not on this task's stack
  static weather_t wx;
  static screen_hist_t hist;
  static night_t night;          // about 2 KB
  uint32_t fseq = 0, wseq = 0;
  int64_t last_min = -1, last_psk = 0, setup_until = 0, wake_until = 0, night_base_next = 0;
  int64_t last_us = esp_timer_get_time();
  bool dirty = true, setup = false, was_down = false;
  int last_mode = -1, bright = -1;
  uint16_t *panel = board_fb();
  char line[96];
  for (;;) {
    int64_t now = time(NULL), us = esp_timer_get_time();
    int dt_ms = (int)((us - last_us) / 1000);
    if (dt_ms > 200) dt_ms = 200;   // after a long draw, do not let the signals jump
    last_us = us;
    if (feeds_get(&f, &fseq)) {
      dirty = true;
      if (f.psk_ok && f.psk.when != last_psk) {   // one point on the activity trace per PSK pull, night or day
        screen_hist_add(&hist, f.psk.when, f.psk.spots);
        last_psk = f.psk.when;
      }
    }
    if (wx_get(&wx, &wseq)) dirty = true;
    bool new_min = now / 60 != last_min;
    if (new_min) { last_min = now / 60; dirty = true; }

    struct tm lt;
    time_t tt = (time_t)now;
    localtime_r(&tt, &lt);
    int mode = (net_setup_mode() && !net_online()) ? MODE_HOTSPOT
             : now < 1700000000                   ? MODE_WAITING
             : night_show(lt.tm_hour, now, wake_until) ? MODE_NIGHT : MODE_BOARD;

    int x, y;
    bool down = board_touch(&x, &y);
    if (down && !was_down) {
      if (mode == MODE_NIGHT) {          // the first touch only wakes the board
        wake_until = now + NIGHT_WAKE_S;
        feeds_refresh();
        mode = MODE_BOARD;
      } else {
        if (night_hours(lt.tm_hour)) wake_until = now + NIGHT_WAKE_S;   // awake at night: each touch adds 5 minutes
        if (mode == MODE_BOARD && screen_hit_setup(x, y)) { setup = !setup; setup_until = now + SETUP_CARD_S; }
      }
      dirty = true;
    }
    was_down = down;
    if (setup && now >= setup_until) { setup = false; dirty = true; }
    if (mode != last_mode) { dirty = true; if (mode == MODE_NIGHT || last_mode == MODE_NIGHT) setup = false; }

    int want = mode == MODE_NIGHT ? NIGHT_BRIGHTNESS : g_cfg.brightness;   // 25% at night, the setting by day
    if (want != bright) { board_backlight(want); bright = want; }

    if (mode == MODE_NIGHT) {
      double hl = g_cfg.lat, ho = g_cfg.lon;
      const char *grid = f.grid[0] ? f.grid : "";
      grey_grid(grid, &hl, &ho);   // home on the map is the middle of the grid square, as on the board
      if (last_mode != MODE_NIGHT || now >= night_base_next) {   // the still picture: on entry and every 10 minutes
        int64_t t0 = esp_timer_get_time();
        night_in_t in = {.sun_lat = f.sun_lat, .sun_lon = f.sun_lon, .home_lat = hl, .home_lon = ho,
                         .callsign = g_cfg.callsign[0] ? g_cfg.callsign : "N0CALL", .grid = grid, .now = now};
        if (!f.sun_when) grey_sun(now, &in.sun_lat, &in.sun_lon);
        night_draw_base(s_back, &in);
        push(panel);
        if (last_mode != MODE_NIGHT) night_begin(&night, (uint32_t)(us ^ now), hl, ho, f.psk_ok ? &f.psk : NULL);
        night.ndrawn = 0;   // push() just repainted every changed row, dots included
        night_base_next = now + 10 * 60;
        ESP_LOGI(TAG, "night picture in %lld ms", (long long)((esp_timer_get_time() - t0) / 1000));
      } else if (new_min) {
        night_rect_t r;
        night_draw_clock(s_back, now, &r);
        night_copy_rect(panel, s_back, r);
      }
      night_step(&night, panel, s_back, dt_ms);
      last_mode = mode;
      dirty = false;
      vTaskDelay(pdMS_TO_TICKS(50));   // about 20 frames a second, and touch polled at the same rate
      continue;
    }
    last_mode = mode;

    if (dirty) {
      int64_t t0 = esp_timer_get_time();
      if (mode == MODE_HOTSPOT) {
        snprintf(line, sizeof line, "Setup: join Wi-Fi %s, then open %s", net_ap_name(), net_ip());
        message(line);
      } else if (mode == MODE_WAITING) {
        message(net_online() ? "Setting the clock..." : "Joining Wi-Fi...");
      } else {
        screen_in_t in = {.f = &f, .wx = &wx, .hist = &hist, .now = now, .uptime_s = esp_timer_get_time() / 1000000,
                          .ip = net_ip(), .callsign = g_cfg.callsign[0] ? g_cfg.callsign : "N0CALL",
                          .grid = f.grid, .place = g_cfg.place, .setup = setup};
        screen_draw(s_back, &in);
      }
      int rows = push(panel);
      ESP_LOGI(TAG, "drew in %lld ms, %d rows changed", (long long)((esp_timer_get_time() - t0) / 1000), rows);
      dirty = false;
    }
    vTaskDelay(pdMS_TO_TICKS(50));   // touch is polled 20 times a second
  }
}

bool screen_start(void) {
  s_back = heap_caps_malloc(LCD_W * LCD_H * 2, MALLOC_CAP_SPIRAM);
  if (!s_back) { ESP_LOGE(TAG, "no PSRAM for the back buffer"); return false; }
  memcpy(s_back, board_fb(), LCD_W * LCD_H * 2);   // start from what the panel shows, so the first push is a diff
  xTaskCreatePinnedToCore(task, "screen", 8192, NULL, 3, NULL, 1);
  return true;
}
