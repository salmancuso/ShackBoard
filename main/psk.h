// ShackBoard: reading PSK Reporter's answer into band conditions.
// Pure logic, tested on a computer. The network side lives in psk_task.c.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PSK_BANDS 12
#define PSK_TOP_PLACES 3
#define PSK_PLACE_LEN 24
#define PSK_CAP 1519   // one answer holds about this many spots; at the cap it was cut off

// The bands, low to high. Index 0 is 160m.
extern const char *const psk_band_name[PSK_BANDS];

// ADDED 2026-12-15: where we were heard, for the map dots.
#define PSK_SQUARES 24        // squares kept in the result: the busiest
#define PSK_SQUARES_WORK 192  // squares counted while reading (139 seen in 15 minutes on CM97)

typedef struct {
  char grid[5];               // 4 character Maidenhead square, uppercase ("PM95")
  uint16_t n;                 // stations in that square that heard our grid
  uint8_t per_band[PSK_BANDS];   // the same, band by band (stops at 255)
} psk_square_t;

typedef enum { PSK_CLOSED = 0, PSK_SOME = 1, PSK_OPEN = 2 } psk_status_t;

typedef struct {
  int out;        // stations elsewhere that heard our grid
  int in;         // stations in our grid that heard elsewhere
  int best_out;   // best report of us, in dB
  int best_in;
  bool has_out_snr, has_in_snr;
  char heard_us[PSK_TOP_PLACES][PSK_PLACE_LEN];   // countries, most first
  int heard_us_n[PSK_TOP_PLACES];
  char we_heard[PSK_TOP_PLACES][PSK_PLACE_LEN];
  int we_heard_n[PSK_TOP_PLACES];
  int places_us, places_them;
  int delta;      // change in activity since the previous pull
} psk_band_t;

typedef struct {
  psk_band_t band[PSK_BANDS];
  int spots;          // spots in the answer
  int total_out, total_in;
  bool truncated;     // the answer hit PSK Reporter's cap, so the counts are low
  int64_t when;       // time(NULL) of this pull
  // ADDED 2026-12-15: where we were heard (OUT direction), busiest first after psk_end.
  psk_square_t heard_at[PSK_SQUARES];
  int heard_at_n;     // how many of heard_at[] are filled
  int squares_seen;   // distinct squares in the answer, before keeping the busiest
} psk_result_t;

// Build the query. grid may be 4 or 6 characters; the query always uses 4, because asking for
// six returns almost nothing (measured 2026-12-15: CM97bg gave 0 spots, CM97 gave 1510).
int psk_build_url(char *out, size_t cap, const char *grid, int window_seconds);

// Read one XML answer. Call psk_begin, then feed it the whole document (in pieces is fine, as it
// arrives), then psk_end. Reading it in pieces keeps a big answer out of memory all at once.
typedef struct {
  char grid4[5];
  psk_result_t r;
  char tail[512];     // a part-finished element carried over between pieces
  size_t tail_len;
  // ADDED 2026-12-15: every square that heard us, counted while reading. About 3.8 KB, so the parser
  // belongs on the heap or in a static, never on a task stack.
  psk_square_t work[PSK_SQUARES_WORK];
  int work_n;
  int work_dropped;   // squares that arrived after the table was full
} psk_parser_t;

void psk_begin(psk_parser_t *p, const char *grid);
void psk_feed(psk_parser_t *p, const char *chunk, size_t len);
void psk_end(psk_parser_t *p);

int psk_band_of(long freq_hz);                   // index into psk_band_name, or -1
psk_status_t psk_status(const psk_band_t *b);    // Open at 10 out, Some at 3 out or 10 in
int psk_activity(const psk_band_t *b);           // out counts double: being heard proves the path
int psk_best_band(const psk_result_t *r);        // the band to get on, or -1
void psk_apply_deltas(psk_result_t *now, const psk_result_t *before);
int psk_square_band(const psk_square_t *s);      // ADDED 2026-12-15: the square's busiest band, or -1
