// ShackBoard. See feeds.h.  (ADDED: new file, 2026-12-15)
#include "feeds.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "net.h"
#include "settings.h"

static const char *TAG = "feeds";

#define PSK_EVERY_S     (5 * 60)
#define PSK_WINDOW_S    300          // matches the refresh: measured, a 15 minute window hit the cap
#define ALERTS_EVERY_S  (5 * 60)
#define SOLAR_EVERY_S   (15 * 60)
#define DAILY_EVERY_S   (3 * 3600)
#define SUN_EVERY_S     60
#define GREY_EVERY_S    (10 * 60)
#define SWPC "https://services.swpc.noaa.gov"

static feeds_t s_pub;                // what the screen reads
static uint32_t s_seq;
static SemaphoreHandle_t s_mtx;
static feeds_t *s_work;              // the task's own copy, in PSRAM
static psk_parser_t *s_psk;          // about 8 KB, in PSRAM
static solar_reader_t s_reader;      // about 1 KB, static
static volatile bool s_refresh;      // ADDED 2026-12-16: set by feeds_refresh(), read by the task

void feeds_refresh(void) { s_refresh = true; }   // ADDED 2026-12-16

static bool clock_ok(void) { return time(NULL) > 1700000000; }   // SNTP has set the clock

static void publish(void) {
  xSemaphoreTake(s_mtx, portMAX_DELAY);
  s_pub = *s_work;
  s_seq++;
  xSemaphoreGive(s_mtx);
}

// ---------------------------------------------------------------- PSK Reporter
static int psk_chunk(const char *chunk, int len, void *ctx) {
  psk_feed((psk_parser_t *)ctx, chunk, (size_t)len);
  return 0;   // read it all
}

static void pull_psk(int64_t now) {
  char url[200];
  if (!psk_build_url(url, sizeof url, s_work->grid, PSK_WINDOW_S)) return;
  psk_begin(s_psk, s_work->grid);
  int n = net_stream(url, psk_chunk, s_psk);
  s_work->psk_last = n;
  if (n < 0) { ESP_LOGW(TAG, "psk failed (%d)", n); return; }
  psk_end(s_psk);
  s_psk->r.when = now;
  psk_apply_deltas(&s_psk->r, s_work->psk_ok ? &s_work->psk : NULL);
  s_work->psk = s_psk->r;
  s_work->psk_ok = true;
  ESP_LOGI(TAG, "psk: %d spots, %d out, %d in, %d squares", s_psk->r.spots, s_psk->r.total_out, s_psk->r.total_in,
           s_psk->r.squares_seen);
}

// ---------------------------------------------------------------- NOAA
static int solar_chunk(const char *chunk, int len, void *ctx) {
  return solar_feed((solar_reader_t *)ctx, chunk, (size_t)len) ? 1 : 0;   // 1 hangs up early
}

// One feed into a copy, kept only if it produced its numbers, so a failed feed leaves the old ones on screen.
static bool solar_one(solar_t *s, solar_feed_t kind, const char *url, int64_t now) {
  solar_t tmp = *s;
  solar_begin(&s_reader, kind, &tmp, now);
  int n = net_stream(url, solar_chunk, &s_reader);
  if (n < 0 || !solar_end(&s_reader)) { ESP_LOGW(TAG, "solar feed %d failed (%d)", (int)kind, n); return false; }
  *s = tmp;
  return true;
}

static void pull_solar(int64_t now) {
  solar_t s = s_work->solar;
  int fail = 0;
  fail += !solar_one(&s, SOLAR_SFI, SWPC "/products/summary/10cm-flux.json", now);
  fail += !solar_one(&s, SOLAR_KP, SWPC "/products/noaa-planetary-k-index-forecast.json", now);
  fail += !solar_one(&s, SOLAR_XRAY, SWPC "/json/goes/primary/xrays-6-hour.json", now);
  fail += !solar_one(&s, SOLAR_WIND, SWPC "/json/rtsw/rtsw_wind_1m.json", now);
  fail += !solar_one(&s, SOLAR_MAG, SWPC "/json/rtsw/rtsw_mag_1m.json", now);
  s.when = now;
  s_work->solar = s;
  s_work->solar_last_fail = fail;
  ESP_LOGI(TAG, "solar: SFI %d Kp %.2f %s wind %.0f, %d failed", s.sfi, s.kp_now, s.xray_class, s.wind_speed, fail);
}

