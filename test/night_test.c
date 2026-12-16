// ShackBoard: night mode timing and the animation's bookkeeping.  (ADDED: new file, 2026-12-16)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../main/night.h"
#include "../main/board.h"

#define CK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); return 1; } } while (0)

static uint16_t base[LCD_W * LCD_H], fb[LCD_W * LCD_H];
static night_t N;

int main(void) {
  // ---- the hours: 11 PM up to (not including) 8 AM
  CK(!night_hours(22) && night_hours(23) && night_hours(0) && night_hours(3) && night_hours(7) && !night_hours(8));
  CK(!night_hours(12) && !night_hours(17));

  // ---- a touch shows the board for five minutes, then night comes back
  const int64_t T = 1797440000;
  CK(night_show(23, T, 0));                         // night, nobody touched
  CK(!night_show(23, T, T + NIGHT_WAKE_S));         // touched: the board
  CK(!night_show(2, T + NIGHT_WAKE_S - 1, T + NIGHT_WAKE_S));
  CK(night_show(2, T + NIGHT_WAKE_S, T + NIGHT_WAKE_S));   // five minutes later: night again
  CK(!night_show(9, T, 0) && !night_show(14, T, T + 999));  // daytime is always the board

  // ---- the animation: thousands of frames, everything drawn is put back exactly
  for (int i = 0; i < LCD_W * LCD_H; i++) base[i] = (uint16_t)(i * 2654435761u >> 16);   // a busy pattern
  memcpy(fb, base, sizeof fb);
  night_begin(&N, 12345, 37.27, -121.875, NULL);
  CK(N.ndest >= 20);                                // the well-known places, with no PSK data yet
  int busy_frames = 0, max_drawn = 0;
  for (int f = 0; f < 4000; f++) {                  // 200 seconds at 20 frames a second
    night_step(&N, fb, base, 50);
    if (N.ndrawn) busy_frames++;
    if (N.ndrawn > max_drawn) max_drawn = N.ndrawn;
    for (int i = 0; i < NIGHT_SIGNALS; i++) {
      CK(N.s[i].hops >= 1 && N.s[i].hops <= 4);
      CK(N.s[i].dx >= -LCD_W / 2 && N.s[i].dx <= LCD_W / 2);   // always the short way round
    }
  }
  CK(busy_frames > 3800);                           // signals are nearly always in the air
  CK(max_drawn <= NIGHT_SIGNALS * (NIGHT_TRAIL + 1));
  CK(memcmp(fb, base, sizeof fb) != 0);             // the last frame drew something
  night_erase(&N, fb, base);
  CK(memcmp(fb, base, sizeof fb) == 0);             // and erasing leaves exactly the base picture

  // ---- the same seed gives the same night (so a preview matches what the board would do)
  night_t a, b;
  night_begin(&a, 99, 37.27, -121.875, NULL);
  night_begin(&b, 99, 37.27, -121.875, NULL);
  CK(!memcmp(&a, &b, sizeof a));

  // ---- squares that really heard us become far ends; next door does not
  static psk_result_t r;
  memset(&r, 0, sizeof r);
  r.heard_at_n = 3;
  snprintf(r.heard_at[0].grid, 5, "PM95");   // Tokyo
  snprintf(r.heard_at[1].grid, 5, "CM97");   // home: no arc to see
  snprintf(r.heard_at[2].grid, 5, "JO40");   // Frankfurt
  night_begin(&N, 7, 37.27, -121.875, &r);
  CK(N.ndest == 2 + 30);
  CK(N.dest_x[0] > 900 && N.dest_x[1] > 500 && N.dest_x[1] < 560);

  // ---- copying a rectangle that hangs off the screen is clipped, not a crash
  night_copy_rect(fb, base, (night_rect_t){-20, -20, 60, 60});
  night_copy_rect(fb, base, (night_rect_t){LCD_W - 10, LCD_H - 10, 50, 50});
  night_copy_rect(fb, base, (night_rect_t){5000, 5000, 10, 10});

  puts("NIGHT TESTS PASSED");
  return 0;
}
