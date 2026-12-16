// ShackBoard: one frame of night mode, rendered on a computer.  (ADDED: new file, 2026-12-16)
// 11:40 PM on 16 Dec 2026, with the squares that heard CM97 in the saved PSK answer as some of the far ends.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../main/night.h"
#include "../main/grey.h"
#include "../main/board.h"

static uint16_t base[LCD_W * LCD_H], fb[LCD_W * LCD_H];
static night_t N;
static psk_parser_t P;

int main(void) {
  setenv("TZ", "PST8PDT,M3.2.0,M11.1.0", 1);
  tzset();
  const int64_t NOW = 1797490800 + 40 * 60;   // 2026-12-16 23:40 PST (07:40Z on the 17th)
  FILE *f = fopen("test/data/psk/psk-cm97.xml", "rb");
  if (!f) { puts("run from shack-board-fw"); return 1; }
  static char buf[700000];
  size_t len = fread(buf, 1, sizeof buf - 1, f);
  fclose(f);
  psk_begin(&P, "CM97bg");
  psk_feed(&P, buf, len);
  psk_end(&P);

  night_in_t in = {.home_lat = 37.27, .home_lon = -121.875, .callsign = "W6SAL", .grid = "CM97bg", .now = NOW};
  grey_sun(NOW, &in.sun_lat, &in.sun_lon);
  night_draw_base(base, &in);
  memcpy(fb, base, sizeof fb);
  night_begin(&N, 2026, in.home_lat, in.home_lon, &P.r);
  for (int i = 0; i < 120; i++) night_step(&N, fb, base, 50);   // six seconds in: several signals in the air
  FILE *o = fopen("test/out/night.raw", "wb");
  fwrite(fb, 2, LCD_W * LCD_H, o);
  fclose(o);
  puts("wrote test/out/night.raw");
  return 0;
}