static void pull_daily(int64_t now) {
  char *body = NULL;
  solar_t s = s_work->solar;
  bool ok = true;
  if (net_get(SWPC "/text/daily-solar-indices.txt", &body, 16 * 1024) > 0) { solar_t t = s; if (solar_parse_ssn(body, &t)) s = t; else ok = false; }
  else ok = false;
  free(body);
  body = NULL;
  if (net_get(SWPC "/text/daily-geomagnetic-indices.txt", &body, 16 * 1024) > 0) { solar_t t = s; if (solar_parse_a(body, &t)) s = t; else ok = false; }
  else ok = false;
  free(body);
  s_work->solar = s;
  if (ok) s_work->solar_daily_when = now;
  ESP_LOGI(TAG, "daily: SSN %d A %d%s", s.ssn, s.a_index, ok ? "" : " (a file failed)");
}

// ---------------------------------------------------------------- NWS
static void pull_alerts(int64_t now) {
  char url[96], *body = NULL;
  if (!alerts_build_url(url, sizeof url, g_cfg.lat, g_cfg.lon)) return;
  int n = net_get(url, &body, 256 * 1024);
  s_work->alerts_last = n;
  alerts_t *a = heap_caps_malloc(sizeof *a, MALLOC_CAP_SPIRAM);
  if (n > 0 && a && alerts_parse(body, now, a)) {
    a->when = now;
    s_work->alerts = *a;
    s_work->alerts_ok = true;
    ESP_LOGI(TAG, "alerts: %d live of %d (%s)", a->n, a->seen, a->n ? a->a[0].event : "all clear");
  } else {
    ESP_LOGW(TAG, "alerts failed (%d)", n);
  }
  free(a);
  free(body);
}

// ---------------------------------------------------------------- the sun
static void work_sun(int64_t now) {
  grey_sun(now, &s_work->sun_lat, &s_work->sun_lon);
  s_work->sun_when = now;
}

static void work_grey(int64_t now) {
  grey_window(now, g_cfg.lat, g_cfg.lon, &s_work->grey);
  grey_rise_set(now, g_cfg.lat, g_cfg.lon, &s_work->rise, &s_work->set);
  s_work->grey_when = now;
}

// ---------------------------------------------------------------- the task
static void task(void *arg) {
  int64_t next_psk = 0, next_alerts = 0, next_solar = 0, next_daily = 0, next_sun = 0, next_grey = 0;
  for (;;) {
    int64_t now = time(NULL);
    if (s_refresh) { s_refresh = false; next_alerts = 0; next_solar = 0; }   // ADDED 2026-12-16: a wake-up touch
    bool changed = false;
    if (clock_ok() && (now >= next_sun)) { work_sun(now); next_sun = now + SUN_EVERY_S; changed = true; }
    // The greyline window is redone on schedule, and as soon as the current one ends.
    if (clock_ok() && (now >= next_grey || (s_work->grey.valid && now >= s_work->grey.to))) {
      work_grey(now);
      next_grey = now + GREY_EVERY_S;
      changed = true;
    }
    if (changed) publish();
    if (net_online() && clock_ok()) {
      // CHANGED 2026-12-15 (step 2): the grid from settings; blank means work it out from the saved location.
      if (g_cfg.grid[0]) snprintf(s_work->grid, sizeof s_work->grid, "%s", g_cfg.grid);
      else if (!settings_configured() || !grey_locator(g_cfg.lat, g_cfg.lon, s_work->grid)) s_work->grid[0] = 0;
      // CHANGED 2026-12-16 (public release): was a CM97bg fallback; with no grid and no location, PSK waits
      // (psk_build_url refuses an empty grid, so nothing is sent)
      if (now >= next_psk) {
        next_psk = now + PSK_EVERY_S;   // set first: a failure still waits the full 5 minutes
        pull_psk(now);
        publish();
      }
      if (now >= next_alerts) {
        pull_alerts(now);
        // CHANGED 2026-12-16 (public release): an HTTP 4xx answer (NWS does not cover this place, e.g. outside
        // the US) waits 6 hours instead of retrying every minute; network trouble still retries in a minute.
        bool refused = s_work->alerts_last <= -400 && s_work->alerts_last > -500;
        next_alerts = now + (s_work->alerts_last > 0 ? ALERTS_EVERY_S : refused ? 6 * 3600 : 60);
        publish();
      }
      if (now >= next_solar) {
        pull_solar(now);
        next_solar = now + (s_work->solar_last_fail < 5 ? SOLAR_EVERY_S : 120);
        publish();
      }
      if (now >= next_daily) {
        pull_daily(now);
        next_daily = now + (s_work->solar_daily_when == now ? DAILY_EVERY_S : 600);
        publish();
      }
    }
    vTaskDelay(pdMS_TO_TICKS(5000));
  }
}

