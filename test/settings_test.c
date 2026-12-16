// ShackBoard: settings, especially loading a save made by the Family Board firmware.  (ADDED: new file, 2026-12-15)
// A board coming from the Family Board firmware holds a version 2 save. Version 3 adds callsign and grid where version 2 had padding,
// so this proves the upgrade keeps Wi-Fi, location and place, and never reads that padding as a callsign.
#include <stdio.h>
#include <string.h>
#include "../main/settings.c"

#define CK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); return 1; } } while (0)

// The version 2 layout, exactly as backups/settings-20261215.h had it.
typedef struct {
  char ssid[33];
  char pass[65];
  char tz[48];
  char stadia[48];
  char gov[192];
  float lat, lon;
  uint8_t zoom, style, wx, brightness;
  bool crumbs, ground;
  bool trails_all;
  char place[24];
  bool daily_restart;
} settings_v2_t;

int main(void) {
  // ---- the save on the wall: version 2, with junk in every padding byte
  struct { uint32_t version; settings_v2_t s; } old;
  memset(&old, 0xAB, sizeof old);
  old.version = 2;
  strcpy(old.s.ssid, "HomeWiFi");
  strcpy(old.s.pass, "not-a-real-password");
  strcpy(old.s.tz, "PST8PDT,M3.2.0,M11.1.0");
  old.s.lat = 37.27f;
  old.s.lon = -121.87f;
  old.s.zoom = 10; old.s.style = 2; old.s.wx = 0; old.s.brightness = 100;
  old.s.crumbs = true; old.s.ground = false; old.s.trails_all = false;
  memset(old.s.place, 0, sizeof old.s.place);
  strcpy(old.s.place, "Home");
  old.s.daily_restart = true;
  CK(sizeof(settings_t) > sizeof(settings_v2_t));               // version 3 really is longer
  CK(offsetof(settings_t, callsign) >= offsetof(settings_v2_t, daily_restart) + 1);   // nothing old is overlapped
  CK(offsetof(settings_t, daily_restart) == offsetof(settings_v2_t, daily_restart));  // old fields did not move
  nvs_set_blob(0, "cfg", &old, sizeof old);

  settings_load();
  CK(!strcmp(g_cfg.ssid, "HomeWiFi") && !strcmp(g_cfg.pass, "not-a-real-password"));
  CK(!strcmp(g_cfg.tz, "PST8PDT,M3.2.0,M11.1.0"));
  CK(g_cfg.lat == 37.27f && g_cfg.lon == -121.87f);
  CK(!strcmp(g_cfg.place, "Home") && g_cfg.brightness == 100 && g_cfg.daily_restart);
  CK(g_cfg.callsign[0] == 0);              // no default callsign, and not 0xAB junk
  CK(g_cfg.grid[0] == 0);                  // empty: worked out from lat/lon
  CK(settings_configured());

  // ---- save as version 3 and load it back
  strcpy(g_cfg.callsign, "W6SAL");
  strcpy(g_cfg.grid, "CM97bg");
  strcpy(g_cfg.place, "Willow Glen, San Jose");
  settings_save();
  CK(mem_len == sizeof(uint32_t) + sizeof(settings_t));
  memset(&g_cfg, 0, sizeof g_cfg);
  settings_load();
  CK(!strcmp(g_cfg.callsign, "W6SAL") && !strcmp(g_cfg.grid, "CM97bg"));
  CK(!strcmp(g_cfg.place, "Willow Glen, San Jose") && !strcmp(g_cfg.ssid, "HomeWiFi"));

  // ---- a save from some future firmware is not trusted: defaults
  uint32_t future = 9;
  memcpy(mem_blob, &future, sizeof future);
  settings_load();
  CK(g_cfg.ssid[0] == 0 && g_cfg.callsign[0] == 0 && !strcmp(g_cfg.tz, "UTC0"));
  mem_len = 0;   // and nothing saved at all: defaults too
  settings_load();
  CK(g_cfg.callsign[0] == 0 && g_cfg.grid[0] == 0 && g_cfg.daily_restart);

  // ---- tidying the form
  char c[12], g[8];
  CK(settings_clean_callsign(" w6sal ", c, sizeof c) && !strcmp(c, "W6SAL"));
  CK(settings_clean_callsign("W6SAL/P", c, sizeof c) && !strcmp(c, "W6SAL/P"));
  CK(settings_clean_callsign("VE3/W6SAL", c, sizeof c) && !strcmp(c, "VE3/W6SAL"));
  CK(!settings_clean_callsign("SAL", c, sizeof c) && c[0] == 0);        // no digit
  CK(!settings_clean_callsign("W6", c, sizeof c));                      // too short
  CK(!settings_clean_callsign("W6SAL<b>", c, sizeof c));                // not callsign characters
  CK(!settings_clean_callsign("W6SALW6SALW6SAL", c, sizeof c));         // too long for the field
  CK(settings_clean_grid("cm97BG", g, sizeof g) && !strcmp(g, "CM97bg"));
  CK(settings_clean_grid(" CM97 ", g, sizeof g) && !strcmp(g, "CM97"));
  CK(!settings_clean_grid("CM9", g, sizeof g) && g[0] == 0);
  CK(!settings_clean_grid("ZZ97", g, sizeof g));                        // fields only go to R
  CK(!settings_clean_grid("CM97zz", g, sizeof g));                      // squares only go to x
  CK(!settings_clean_grid("CM97bg42", g, sizeof g));                    // 4 or 6 only
  CK(!settings_clean_grid("", g, sizeof g) && !settings_clean_grid(NULL, g, sizeof g));

  puts("SETTINGS TESTS PASSED");
  return 0;
}
