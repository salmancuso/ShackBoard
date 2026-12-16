#pragma once
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL -1
#include <string.h>
#ifndef __APPLE__
static inline size_t strlcpy(char *d, const char *s, size_t n) { size_t l = strlen(s); if (n) { size_t c = l < n - 1 ? l : n - 1; memcpy(d, s, c); d[c] = 0; } return l; }
#endif
static inline const char *esp_err_to_name(esp_err_t e) { (void)e; return "stub"; }
