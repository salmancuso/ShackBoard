// Weather from Open-Meteo (CC BY 4.0, no key): current conditions, 3-day outlook, air quality.
#pragma once
#include <stdbool.h>
#include <stdint.h>

enum { WXI_SUN, WXI_PARTLY, WXI_CLOUD, WXI_FOG, WXI_RAIN, WXI_SNOW, WXI_THUNDER };

typedef struct {
  bool valid;             // forecast arrived at least once
  int64_t updated;        // time(NULL) of the last forecast
  float temp, feels;      // deg F
  int humidity;           // %
  float pressure;         // inHg, sea level
  int8_t trend;           // -1 falling, 0 steady, +1 rising (last 3 hours)
  float wind, gust;       // mph
  int wind_dir;           // degrees the wind comes FROM
  float uv;
  int icon;               // WXI_*
  bool is_day;
  const char *cond;       // "Clear", "Light rain", ...
  int hi, lo;             // today, deg F
  bool aqi_valid;
  int aqi;                // US AQI
  float pm25;             // ug/m3
  struct {
    char name[4];         // "FRI"
    int icon, hi, lo, pop;  // pop = chance of precipitation, %
  } day[3];               // the next three days
  // ADDED for the family calendar: a full week and today's sun times. Appended, so existing users of weather_t are unaffected.
  int n7;                 // how many of d7[] are filled (up to 7); d7[0] is today
  struct { int ymd, icon, hi, lo, pop; } d7[7];
  char sunrise[12], sunset[12];  // today, local, "7:18 AM"
} weather_t;

void wx_start(void);
// Copies the latest weather into *out if it changed since *seq. Returns true on a copy.
bool wx_get(weather_t *out, uint32_t *seq);

// Exposed for tests.
bool wx_parse_forecast(const char *json, weather_t *w);
bool wx_parse_air(const char *json, weather_t *w);
