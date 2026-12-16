// All user settings, stored as one blob in NVS.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { STYLE_DARK, STYLE_LIGHT, STYLE_AUTO };
enum { WX_NONE, WX_RAIN, WX_CLOUDS, WX_BOTH };

typedef struct {
  char ssid[33];
  char pass[65];
  char tz[48];         // POSIX TZ, e.g. "PST8PDT,M3.2.0,M11.1.0"
  char stadia[48];     // Stadia Maps API key
  char gov[192];       // comma-separated callsign / registration prefixes shown red
  float lat, lon;      // home
  uint8_t zoom;        // map zoom level, ZOOM_MIN..ZOOM_MAX
  uint8_t style;       // STYLE_*
  uint8_t wx;          // WX_* overlay on the plane screen
  uint8_t brightness;  // 5..100
  bool crumbs;         // gold path behind the aircraft you tap
  bool ground;         // show aircraft on the ground
  // New fields go at the END: settings saved by older firmware still load (see settings_load).
  bool trails_all;     // dot trails behind every aircraft
  char place[24];      // shown on the weather screen, e.g. "San Jose"
  bool daily_restart;  // restart at 4 AM local (settings version 2)
  // ADDED 2026-12-15 (settings version 3): ShackBoard
  char callsign[12];   // shown in the header, e.g. "W6SAL"
  char grid[8];        // 4 or 6 character locator, e.g. "CM97bg"; empty means work it out from lat/lon
} settings_t;

#define ZOOM_MIN 7
#define ZOOM_MAX 12

extern settings_t g_cfg;

void settings_load(void);
void settings_save(void);
bool settings_configured(void);  // Wi-Fi and home location set

// ADDED 2026-12-15: tidy what someone typed on the settings page. Both return false (and leave out
// empty) for something that is not a callsign or a locator.
bool settings_clean_callsign(const char *in, char *out, size_t cap);   // " w6sal " -> "W6SAL"
bool settings_clean_grid(const char *in, char *out, size_t cap);       // "cm97BG" -> "CM97bg"
