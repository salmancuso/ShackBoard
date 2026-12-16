// RAM-backed stand-in for the flash partition API, with real flash semantics:
// erase sets bytes to 0xFF, writes can only clear bits.
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "esp_err.h"
#define ESP_PARTITION_TYPE_DATA 1
typedef struct { size_t size; uint8_t *mem; } esp_partition_t;
extern esp_partition_t g_part;
extern int g_fail_header_write;  // simulate power loss before the header lands
static inline const esp_partition_t *esp_partition_find_first(int t, int st, const char *n) { return &g_part; }
static inline esp_err_t esp_partition_read(const esp_partition_t *p, size_t off, void *d, size_t n) {
  if (off + n > p->size) return -1; memcpy(d, p->mem + off, n); return ESP_OK; }
static inline esp_err_t esp_partition_erase_range(const esp_partition_t *p, size_t off, size_t n) {
  if (off % 4096 || n % 4096 || off + n > p->size) return -1; memset(p->mem + off, 0xFF, n); return ESP_OK; }
static inline esp_err_t esp_partition_write(const esp_partition_t *p, size_t off, const void *s, size_t n) {
  if (off + n > p->size) return -1;
  if (n == 16 && g_fail_header_write) return -1;
  for (size_t i = 0; i < n; i++) p->mem[off + i] &= ((const uint8_t *)s)[i];
  return ESP_OK; }
