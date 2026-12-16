// ADDED for the family calendar: civil dates and the time zones that show up in calendar events.
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct { int ymd; int min; } cal_civil_t;   // local date (YYYYMMDD) and minutes after midnight

long cal_days_from_ymd(int ymd);        // days since 1970-01-01
int cal_ymd_from_days(long days);
int cal_dow(int ymd);                   // 0 = Sunday
int cal_add_days(int ymd, int days);

bool cal_tz_known(const char *tzid);
void cal_tz_set_home(const char *tzid); // the board's own zone, "America/Los_Angeles" by default
const char *cal_tz_home(void);
int64_t cal_tz_to_utc_min(const char *tzid, cal_civil_t c);          // minutes since 1970-01-01 00:00 UTC
cal_civil_t cal_tz_from_utc_min(const char *tzid, int64_t utc_min);
cal_civil_t cal_tz_convert(const char *from_tzid, cal_civil_t c, const char *to_tzid);
