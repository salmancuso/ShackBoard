// Waveshare ESP32-S3-Touch-LCD-7B: 1024x600 RGB panel, GT911 touch,
// CH32V003 helper MCU (I2C 0x24) for resets, panel power and backlight.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#define LCD_W 1024
#define LCD_H 600

esp_err_t board_init(void);

// The one frame buffer the panel scans out. Draw into it directly: in bounce-buffer
// mode the driver reads it through the CPU cache, so changes show up on their own.
// Keep writes small (dirty rectangles). A full-screen rewrite competes with the
// panel for PSRAM bandwidth and makes the image jump.
uint16_t *board_fb(void);

// Touch: returns true while a finger is down, with its screen position.
bool board_touch(int *x, int *y);

// 5..100. At 100 the helper's PWM is left untouched (full on, no PWM flicker).
void board_backlight(int pct);
