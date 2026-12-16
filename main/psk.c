// ShackBoard. See psk.h.
#include "psk.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>

const char *const psk_band_name[PSK_BANDS] = {"160m", "80m", "60m", "40m", "30m", "20m", "17m", "15m", "12m", "10m", "6m", "2m"};
static const long BAND_LO[PSK_BANDS] = {1800000L, 3500000L, 5250000L, 7000000L, 10100000L, 14000000L,
                                        18068000L, 21000000L, 24890000L, 28000000L, 50000000L, 144000000L};
static const long BAND_HI[PSK_BANDS] = {2000000L, 4000000L, 5450000L, 7300000L, 10150000L, 14350000L,
                                        18168000L, 21450000L, 24990000L, 29700000L, 54000000L, 148000000L};

int psk_band_of(long f) {
  for (int i = 0; i < PSK_BANDS; i++)
    if (f >= BAND_LO[i] && f <= BAND_HI[i]) return i;
  return -1;
}

int psk_build_url(char *out, size_t cap, const char *grid, int window) {
  char g[5] = {0};
  for (int i = 0; i < 4 && grid && grid[i]; i++) g[i] = (char)toupper((unsigned char)grid[i]);
  if (strlen(g) < 4 || window <= 0) return 0;
  return snprintf(out, cap, "https://retrieve.pskreporter.info/query?callsign=%s&modify=grid&flowStartSeconds=-%d&rronly=1", g, window);
}

psk_status_t psk_status(const psk_band_t *b) {
  if (b->out >= 10) return PSK_OPEN;
  if (b->out >= 3 || b->in >= 10) return PSK_SOME;
  return PSK_CLOSED;
}
int psk_activity(const psk_band_t *b) { return b->out * 2 + b->in; }

int psk_best_band(const psk_result_t *r) {
  int best = -1, score = 0;
  for (int i = 0; i < PSK_BANDS; i++) {
    int s = psk_activity(&r->band[i]);
    if (s > score) { score = s; best = i; }
  }
  return best;
}

void psk_apply_deltas(psk_result_t *now, const psk_result_t *before) {
  for (int i = 0; i < PSK_BANDS; i++)
    now->band[i].delta = before ? psk_activity(&now->band[i]) - psk_activity(&before->band[i]) : 0;
}

// ---------------------------------------------------------------- counting places
static void place_add(char names[][PSK_PLACE_LEN], int *counts, int *used, const char *name) {
  if (!name || !name[0]) name = "unknown";
  for (int i = 0; i < *used; i++)
    if (!strcasecmp(names[i], name)) { counts[i]++; return; }
  if (*used < PSK_TOP_PLACES) {
    snprintf(names[*used], PSK_PLACE_LEN, "%s", name);
    counts[*used] = 1;
    (*used)++;
    return;
  }
  int worst = 0;   // the list is short, so keep the three biggest and let the rest fall off
  for (int i = 1; i < PSK_TOP_PLACES; i++)
    if (counts[i] < counts[worst]) worst = i;
  if (counts[worst] <= 1) { snprintf(names[worst], PSK_PLACE_LEN, "%s", name); counts[worst] = 1; }
}

static void place_sort(char names[][PSK_PLACE_LEN], int *counts, int used) {
  for (int i = 1; i < used; i++)
    for (int j = i; j > 0 && counts[j] > counts[j - 1]; j--) {
      int c = counts[j]; counts[j] = counts[j - 1]; counts[j - 1] = c;
      char t[PSK_PLACE_LEN]; memcpy(t, names[j], PSK_PLACE_LEN);
      memcpy(names[j], names[j - 1], PSK_PLACE_LEN); memcpy(names[j - 1], t, PSK_PLACE_LEN);
    }
}

// ---------------------------------------------------------------- ADDED 2026-12-15: squares that heard us
int psk_square_band(const psk_square_t *s) {
  int best = -1, n = 0;
  for (int i = 0; i < PSK_BANDS; i++)
    if (s->per_band[i] > n) { n = s->per_band[i]; best = i; }
  return best;
}

static void square_add(psk_parser_t *p, const char *loc, int band) {
  char g[5];
  for (int i = 0; i < 4; i++) {
    if (!loc[i]) return;   // too short to place on the map
    g[i] = (char)toupper((unsigned char)loc[i]);
  }
  g[4] = 0;
  if (g[0] < 'A' || g[0] > 'R' || g[1] < 'A' || g[1] > 'R' || !isdigit((unsigned char)g[2]) || !isdigit((unsigned char)g[3])) return;
  psk_square_t *s = NULL;
  for (int i = 0; i < p->work_n; i++)
    if (!memcmp(p->work[i].grid, g, 4)) { s = &p->work[i]; break; }
  if (!s) {
    if (p->work_n >= PSK_SQUARES_WORK) { p->work_dropped++; return; }
    s = &p->work[p->work_n++];
    memcpy(s->grid, g, 5);
  }
  if (s->n < 65535) s->n++;
  if (s->per_band[band] < 255) s->per_band[band]++;
}

// Busiest first; ties in square order, so the same answer always gives the same map.
static bool square_before(const psk_square_t *a, const psk_square_t *b) {
  return a->n != b->n ? a->n > b->n : strcmp(a->grid, b->grid) < 0;
}