void feeds_start(void) {
  s_mtx = xSemaphoreCreateMutex();
  s_work = heap_caps_calloc(1, sizeof *s_work, MALLOC_CAP_SPIRAM);
  s_psk = heap_caps_calloc(1, sizeof *s_psk, MALLOC_CAP_SPIRAM);
  if (!s_mtx || !s_work || !s_psk) { ESP_LOGE(TAG, "out of memory, feeds not started"); return; }
  s_work->grey.valid = false;
  // TLS handshakes run on this task's stack, so it gets room (wx.c does the same with 6 KB).
  xTaskCreatePinnedToCore(task, "feeds", 8192, NULL, 2, NULL, 0);
}

bool feeds_get(feeds_t *out, uint32_t *seq) {
  bool copied = false;
  if (!s_mtx) return false;
  xSemaphoreTake(s_mtx, portMAX_DELAY);
  if (*seq != s_seq) {
    *out = s_pub;
    *seq = s_seq;
    copied = true;
  }
  xSemaphoreGive(s_mtx);
  return copied;
}

// ---------------------------------------------------------------- /status
int feeds_status_json(char *out, size_t cap) {
  static feeds_t f;   // a static copy: about 6 KB, too big for the web server's stack
  static uint32_t seq = 0xFFFFFFFF;
  if (!s_mtx) return snprintf(out, cap, "\"feeds\":null}");
  feeds_get(&f, &seq);
  char rise[16] = "", set[16] = "", gf[16] = "", gt[16] = "", aw[32] = "";
  if (f.rise > 0) grey_clock(f.rise, rise, sizeof rise);
  if (f.set > 0) grey_clock(f.set, set, sizeof set);
  if (f.grey.valid) { grey_clock(f.grey.from, gf, sizeof gf); grey_clock(f.grey.to, gt, sizeof gt); }
  if (f.alerts.n) alerts_when(&f.alerts.a[0], time(NULL), aw, sizeof aw);
  int best = f.psk_ok ? psk_best_band(&f.psk) : -1;
  const psk_square_t *sq = f.psk.heard_at_n ? &f.psk.heard_at[0] : NULL;
  int n = snprintf(out, cap,
      "\"grid\":\"%s\","
      "\"psk\":{\"ok\":%d,\"last\":%d,\"when\":%lld,\"spots\":%d,\"out\":%d,\"in\":%d,\"truncated\":%d,"
      "\"best\":\"%s\",\"squares\":%d,\"top_square\":\"%s\",\"top_square_n\":%d},"
      "\"solar\":{\"when\":%lld,\"failed\":%d,\"sfi\":%d,\"ssn\":%d,\"a\":%d,\"kp\":%.2f,\"kp_next_max\":%.2f,"
      "\"kp_word\":\"%s\",\"xray\":\"%s\",\"wind\":%.0f,\"bz\":%.1f,\"daily_when\":%lld},"
      "\"alerts\":{\"ok\":%d,\"last\":%d,\"when\":%lld,\"n\":%d,\"top\":\"%s\",\"top_when\":\"%s\"},"
      "\"sun\":{\"lat\":%.2f,\"lon\":%.2f,\"rise\":\"%s\",\"set\":\"%s\","
      "\"greyline\":\"%s\",\"grey_from\":\"%s\",\"grey_to\":\"%s\"}}",
      f.grid,
      f.psk_ok, f.psk_last, (long long)f.psk.when, f.psk.spots, f.psk.total_out, f.psk.total_in, f.psk.truncated,
      best >= 0 ? psk_band_name[best] : "", f.psk.squares_seen, sq ? sq->grid : "", sq ? sq->n : 0,
      (long long)f.solar.when, f.solar_last_fail, f.solar.sfi, f.solar.ssn, f.solar.a_index, f.solar.kp_now,
      f.solar.kp_next_max, f.solar.kp_next_n ? solar_kp_word(f.solar.kp_next_max) : "", f.solar.xray_class,
      f.solar.wind_speed, f.solar.bz, (long long)f.solar_daily_when,
      f.alerts_ok, f.alerts_last, (long long)f.alerts.when, f.alerts.n, f.alerts.n ? f.alerts.a[0].event : "", aw,
      f.sun_lat, f.sun_lon, rise, set, f.grey.valid ? (f.grey.dawn ? "dawn" : "dusk") : "", gf, gt);
  return n;
}
