// Wi-Fi (or a setup hotspot), the settings web page, OTA updates, HTTPS downloads.
#pragma once
#include <stdbool.h>
#include <stddef.h>

void net_start(void);
bool net_online(void);       // joined the home network and have an IP
bool net_setup_mode(void);   // setup hotspot is running
const char *net_ip(void);    // address to show on screen
const char *net_ap_name(void);

// HTTPS GET into a PSRAM buffer, NUL-terminated. Returns length, or <0 on failure.
// The caller frees *out (also on failure; it may be NULL).
int net_get(const char *url, char **out, size_t max);

// Same, over a connection kept open between calls (one TLS handshake instead of one per
// request). A zero-initialized net_conn_t starts closed.
typedef struct {
  void *h;        // esp_http_client_handle_t
  char host[48];
} net_conn_t;
int net_get_keep(net_conn_t *c, const char *url, char **out, size_t max);
void net_conn_close(net_conn_t *c);

// The setup network's address (its own range, so it can't collide with a home router's).
#define NET_SETUP_IP "172.30.0.1"

// HTTPS GET, passing the body to cb in chunks as it arrives (no size limit, ~2 KB of RAM).
// Returns total bytes, or <0 on failure.
// CHANGED 2026-12-15: if cb returns nonzero the download stops there and counts as a success
// (the solar wind feeds are megabytes long and the answer is in the first kilobyte).
int net_stream(const char *url, int (*cb)(const char *chunk, int len, void *ctx), void *ctx);