static void squares_finish(psk_parser_t *p) {
  for (int i = 1; i < p->work_n; i++)
    for (int j = i; j > 0 && square_before(&p->work[j], &p->work[j - 1]); j--) {
      psk_square_t t = p->work[j]; p->work[j] = p->work[j - 1]; p->work[j - 1] = t;
    }
  p->r.squares_seen = p->work_n + p->work_dropped;
  p->r.heard_at_n = p->work_n < PSK_SQUARES ? p->work_n : PSK_SQUARES;
  memcpy(p->r.heard_at, p->work, sizeof(psk_square_t) * (size_t)p->r.heard_at_n);
}

// ---------------------------------------------------------------- one <receptionReport .../>
static bool attr(const char *el, const char *name, char *out, size_t cap) {
  char needle[32];
  int n = snprintf(needle, sizeof needle, " %s=\"", name);
  const char *p = strstr(el, needle);
  if (!p) return false;
  p += n;
  const char *e = strchr(p, '"');
  if (!e) return false;
  size_t len = (size_t)(e - p);
  if (len >= cap) len = cap - 1;
  memcpy(out, p, len);
  out[len] = 0;
  return true;
}

static void report(psk_parser_t *p, const char *el) {
  char buf[64];
  long freq = attr(el, "frequency", buf, sizeof buf) ? strtol(buf, NULL, 10) : 0;
  int bi = psk_band_of(freq);
  p->r.spots++;
  if (bi < 0) return;
  char slo[16] = "", rlo[16] = "";
  attr(el, "senderLocator", slo, sizeof slo);
  attr(el, "receiverLocator", rlo, sizeof rlo);
  bool sender_here = !strncasecmp(slo, p->grid4, 4) && slo[0];
  bool receiver_here = !strncasecmp(rlo, p->grid4, 4) && rlo[0];
  if (sender_here == receiver_here) return;   // both inside is local chatter, neither is nothing to do with us
  psk_band_t *b = &p->r.band[bi];
  bool has_snr = attr(el, "sNR", buf, sizeof buf);
  int snr = has_snr ? (int)strtol(buf, NULL, 10) : 0;
  char country[PSK_PLACE_LEN] = "";
  if (sender_here) {   // somebody out there heard our grid
    b->out++;
    p->r.total_out++;
    if (has_snr && (!b->has_out_snr || snr > b->best_out)) { b->best_out = snr; b->has_out_snr = true; }
    if (!attr(el, "receiverDXCC", country, sizeof country)) snprintf(country, sizeof country, "%.2s", rlo);
    place_add(b->heard_us, b->heard_us_n, &b->places_us, country);
    square_add(p, rlo, bi);   // ADDED 2026-12-15: where it landed, for the map
  } else {             // our grid heard somebody out there
    b->in++;
    p->r.total_in++;
    if (has_snr && (!b->has_in_snr || snr > b->best_in)) { b->best_in = snr; b->has_in_snr = true; }
    if (!attr(el, "senderDXCC", country, sizeof country)) snprintf(country, sizeof country, "%.2s", slo);
    place_add(b->we_heard, b->we_heard_n, &b->places_them, country);
  }
}

void psk_begin(psk_parser_t *p, const char *grid) {
  memset(p, 0, sizeof *p);
  for (int i = 0; i < 4 && grid && grid[i]; i++) p->grid4[i] = (char)toupper((unsigned char)grid[i]);
}

// Pull out every <receptionReport ... /> as it streams past. Anything left part-finished is carried
// into the next piece, so the whole answer never has to be in memory at once.
void psk_feed(psk_parser_t *p, const char *chunk, size_t len) {
  while (len) {
    size_t room = sizeof p->tail - 1 - p->tail_len;
    size_t take = len < room ? len : room;
    memcpy(p->tail + p->tail_len, chunk, take);
    p->tail_len += take;
    p->tail[p->tail_len] = 0;
    chunk += take;
    len -= take;
    for (;;) {
      char *start = strstr(p->tail, "<receptionReport ");
      if (!start) {   // nothing started yet: keep only enough to catch a tag split across the join
        size_t keep = p->tail_len < 20 ? p->tail_len : 20;
        memmove(p->tail, p->tail + p->tail_len - keep, keep);
        p->tail_len = keep;
        p->tail[keep] = 0;
        break;
      }
      char *end = strstr(start, "/>");
      if (!end) {
        size_t keep = p->tail_len - (size_t)(start - p->tail);
        memmove(p->tail, start, keep);
        p->tail_len = keep;
        p->tail[keep] = 0;
        if (keep >= sizeof p->tail - 1) { p->tail_len = 0; p->tail[0] = 0; }   // absurdly long: drop it
        break;
      }
      *end = 0;
      report(p, start);
      size_t used = (size_t)(end + 2 - p->tail);
      memmove(p->tail, p->tail + used, p->tail_len - used);
      p->tail_len -= used;
      p->tail[p->tail_len] = 0;
    }
    if (!room) { p->tail_len = 0; p->tail[0] = 0; }
  }
}

void psk_end(psk_parser_t *p) {
  for (int i = 0; i < PSK_BANDS; i++) {
    psk_band_t *b = &p->r.band[i];
    place_sort(b->heard_us, b->heard_us_n, b->places_us);
    place_sort(b->we_heard, b->we_heard_n, b->places_them);
  }
  p->r.truncated = p->r.spots >= PSK_CAP - 20;
  squares_finish(p);   // ADDED 2026-12-15
}
