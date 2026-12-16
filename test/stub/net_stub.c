// Network stand-in: serves test tiles for Stadia URLs and counts downloads.
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
bool g_online = true, g_setup = false;
int g_downloads = 0, g_oversize = 0;
bool net_online(void) { return g_online; }
bool net_setup_mode(void) { return g_setup; }
const char *net_ip(void) { return g_setup ? "192.168.4.1" : "192.168.1.73"; }
const char *net_ap_name(void) { return "PlaneRadar-3F2A"; }
int g_rain_downloads = 0;
const char *g_rain_override;  // when set, every radar tile is this file
int g_loop_mode, g_loop_next;
int g_past_form_ok = 0;  // which past-frame address form the fake IEM answers (0 or 1)  // radar-loop fixture; g_loop_next: a new 5-minute frame has arrived
int slurp_to(const char *p, char **out) {
  FILE *f = fopen(p, "rb"); if (!f) return -404;
  fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f);
  char *b = malloc(n + 1); if (fread(b, 1, n, f) != (size_t)n) {} fclose(f); b[n] = 0; *out = b; return (int)n;
}
const char *g_feed_json;      // what the fake adsb.lol returns (NULL = HTTP 500)
int g_asked_adsblol, g_asked_airplanes, g_adsblol_429;
int net_get(const char *url, char **out, size_t max) {
  *out = NULL;
  if (strstr(url, "://api.airplanes.live/")) { g_asked_airplanes++; return -403; }   // refuses, like in 2026
  if (strstr(url, "://api.adsb.lol/")) {
    g_asked_adsblol++;
    if (g_adsblol_429) return -429;
    if (!g_feed_json) return -500;
    *out = strdup(g_feed_json); return (int)strlen(g_feed_json);
  }
  int rz, rx, ry, mins = 0, form = -1;
  const char *iem = "https://mesonet.agron.iastate.edu/cache/tile.py/1.0.0/nexrad-n0q-900913";
  const char *iem2 = "https://mesonet.agron.iastate.edu/c/tile.py/1.0.0/nexrad-n0q-m";
  if (!strncmp(url, iem2, strlen(iem2)) && sscanf(url + strlen(iem2), "%dm/%d/%d/%d.png", &mins, &rz, &rx, &ry) == 4) form = 1;
  else if (!strncmp(url, iem, strlen(iem)) && sscanf(url + strlen(iem), "-m%dm/%d/%d/%d.png", &mins, &rz, &rx, &ry) == 4) form = 0;
  else if (!strncmp(url, iem, strlen(iem)) && sscanf(url + strlen(iem), "/%d/%d/%d.png", &rz, &rx, &ry) == 3) form = 2;  // latest
  if (form >= 0) {
    if (form < 2 && form != g_past_form_ok) { g_rain_downloads++; return -404; }  // this server lacks that form
    if (g_loop_mode) {  // the radar-loop fixture: a storm drifting east over tile 8/41/99
      g_rain_downloads++;
      if (rz == 8 && rx == 41 && ry == 99) {
        char lp[80];
        if (g_loop_next && mins == 0) snprintf(lp, sizeof lp, "fixtures/rain/loop_8_41_99_next.png");
        else snprintf(lp, sizeof lp, "fixtures/rain/loop_8_41_99_m%02d.png", mins);
        return slurp_to(lp, out);
      }
      return slurp_to("fixtures/rain/dry.png", out);
    }
    g_rain_downloads++;
    if (g_rain_override) return slurp_to(g_rain_override, out);
    char p[80]; snprintf(p, sizeof p, "fixtures/rain/%d_%d_%d.png", rz, rx, ry);
    int n = slurp_to(p, out);
    return n > 0 ? n : slurp_to("fixtures/rain/dry.png", out);   // IEM returns an empty tile where it is dry
  }
  int z, x, y; char style[40], key[40];
  if (sscanf(url, "https://tiles.stadiamaps.com/tiles/%39[^/]/%d/%d/%d.png?api_key=%39s", style, &z, &x, &y, key) != 5) return -1;
  g_downloads++;
  if (!strcmp(key, "bad")) return -401;
  char p[96]; snprintf(p, sizeof p, "fixtures/tiles/%d_%d_%d_%d.png", z, x, y, strstr(style, "dark") != NULL);
  FILE *f = fopen(p, "rb"); if (!f) return -404;
  fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f);
  size_t pad = g_oversize == 1 ? 40000 : g_oversize == 2 ? 70000 : 0;  // dense tile; too big for any slot run
  char *b = malloc(n + pad + 1); if (fread(b, 1, n, f) != (size_t)n) {} fclose(f);
  memset(b + n, 0, pad); b[n + pad] = 0; *out = b;
  return (int)(n + pad);
}
int net_stream(const char *url, int (*cb)(const char *, int, void *), void *ctx) { return -1; }

typedef struct { void *h; char host[48]; } net_conn_t;
int net_get_keep(net_conn_t *c, const char *url, char **out, size_t max) { return net_get(url, out, max); }
void net_conn_close(net_conn_t *c) {}
