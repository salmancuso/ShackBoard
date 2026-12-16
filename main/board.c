#include "board.h"

#include <string.h>

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_rgb.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"

static const char *TAG = "board";

// ---- pins and panel timings (verified by esp32flight and big_plane_radar) ----
#define PIN_SDA 8
#define PIN_SCL 9
#define PIN_TOUCH_INT 4
#define PCLK_HZ (28 * 1000 * 1000)  // ~30.6 Hz refresh; higher risks image shift

// CH32V003 helper: 0x02 = pin direction, 0x03 = outputs, 0x05 = backlight PWM (inverted)
#define CH32_ADDR 0x24
#define IO_TOUCH_RST (1 << 1)
#define IO_BACKLIGHT (1 << 2)
#define IO_LCD_RST (1 << 3)
#define IO_LCD_VDD (1 << 6)

#define GT911_ADDR 0x5D

static i2c_master_dev_handle_t s_ch32, s_gt911;
static uint8_t s_ch32_out;
static esp_lcd_panel_handle_t s_panel;
static uint16_t *s_fb;

static esp_err_t ch32_write(uint8_t reg, uint8_t val) {
  uint8_t b[2] = {reg, val};
  return i2c_master_transmit(s_ch32, b, 2, 50);
}

static void ch32_out(uint8_t set, uint8_t clear) {
  s_ch32_out = (s_ch32_out | set) & ~clear;
  ch32_write(0x03, s_ch32_out);
}

static esp_err_t helper_and_touch_reset(void) {
  // GT911 picks I2C address 0x5D if INT is held low while it leaves reset.
  gpio_config_t io = {.pin_bit_mask = 1ULL << PIN_TOUCH_INT, .mode = GPIO_MODE_OUTPUT};
  gpio_config(&io);
  gpio_set_level(PIN_TOUCH_INT, 0);

  ESP_RETURN_ON_ERROR(ch32_write(0x02, 0xFF), TAG, "CH32V003 not responding at 0x24");
  s_ch32_out = 0xFF & ~(IO_TOUCH_RST | IO_BACKLIGHT | IO_LCD_RST);  // panel powered, all in reset
  ch32_write(0x03, s_ch32_out);
  vTaskDelay(pdMS_TO_TICKS(20));
  ch32_out(IO_LCD_RST, 0);
  vTaskDelay(pdMS_TO_TICKS(100));
  ch32_out(IO_TOUCH_RST, 0);
  vTaskDelay(pdMS_TO_TICKS(60));
  gpio_set_direction(PIN_TOUCH_INT, GPIO_MODE_INPUT);
  vTaskDelay(pdMS_TO_TICKS(140));
  return ESP_OK;
}

esp_err_t board_init(void) {
  i2c_master_bus_handle_t bus;
  i2c_master_bus_config_t bc = {
      .i2c_port = I2C_NUM_0,
      .sda_io_num = PIN_SDA,
      .scl_io_num = PIN_SCL,
      .clk_source = I2C_CLK_SRC_DEFAULT,
      .glitch_ignore_cnt = 7,
      .flags.enable_internal_pullup = true,
  };
  ESP_ERROR_CHECK(i2c_new_master_bus(&bc, &bus));
  i2c_device_config_t dc = {.dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = CH32_ADDR, .scl_speed_hz = 400000};
  ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &dc, &s_ch32));
  dc.device_address = GT911_ADDR;
  ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &dc, &s_gt911));
  ESP_RETURN_ON_ERROR(helper_and_touch_reset(), TAG, "helper init");

  esp_lcd_rgb_panel_config_t pc = {
      .clk_src = LCD_CLK_SRC_DEFAULT,
      .timings =
          {
              .pclk_hz = PCLK_HZ,
              .h_res = LCD_W,
              .v_res = LCD_H,
              .hsync_pulse_width = 162,
              .hsync_back_porch = 152,
              .hsync_front_porch = 48,
              .vsync_pulse_width = 45,
              .vsync_back_porch = 13,
              .vsync_front_porch = 3,
              .flags.pclk_active_neg = 1,
          },
      .data_width = 16,
      .bits_per_pixel = 16,
      .num_fbs = 1,
      .bounce_buffer_size_px = LCD_W * 20,  // two 40 KB internal buffers: more slack per refill
      .dma_burst_size = 64,
      .hsync_gpio_num = 46,
      .vsync_gpio_num = 3,
      .de_gpio_num = 5,
      .pclk_gpio_num = 7,
      .disp_gpio_num = -1,
      // B0..B4, G0..G5, R0..R4
      .data_gpio_nums = {14, 38, 18, 17, 10, 39, 0, 45, 48, 47, 21, 1, 2, 42, 41, 40},
      .flags.fb_in_psram = 1,
  };
  ESP_ERROR_CHECK(esp_lcd_new_rgb_panel(&pc, &s_panel));
  ESP_ERROR_CHECK(esp_lcd_panel_reset(s_panel));
  ESP_ERROR_CHECK(esp_lcd_panel_init(s_panel));
  void *fb;
  ESP_ERROR_CHECK(esp_lcd_rgb_panel_get_frame_buffer(s_panel, 1, &fb));
  s_fb = fb;
  memset(s_fb, 0, LCD_W * LCD_H * 2);  // black until the first frame, not PSRAM noise
  ch32_out(IO_BACKLIGHT, 0);
  ESP_LOGI(TAG, "7B ready: %dx%d, fb %p", LCD_W, LCD_H, fb);
  return ESP_OK;
}

uint16_t *board_fb(void) { return s_fb; }

static bool gt_read(uint16_t reg, uint8_t *out, size_t n) {
  uint8_t r[2] = {reg >> 8, reg & 0xFF};
  return i2c_master_transmit_receive(s_gt911, r, 2, out, n, 20) == ESP_OK;
}

bool board_touch(int *x, int *y) {
  static bool down;
  static int lx, ly;
  uint8_t st;
  if (gt_read(0x814E, &st, 1) && (st & 0x80)) {
    int n = st & 0x0F;
    uint8_t p[4];
    if (n > 0 && gt_read(0x8150, p, 4)) {
      lx = p[0] | (p[1] << 8);
      ly = p[2] | (p[3] << 8);
      down = true;
    } else {
      down = false;
    }
    uint8_t clr[3] = {0x81, 0x4E, 0};
    i2c_master_transmit(s_gt911, clr, 3, 20);
  }
  *x = lx;
  *y = ly;
  return down;
}

void board_backlight(int pct) {
  // FIXED: this used to return early for 100% ("the power-on default is full brightness"). Once night mode had
  // dimmed the panel, the morning's request for full brightness did nothing and the screen stayed dim all day.
  static bool changed;
  if (pct >= 100 && !changed) return;   // never touched: it is already at full
  if (pct > 100) pct = 100;
  if (pct < 5) pct = 5;
  changed = true;
  ch32_write(0x05, (uint8_t)((100 - pct) * 255 / 100));
}
