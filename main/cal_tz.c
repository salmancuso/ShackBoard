// ADDED for the family calendar. See cal_tz.h.
// Covers the zones a family calendar plausibly meets, with the US, EU and southern-Australia DST rules.
#include "cal_tz.h"
#include <string.h>

typedef enum { DST_NONE, DST_US, DST_EU, DST_AU } dst_t;
static const struct { const char *name; int off; dst_t dst; } Z[] = {
    {"America/Los_Angeles", -480, DST_US}, {"US/Pacific", -480, DST_US}, {"America/Vancouver", -480, DST_US},
    {"America/Denver", -420, DST_US},      {"US/Mountain", -420, DST_US}, {"America/Phoenix", -420, DST_NONE},
    {"America/Chicago", -360, DST_US},     {"US/Central", -360, DST_US},  {"America/Mexico_City", -360, DST_NONE},
    {"America/New_York", -300, DST_US},    {"US/Eastern", -300, DST_US},  {"America/Toronto", -300, DST_US},
    {"America/Anchorage", -540, DST_US},   {"Pacific/Honolulu", -600, DST_NONE},
    {"UTC", 0, DST_NONE}, {"GMT", 0, DST_NONE}, {"Etc/UTC", 0, DST_NONE},
    {"Europe/London", 0, DST_EU}, {"Europe/Dublin", 0, DST_EU}, {"Europe/Lisbon", 0, DST_EU},
    {"Europe/Paris", 60, DST_EU}, {"Europe/Berlin", 60, DST_EU}, {"Europe/Madrid", 60, DST_EU}, {"Europe/Rome", 60, DST_EU},
    {"Europe/Amsterdam", 60, DST_EU}, {"Europe/Zurich", 60, DST_EU}, {"Europe/Athens", 120, DST_EU},
    {"Asia/Kolkata", 330, DST_NONE}, {"Asia/Calcutta", 330, DST_NONE}, {"Asia/Dubai", 240, DST_NONE},
    {"Asia/Singapore", 480, DST_NONE}, {"Asia/Shanghai", 480, DST_NONE}, {"Asia/Hong_Kong", 480, DST_NONE},
    {"Asia/Tokyo", 540, DST_NONE}, {"Asia/Seoul", 540, DST_NONE},
    {"Australia/Sydney", 600, DST_AU}, {"Australia/Melbourne", 600, DST_AU},
};
#define NZ (int)(sizeof Z / sizeof Z[0])

static char g_home[40] = "America/Los_Angeles";

long cal_days_from_ymd(int ymd) {  // Howard Hinnant's days_from_civil
  int y = ymd / 10000, m = ymd / 100 % 100, d = ymd % 100;
  y -= m <= 2;
  long era = (y >= 0 ? y : y - 399) / 400;
  long yoe = y - era * 400;
  long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}
int cal_ymd_from_days(long z) {
  z += 719468;
  long era = (z >= 0 ? z : z - 146096) / 146097;
  long doe = z - era * 146097;
  long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  long y = yoe + era * 400;
  long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  long mp = (5 * doy + 2) / 153;
  long d = doy - (153 * mp + 2) / 5 + 1;
  long m = mp + (mp < 10 ? 3 : -9);
  y += m <= 2;
  return (int)(y * 10000 + m * 100 + d);
}
int cal_dow(int ymd) { long d = cal_days_from_ymd(ymd); return (int)(((d + 4) % 7 + 7) % 7); }
int cal_add_days(int ymd, int days) { return cal_ymd_from_days(cal_days_from_ymd(ymd) + days); }

static int nth_sunday(int year, int month, int n) {  // n-th Sunday of a month
  int first = year * 10000 + month * 100 + 1;
  return cal_add_days(first, (7 - cal_dow(first)) % 7 + (n - 1) * 7);
}
static int last_sunday(int year, int month) {
  int next = month == 12 ? (year + 1) * 10000 + 101 : year * 10000 + (month + 1) * 100 + 1;
  int last = cal_add_days(next, -1);
  return cal_add_days(last, -cal_dow(last));
}

static const int *find_zone(const char *tzid) {
  static int idx;
  if (!tzid) return 0;
  for (int i = 0; i < NZ; i++) if (!strcmp(Z[i].name, tzid)) { idx = i; return &idx; }
  return 0;
}
bool cal_tz_known(const char *tzid) { return find_zone(tzid) != 0; }
void cal_tz_set_home(const char *tzid) { if (cal_tz_known(tzid)) { strncpy(g_home, tzid, sizeof g_home - 1); g_home[sizeof g_home - 1] = 0; } }
const char *cal_tz_home(void) { return g_home; }

static bool is_dst(int zi, int64_t utc) {
  int off = Z[zi].off;
  if (Z[zi].dst == DST_NONE) return false;
  int year = cal_ymd_from_days((long)((utc + off) / 1440 - ((utc + off) % 1440 < 0))) / 10000;
  if (Z[zi].dst == DST_US) {
    int64_t s = cal_days_from_ymd(nth_sunday(year, 3, 2)) * 1440LL + 120 - off;
    int64_t e = cal_days_from_ymd(nth_sunday(year, 11, 1)) * 1440LL + 120 - (off + 60);
    return utc >= s && utc < e;
  }
  if (Z[zi].dst == DST_EU) {
    int64_t s = cal_days_from_ymd(last_sunday(year, 3)) * 1440LL + 60;
    int64_t e = cal_days_from_ymd(last_sunday(year, 10)) * 1440LL + 60;
    return utc >= s && utc < e;
  }
  int64_t s = cal_days_from_ymd(nth_sunday(year, 10, 1)) * 1440LL + 120 - off;      // southern hemisphere: DST wraps the new year
  int64_t e = cal_days_from_ymd(nth_sunday(year, 4, 1)) * 1440LL + 180 - (off + 60);
  return utc >= s || utc < e;
}

static int zone_index(const char *tzid) {
  const int *p = find_zone(tzid);
  if (!p) p = find_zone(g_home);
  return p ? *p : 0;
}

int64_t cal_tz_to_utc_min(const char *tzid, cal_civil_t c) {
  int zi = zone_index(tzid);
  int64_t local = cal_days_from_ymd(c.ymd) * 1440LL + c.min;
  int64_t as_dst = local - (Z[zi].off + 60);
  return is_dst(zi, as_dst) ? as_dst : local - Z[zi].off;
}
cal_civil_t cal_tz_from_utc_min(const char *tzid, int64_t utc) {
  int zi = zone_index(tzid);
  int64_t local = utc + Z[zi].off + (is_dst(zi, utc) ? 60 : 0);
  long days = (long)(local / 1440), rem = (long)(local % 1440);
  if (rem < 0) { rem += 1440; days--; }
  cal_civil_t c = {cal_ymd_from_days(days), (int)rem};
  return c;
}
cal_civil_t cal_tz_convert(const char *from, cal_civil_t c, const char *to) { return cal_tz_from_utc_min(to ? to : g_home, cal_tz_to_utc_min(from ? from : g_home, c)); }
