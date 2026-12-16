// ShackBoard: which HF bands are open right now. First built for W6SAL's shack.
// Waveshare ESP32-S3-Touch-LCD-7B, 1024 x 600.
//
// CHANGED 2026-12-15: replaced the PlaneRadar / Family Board startup, which started modules this firmware
// does not have (adsb, ui, pois, cal_app, cal_dav, otd and the calendar's own alerts). The old file is in
// backups/main-20261215.c. Kept as they were: startup order, the 4 AM restart, the one minute probation,
// JSON trees in PSRAM. The real screen and the fetch tasks arrive in Round 5; until then a splash proves
// which firmware is running and shows the board's address.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "board.h"
#include "cJSON.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_timer.h"
#include "feeds.h"   // ADDED 2026-12-15 (Round 5 step 1)
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "gfx.h"
#include "net.h"
#include "nvs_flash.h"
#include "screen_task.h"   // ADDED 2026-12-16
#include "settings.h"
#include "version.h"
#include "wx.h"

// Restart at 4 AM local, if on and the board has been up at least 2 hours (so a restart at
// 4:00 can't repeat at 4:01). Pure, so it can be tested.
bool maint_restart_due(int local_hour, int64_t uptime_s, bool enabled, bool clock_ok) {
  return enabled && clock_ok && local_hour == 4 && uptime_s >= 2 * 3600;
}

static void maint_task(void *arg) {
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(30 * 1000));
    time_t now = time(NULL);
    struct tm lt;
    localtime_r(&now, &lt);
    if (maint_restart_due(lt.tm_hour, esp_timer_get_time() / 1000000, g_cfg.daily_restart, now > 1700000000)) {
      ESP_LOGI("main", "daily 4 AM restart");
      vTaskDelay(pdMS_TO_TICKS(200));
      esp_restart();
    }
  }
}

// A freshly installed update is on probation: if it crashes before this runs, the
// bootloader goes back to the previous firmware automatically.
static void confirm_task(void *arg) {
  vTaskDelay(pdMS_TO_TICKS(60 * 1000));  // a minute of running without a crash
  if (esp_ota_mark_app_valid_cancel_rollback() == ESP_OK) ESP_LOGI("main", "firmware confirmed good");
  vTaskDelete(NULL);
}

static void *psram_malloc_hook(size_t n) { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM); }

// ADDED 2026-12-15: a placeholder screen until Round 5. Redraws only the address line, and only when it changes.
static void splash_task(void *arg) {
  const uint16_t BG = RGB(9, 13, 18), TEXT = RGB(228, 236, 243), DIM = RGB(126, 142, 158), AMBER = RGB(248, 176, 72);
  uint16_t *fb = board_fb();
  gfx_fill(fb, BG);
  gfx_text_scaled(fb, 64, 200, "ShackBoard", TEXT, &F_BIG, 2);
  gfx_text(fb, 64, 280, "Firmware " SHACKBOARD_VERSION, DIM, &F_MED);
  char last[96] = "", line[96];
  for (;;) {
    if (net_setup_mode() && !net_online())
      snprintf(line, sizeof line, "Setup: join Wi-Fi %s, then open %s", net_ap_name(), net_ip());
    else if (net_online())
      snprintf(line, sizeof line, "Online at %s", net_ip());
    else
      snprintf(line, sizeof line, "Joining Wi-Fi...");
    if (strcmp(line, last)) {
      gfx_rect(fb, 64, 330, LCD_W - 128, 32, BG);
      gfx_text(fb, 64, 330, line, AMBER, &F_MED);
      snprintf(last, sizeof last, "%s", line);
    }
    vTaskDelay(pdMS_TO_TICKS(2000));
  }
}

void app_main(void) {
  esp_err_t err = nvs_flash_init();
  if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    nvs_flash_erase();
    nvs_flash_init();
  }
  settings_load();
  ESP_ERROR_CHECK(board_init());
  board_backlight(g_cfg.brightness);
  net_start();
  ESP_LOGI("main", "ShackBoard %s starting", SHACKBOARD_VERSION);   // proves which firmware is running
  cJSON_Hooks hooks = {psram_malloc_hook, free};   // JSON trees go to PSRAM, not the small internal heap
  cJSON_InitHooks(&hooks);
  wx_start();
  feeds_start();   // ADDED 2026-12-15: PSK Reporter, NOAA, NWS and the sun, in the background
  // CHANGED 2026-12-16 (Round 5 step 3b): the real screen. The splash stays as the fallback if there is
  // no PSRAM for the screen's drawing buffer.
  if (!screen_start()) xTaskCreate(splash_task, "splash", 4096, NULL, 2, NULL);
  xTaskCreate(confirm_task, "confirm", 3072, NULL, 1, NULL);
  xTaskCreate(maint_task, "maint", 3072, NULL, 1, NULL);
}
