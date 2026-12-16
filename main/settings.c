#include "settings.h"

#include <stddef.h>
#include <string.h>

#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"

// Version 2 added daily_restart. It sits in what was a padding byte in version 1 saves, so
// the version number is what tells a deliberate "off" from leftover junk.
// Version 3 (ADDED 2026-12-15) added callsign and grid, right after the last byte of a version 2
// save (measured: version 2 is 428 bytes, callsign starts at 428). A version 1 or 2 save still gets
// them reset to defaults by version number, in case a compiler ever pads the old layout differently.
#define CFG_VERSION 3

settings_t g_cfg;

typedef struct {
  uint32_t version;
  settings_t s;
} blob_t;

static void defaults(void) {
  memset(&g_cfg, 0, sizeof g_cfg);
  strcpy(g_cfg.tz, "UTC0");
  g_cfg.zoom = 10;
  g_cfg.style = STYLE_AUTO;
  g_cfg.wx = WX_NONE;
  g_cfg.brightness = 100;
  g_cfg.crumbs = true;
  g_cfg.daily_restart = true;
  // CHANGED 2026-12-16 (public release): no default callsign; the owner sets theirs on the settings page.
}

void settings_load(void) {
  defaults();
  nvs_handle_t h;
  if (nvs_open("radar", NVS_READONLY, &h) != ESP_OK) return;
  // Settings saved by older firmware are shorter (fields are only ever appended), so
  // copy whatever was saved and leave the newer fields at their defaults.
  blob_t b;
  size_t len = sizeof b, saved = sizeof(settings_t);  // settings bytes actually loaded
  size_t oldest = offsetof(blob_t, s) + offsetof(settings_t, trails_all);
  bool loaded = nvs_get_blob(h, "cfg", &b, &len) == ESP_OK && len >= oldest && len <= sizeof b &&
                b.version >= 1 && b.version <= CFG_VERSION;   // CHANGED 2026-12-15: was 1 or 2 only
  if (loaded) memcpy(&g_cfg, &b.s, saved = len - offsetof(blob_t, s));
  nvs_close(h);
  if (!loaded || b.version < 2) g_cfg.daily_restart = true;  // never deliberately set: the default
  // A save from older firmware is shorter. Its tail can hold padding bytes that now overlap
  // newer fields, so any field not wholly inside the saved bytes goes back to its default.
  if (saved < offsetof(settings_t, place) + sizeof g_cfg.place) memset(g_cfg.place, 0, sizeof g_cfg.place);
  g_cfg.place[sizeof g_cfg.place - 1] = 0;  // and a stored name is always terminated
  if (g_cfg.zoom < ZOOM_MIN || g_cfg.zoom > ZOOM_MAX) g_cfg.zoom = 10;
  if (g_cfg.wx > WX_RAIN) g_cfg.wx = WX_RAIN;  // clouds were retired: any old weather choice now means rain
  // trails_all took over a padding byte of the version 1 layout (same 408-byte blob), so
  // settings saved before it existed may hold junk there. Only a clean 1 means "on".
  uint8_t t;
  memcpy(&t, &g_cfg.trails_all, 1);
  g_cfg.trails_all = t == 1;
  memcpy(&t, &g_cfg.daily_restart, 1);
  g_cfg.daily_restart = t != 0;  // any stored non-zero is "on"; version 1 saves were set above
  // ADDED 2026-12-15 (version 3): older saves never set these, and their padding overlaps them.
  if (!loaded || b.version < 3) {
    g_cfg.callsign[0] = 0;   // CHANGED 2026-12-16: was "W6SAL"
    g_cfg.grid[0] = 0;
  }
  g_cfg.callsign[sizeof g_cfg.callsign - 1] = 0;   // a stored string is always terminated
  g_cfg.grid[sizeof g_cfg.grid - 1] = 0;
}

// ---------------------------------------------------------------- ADDED 2026-12-15: tidying the form
bool settings_clean_callsign(const char *in, char *out, size_t cap) {
  size_t n = 0;
  out[0] = 0;
  if (!in) return false;
  for (; *in && n + 1 < cap; in++) {
    char c = *in;
    if (c == ' ' || c == '\t') continue;
    if (c >= 'a' && c <= 'z') c = (char)(c - 32);
    if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '/')) { out[0] = 0; return false; }
    out[n++] = c;
  }
  out[n] = 0;
  if (*in) { out[0] = 0; return false; }   // too long to fit
  bool digit = false;
  for (size_t i = 0; i < n; i++) digit |= out[i] >= '0' && out[i] <= '9';
  if (n < 3 || !digit) { out[0] = 0; return false; }   // every callsign has a digit
  return true;
}

bool settings_clean_grid(const char *in, char *out, size_t cap) {
  char g[8] = {0};
  size_t n = 0;
  out[0] = 0;
  if (!in || cap < 7) return false;
  for (; *in && n < 7; in++)
    if (*in != ' ' && *in != '\t') g[n++] = *in;
  if (*in || (n != 4 && n != 6)) return false;
  for (int i = 0; i < 2; i++) {
    char c = g[i] >= 'a' && g[i] <= 'z' ? (char)(g[i] - 32) : g[i];
    if (c < 'A' || c > 'R') return false;
    g[i] = c;
  }
  if (g[2] < '0' || g[2] > '9' || g[3] < '0' || g[3] > '9') return false;
  for (size_t i = 4; i < n; i++) {
    char c = g[i] >= 'A' && g[i] <= 'Z' ? (char)(g[i] + 32) : g[i];
    if (c < 'a' || c > 'x') return false;
    g[i] = c;
  }
  memcpy(out, g, n + 1);
  return true;
}

void settings_save(void) {
  nvs_handle_t h;
  if (nvs_open("radar", NVS_READWRITE, &h) != ESP_OK) return;
  blob_t b = {CFG_VERSION, g_cfg};
  nvs_set_blob(h, "cfg", &b, sizeof b);
  nvs_commit(h);
  nvs_close(h);
}

bool settings_configured(void) { return g_cfg.ssid[0] && (g_cfg.lat != 0 || g_cfg.lon != 0); }
