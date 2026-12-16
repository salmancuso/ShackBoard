// ShackBoard tests: a stand-in for the board's settings storage that keeps one blob in memory.
// (ADDED 2026-12-15) Used only by settings_test.c; the other tests use test/stub/nvs.h, which stores nothing.
#pragma once
#include <stddef.h>
#include <string.h>
#include "esp_err.h"
typedef int nvs_handle_t;
#define NVS_READONLY 0
#define NVS_READWRITE 1
static unsigned char mem_blob[1024];
static size_t mem_len;   // 0 means nothing saved
static inline esp_err_t nvs_open(const char *n, int m, nvs_handle_t *h) { (void)n; (void)m; *h = 1; return 0; }
static inline esp_err_t nvs_get_blob(nvs_handle_t h, const char *k, void *v, size_t *l) {
  (void)h; (void)k;
  if (!mem_len) return -1;
  if (*l < mem_len) return -1;   // like the real one: the caller's buffer must fit
  memcpy(v, mem_blob, mem_len);
  *l = mem_len;
  return 0;
}
static inline esp_err_t nvs_set_blob(nvs_handle_t h, const char *k, const void *v, size_t l) {
  (void)h; (void)k;
  if (l > sizeof mem_blob) return -1;
  memcpy(mem_blob, v, l);
  mem_len = l;
  return 0;
}
static inline esp_err_t nvs_commit(nvs_handle_t h) { (void)h; return 0; }
static inline void nvs_close(nvs_handle_t h) { (void)h; }
