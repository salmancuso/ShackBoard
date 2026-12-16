// ShackBoard: the band reader, tested against answers shaped like PSK Reporter's real ones.
#include <stdio.h>
#include <string.h>
#include "../main/psk.c"

#define CK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); return 1; } } while (0)

// One real element, copied from a saved answer (2026-12-15), with the callsigns kept.
static const char *REAL =
    "<receptionReports >"
    "<receptionReport receiverCallsign=\"NA6XX\" receiverLocator=\"CM97BF\" senderCallsign=\"N9MMR\" senderLocator=\"EN61JO\""
    " frequency=\"14076034\" flowStartSeconds=\"1797359730\" mode=\"FT8\" isSender=\"0\" isReceiver=\"1\""
    " senderRegion=\"Porter County, Indiana\" senderDXCC=\"United States\" senderDXCCCode=\"K\" senderDXCCLocator=\"EM47\""
    " receiverRegion=\"Santa Clara County, California\" receiverDXCC=\"United States\" senderLotwUpload=\"2026-12-12\" sNR=\"-13\" />"
    "</receptionReports>";

static void feed_all(psk_parser_t *p, const char *s) { psk_feed(p, s, strlen(s)); }

int main(void) {
  // ---- the query: always four characters
  char url[256];
  CK(psk_build_url(url, sizeof url, "CM97bg", 300) > 0);
  CK(strstr(url, "callsign=CM97") && !strstr(url, "CM97BG") && !strstr(url, "CM97bg"));
  CK(strstr(url, "modify=grid") && strstr(url, "flowStartSeconds=-300") && strstr(url, "rronly=1"));
  CK(psk_build_url(url, sizeof url, "CM9", 300) == 0);
  CK(psk_build_url(url, sizeof url, "cm97", 300) > 0 && strstr(url, "callsign=CM97"));

  // ---- bands
  CK(psk_band_of(14076034L) == 5 && !strcmp(psk_band_name[5], "20m"));
  CK(psk_band_of(7074000L) == 3 && psk_band_of(1840000L) == 0 && psk_band_of(144174000L) == 11);
  CK(psk_band_of(99999000L) == -1);

  // ---- a real element, uppercase locator, DXCC names
  psk_parser_t p;
  psk_begin(&p, "CM97bg");
  feed_all(&p, REAL);
  psk_end(&p);
  CK(p.r.spots == 1);
  CK(p.r.band[5].in == 1 && p.r.band[5].out == 0);         // CM97BF heard EN61JO
  CK(p.r.band[5].best_in == -13 && p.r.band[5].has_in_snr);
  CK(!strcmp(p.r.band[5].we_heard[0], "United States") && p.r.band[5].we_heard_n[0] == 1);

  // ---- both directions, local chatter, a missing report, places ranked
  static const char *MIX =
      "<receptionReports>"
      "<receptionReport receiverCallsign=\"JA1A\" receiverLocator=\"PM95\" senderCallsign=\"K6L\" senderLocator=\"CM97bg\""
      " frequency=\"14074000\" mode=\"FT8\" receiverDXCC=\"Japan\" sNR=\"8\" />"
      "<receptionReport receiverCallsign=\"JA2B\" receiverLocator=\"PM96\" senderCallsign=\"K6L\" senderLocator=\"CM97ab\""
      " frequency=\"14074000\" mode=\"FT8\" receiverDXCC=\"Japan\" sNR=\"3\" />"
      "<receptionReport receiverCallsign=\"VK3C\" receiverLocator=\"QF22\" senderCallsign=\"K6L\" senderLocator=\"CM97bg\""
      " frequency=\"14074000\" mode=\"FT8\" receiverDXCC=\"Australia\" />"
      "<receptionReport receiverCallsign=\"W6SAL\" receiverLocator=\"CM97bg\" senderCallsign=\"K6NEAR\" senderLocator=\"CM97xx\""
      " frequency=\"7074000\" mode=\"FT8\" sNR=\"30\" />"
      "<receptionReport receiverCallsign=\"W6SAL\" receiverLocator=\"CM97bg\" senderCallsign=\"DL4G\" senderLocator=\"JO40\""
      " frequency=\"7074000\" mode=\"FT8\" senderDXCC=\"Germany\" sNR=\"-5\" />"
      "<receptionReport receiverCallsign=\"ZZ9Z\" receiverLocator=\"AA00\" senderCallsign=\"YY8Y\" senderLocator=\"BB11\""
      " frequency=\"14074000\" mode=\"FT8\" sNR=\"1\" />"
      "</receptionReports>";
  psk_begin(&p, "CM97");
  feed_all(&p, MIX);
  psk_end(&p);
  CK(p.r.spots == 6);
  CK(p.r.band[5].out == 3 && p.r.band[5].in == 0);         // three heard our grid on 20m
  CK(p.r.band[5].best_out == 8);                            // the one with no report is ignored for best
  CK(!strcmp(p.r.band[5].heard_us[0], "Japan") && p.r.band[5].heard_us_n[0] == 2);
  CK(!strcmp(p.r.band[5].heard_us[1], "Australia"));
  CK(p.r.band[3].in == 1 && p.r.band[3].out == 0);          // CM97 to CM97 is local and counts for neither
  CK(p.r.band[3].best_in == -5);
  CK(p.r.total_out == 3 && p.r.total_in == 1);

  // ---- the case this board exists for: nothing going out, plenty coming in
  psk_band_t quiet = {0};
  quiet.in = 56;
  CK(psk_status(&quiet) == PSK_SOME);
  quiet.in = 9;
  CK(psk_status(&quiet) == PSK_CLOSED);
  psk_band_t open_b = {0};
  open_b.out = 10;
  CK(psk_status(&open_b) == PSK_OPEN);
  open_b.out = 3;
  CK(psk_status(&open_b) == PSK_SOME);

  // ---- best band, and the deltas against the previous pull
  psk_result_t now = {0}, before = {0};
  now.band[5].out = 62; now.band[5].in = 236;     // 20m, from the live run
  now.band[9].out = 69; now.band[9].in = 71;      // 10m
  now.band[6].out = 0;  now.band[6].in = 56;      // 17m
  CK(psk_best_band(&now) == 5);
  before.band[5].out = 50; before.band[5].in = 200;
  before.band[9].out = 80; before.band[9].in = 80;
  psk_apply_deltas(&now, &before);
  CK(now.band[5].delta == (62 * 2 + 236) - (50 * 2 + 200));
  CK(now.band[9].delta < 0);
  CK(now.band[6].delta == 56);
  psk_apply_deltas(&now, NULL);
  CK(now.band[5].delta == 0);

  // ---- arriving in pieces, including a split right through an element
  const char *whole = MIX;
  for (size_t cut = 1; cut < strlen(whole); cut += 7) {
    psk_parser_t q;
    psk_begin(&q, "CM97");
    psk_feed(&q, whole, cut);
    psk_feed(&q, whole + cut, strlen(whole) - cut);
    psk_end(&q);
    if (q.r.spots != 6 || q.r.band[5].out != 3 || q.r.band[3].in != 1) {
      printf("FAIL: split at %zu gave spots=%d out20=%d in40=%d\n", cut, q.r.spots, q.r.band[5].out, q.r.band[3].in);
      return 1;
    }
  }

  // ---- an empty answer, and a cut-off one
  psk_begin(&p, "CM97");
  feed_all(&p, "<receptionReports ></receptionReports>");
  psk_end(&p);
  CK(p.r.spots == 0 && !p.r.truncated && psk_best_band(&p.r) == -1);
  psk_begin(&p, "CM97");
  for (int i = 0; i < PSK_CAP; i++)
    feed_all(&p, "<receptionReport receiverCallsign=\"A\" receiverLocator=\"PM95\" senderCallsign=\"B\" senderLocator=\"CM97aa\" frequency=\"14074000\" mode=\"FT8\" sNR=\"1\" />");
  psk_end(&p);
  CK(p.r.truncated && p.r.band[5].out == PSK_CAP);

  // ---- ADDED 2026-12-15: squares that heard us, for the map dots
  psk_begin(&p, "CM97");
  feed_all(&p, MIX);
  psk_end(&p);
  CK(p.r.heard_at_n == 3 && p.r.squares_seen == 3);          // PM95, PM96, QF22 heard us; the IN spot adds none
  CK(!strcmp(p.r.heard_at[0].grid, "PM95") && !strcmp(p.r.heard_at[2].grid, "QF22"));   // ties in square order
  CK(p.r.heard_at[0].n == 1 && psk_square_band(&p.r.heard_at[0]) == 5);
  psk_begin(&p, "CM97bg");
  feed_all(&p, REAL);                                         // an IN spot only: nobody heard us
  psk_end(&p);
  CK(p.r.heard_at_n == 0 && p.r.squares_seen == 0);
  psk_begin(&p, "CM97");                                      // a locator too short to place is skipped
  feed_all(&p, "<receptionReport receiverCallsign=\"X\" receiverLocator=\"PM\" senderCallsign=\"K6L\" senderLocator=\"CM97aa\" frequency=\"14074000\" mode=\"FT8\" />");
  psk_end(&p);
  CK(p.r.band[5].out == 1 && p.r.heard_at_n == 0);

  // more squares than the working table holds: the rest are counted as seen but not kept
  static psk_parser_t big;
  psk_begin(&big, "CM97");
  for (int i = 0; i < 200; i++) {
    char el[256];
    snprintf(el, sizeof el, "<receptionReport receiverCallsign=\"X\" receiverLocator=\"%c%c%d%d\" senderCallsign=\"K6L\""
             " senderLocator=\"CM97aa\" frequency=\"7074000\" mode=\"FT8\" />", 'A' + i % 18, 'A' + (i / 18) % 18, i % 10, (i / 10) % 10);
    feed_all(&big, el);
  }
  psk_end(&big);
  CK(big.r.heard_at_n == PSK_SQUARES && big.r.squares_seen == 200 && big.work_dropped == 200 - PSK_SQUARES_WORK);

  // the real answer: 1,510 spots from CM97 at 18:35Z, 292 heard us from 139 squares (counted
  // independently in Python). Fed in network-sized pieces.
  FILE *f = fopen("test/data/psk/psk-cm97.xml", "rb");
  CK(f != NULL);
  psk_begin(&big, "CM97");
  char chunk[1460];
  size_t got;
  while ((got = fread(chunk, 1, sizeof chunk, f)) > 0) psk_feed(&big, chunk, got);
  fclose(f);
  psk_end(&big);
  CK(big.r.spots == 1510 && big.r.total_out == 292);
  CK(big.r.squares_seen == 139 && big.r.heard_at_n == PSK_SQUARES && big.work_dropped == 0);
  CK(!strcmp(big.r.heard_at[0].grid, "CN85") && big.r.heard_at[0].n == 11);   // Portland area
  CK(psk_square_band(&big.r.heard_at[0]) == 5 && big.r.heard_at[0].per_band[5] == 9);   // 9 of them on 20m
  CK(!strcmp(big.r.heard_at[1].grid, "CN87") && !strcmp(big.r.heard_at[2].grid, "FN20"));   // 9 each, square order
  CK(psk_square_band(&big.r.heard_at[2]) == 9);                                // FN20 heard us on 10m
  CK(!strcmp(big.r.heard_at[3].grid, "CM87") && psk_square_band(&big.r.heard_at[3]) == 3);   // 40m
  for (int i = 1; i < big.r.heard_at_n; i++) CK(big.r.heard_at[i].n <= big.r.heard_at[i - 1].n);

  puts("PSK TESTS PASSED");
  return 0;
}
