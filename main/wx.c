#include "wx.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "cJSON.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "net.h"
#include "settings.h"

static const char *TAG = "wx";

#define FORECAST_EVERY_S (10 * 60)
#define AIR_EVERY_S (60 * 60)

static weather_t s_w;
static uint32_t s_seq;
static SemaphoreHandle_t s_mtx;

// WMO weather codes, as Open-Meteo reports them.
static int icon_for(int code) {
  if (code == 0 || code == 1) return WXI_SUN;
  if (code == 2) return WXI_PARTLY;
  if (code == 3) return WXI_CLOUD;
  if (code == 45 || code == 48) return WXI_FOG;
  if ((code >= 71 && code <= 77) || code == 85 || code == 86) return WXI_SNOW;
  if (code >= 95) return WXI_THUNDER;
  if (code >= 51) return WXI_RAIN;  // drizzle, rain, freezing rain, showers
  return WXI_CLOUD;
}

static const char *name_for(int code) {
  switch (code) {
    case 0: return "Clear";
    case 1: return "Mostly clear";
    case 2: return "Partly cloudy";
    case 3: return "Overcast";
    case 45: case 48: return "Fog";
    case 51: case 53: case 55: return "Drizzle";
    case 56: case 57: case 66: case 67: return "Freezing rain";
    case 61: return "Light rain";
    case 63: return "Rain";
    case 65: return "Heavy rain";
    case 71: case 73: case 75: case 77: return "Snow";
    case 80: case 81: case 82: return "Showers";
    case 85: case 86: return "Snow showers";
    case 95: return "Thunderstorm";
    case 96: case 99: return "Thunder, hail";
  }
  return "Cloudy";
}

static double num(const cJSON *o, const char *k, double dflt) {
  const cJSON *v = cJSON_GetObjectItem(o, k);
  return cJSON_IsNumber(v) ? v->valuedouble : dflt;
}

static double at(const cJSON *arr, int i, double dflt) {
  const cJSON *v = cJSON_GetArrayItem(arr, i);
  return cJSON_IsNumber(v) ? v->valuedouble : dflt;
}

bool wx_parse_forecast(const char *json, weather_t *w) {
  cJSON *root = cJSON_Parse(json);
  if (!root) return false;
  const cJSON *cur = cJSON_GetObjectItem(root, "current"), *daily = cJSON_GetObjectItem(root, "daily");
  const cJSON *hourly = cJSON_GetObjectItem(root, "hourly");
  bool ok = cJSON_IsObject(cur) && cJSON_IsObject(daily) && cJSON_IsNumber(cJSON_GetObjectItem(cur, "temperature_2m"));
  if (ok) {
    w->temp = num(cur, "temperature_2m", 0);
    w->feels = num(cur, "apparent_temperature", w->temp);
    w->humidity = (int)lround(num(cur, "relative_humidity_2m", 0));
    w->pressure = num(cur, "pressure_msl", 1013.25) * 0.0295300f;  // hPa -> inHg
    w->wind = num(cur, "wind_speed_10m", 0);
    w->gust = num(cur, "wind_gusts_10m", w->wind);
    w->wind_dir = (int)lround(num(cur, "wind_direction_10m", 0));
    w->uv = num(cur, "uv_index", 0);
    int code = (int)num(cur, "weather_code", 3);
    w->icon = icon_for(code);
    w->cond = name_for(code);
    w->is_day = num(cur, "is_day", 1) != 0;
    // Pressure trend: now versus three hours ago (a change of 1 hPa or more counts).
    w->trend = 0;
    const cJSON *p = cJSON_GetObjectItem(hourly, "pressure_msl");
    int n = cJSON_GetArraySize(p);
    if (n >= 2) {
      double d = at(p, n - 1, 0) - at(p, 0, 0);
      w->trend = d >= 1.0 ? 1 : d <= -1.0 ? -1 : 0;
    }
    const cJSON *t = cJSON_GetObjectItem(daily, "time"), *code_d = cJSON_GetObjectItem(daily, "weather_code"),
                *tmax = cJSON_GetObjectItem(daily, "temperature_2m_max"),
                *tmin = cJSON_GetObjectItem(daily, "temperature_2m_min"),
                *pop = cJSON_GetObjectItem(daily, "precipitation_probability_max");
    w->hi = (int)lround(at(tmax, 0, w->temp));
    w->lo = (int)lround(at(tmin, 0, w->temp));
    static const char *const DOW[] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
    for (int i = 0; i < 3; i++) {  // tomorrow and the two days after
      const cJSON *ds = cJSON_GetArrayItem(t, i + 1);
      int y = 0, m = 0, dd = 0;
      strcpy(w->day[i].name, "---");
      if (cJSON_IsString(ds) && sscanf(ds->valuestring, "%d-%d-%d", &y, &m, &dd) == 3) {
        struct tm tmv = {.tm_year = y - 1900, .tm_mon = m - 1, .tm_mday = dd, .tm_hour = 12};
        time_t tt = mktime(&tmv);
        struct tm out;
        localtime_r(&tt, &out);
        strcpy(w->day[i].name, DOW[out.tm_wday]);
      }
      w->day[i].icon = icon_for((int)at(code_d, i + 1, 3));
      w->day[i].hi = (int)lround(at(tmax, i + 1, 0));
      w->day[i].lo = (int)lround(at(tmin, i + 1, 0));
      w->day[i].pop = (int)lround(at(pop, i + 1, 0));
    }
  }
  if (ok) {  // ADDED for the family calendar: the whole week, and sunrise/sunset for today
    const cJSON *t7 = cJSON_GetObjectItem(daily, "time"), *c7 = cJSON_GetObjectItem(daily, "weather_code"),
                *hi7 = cJSON_GetObjectItem(daily, "temperature_2m_max"), *lo7 = cJSON_GetObjectItem(daily, "temperature_2m_min"),
                *pop7 = cJSON_GetObjectItem(daily, "precipitation_probability_max"),
                *sr = cJSON_GetObjectItem(daily, "sunrise"), *ss = cJSON_GetObjectItem(daily, "sunset");
    int n = cJSON_GetArraySize(t7);
    w->n7 = n > 7 ? 7 : n;
    for (int i = 0; i < w->n7; i++) {
      const cJSON *ds = cJSON_GetArrayItem(t7, i);
      int y = 0, m = 0, dd = 0;
      w->d7[i].ymd = (cJSON_IsString(ds) && sscanf(ds->valuestring, "%d-%d-%d", &y, &m, &dd) == 3) ? y * 10000 + m * 100 + dd : 0;
      w->d7[i].icon = icon_for((int)at(c7, i, 3));
      w->d7[i].hi = (int)lround(at(hi7, i, 0));
      w->d7[i].lo = (int)lround(at(lo7, i, 0));
      w->d7[i].pop = (int)lround(at(pop7, i, 0));
    }
    w->sunrise[0] = w->sunset[0] = 0;
    const cJSON *r0 = cJSON_GetArrayItem(sr, 0), *s0 = cJSON_GetArrayItem(ss, 0);   // "2026-10-30T07:18" in the place's own time
    int hh, mm, x1, x2, x3;
    if (cJSON_IsString(r0) && sscanf(r0->valuestring, "%d-%d-%dT%d:%d", &x1, &x2, &x3, &hh, &mm) == 5)
      snprintf(w->sunrise, sizeof w->sunrise, "%d:%02d %s", hh % 12 ? hh % 12 : 12, mm, hh < 12 ? "AM" : "PM");
    if (cJSON_IsString(s0) && sscanf(s0->valuestring, "%d-%d-%dT%d:%d", &x1, &x2, &x3, &hh, &mm) == 5)
      snprintf(w->sunset, sizeof w->sunset, "%d:%02d %s", hh % 12 ? hh % 12 : 12, mm, hh < 12 ? "AM" : "PM");
  }
  cJSON_Delete(root);
  return ok;
}

bool wx_parse_air(const char *json, weather_t *w) {
  cJSON *root = cJSON_Parse(json);
  if (!root) return false;
  const cJSON *cur = cJSON_GetObjectItem(root, "current");
  bool ok = cJSON_IsObject(cur) && cJSON_IsNumber(cJSON_GetObjectItem(cur, "us_aqi"));
  if (ok) {
    w->aqi = (int)lround(num(cur, "us_aqi", 0));
    w->pm25 = num(cur, "pm2_5", 0);
  }
  cJSON_Delete(root);
  return ok;
}

static void task(void *arg) {
  int64_t next_fc = 0, next_air = 0;
  for (;;) {
    int64_t now = time(NULL);
    if (net_online() && (now >= next_fc || now >= next_air)) {
      char url[512], *body = NULL;
      weather_t w;
      xSemaphoreTake(s_mtx, portMAX_DELAY);
      w = s_w;
      xSemaphoreGive(s_mtx);
      bool changed = false;
      if (now >= next_fc) {
        snprintf(url, sizeof url,
                 "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
                 "&current=temperature_2m,apparent_temperature,relative_humidity_2m,pressure_msl,wind_speed_10m,"
                 "wind_direction_10m,wind_gusts_10m,uv_index,weather_code,is_day"
                 "&hourly=pressure_msl&past_hours=3&forecast_hours=1"
                 "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max,sunrise,sunset"
                 "&temperature_unit=fahrenheit&wind_speed_unit=mph&timezone=auto&forecast_days=7",
                 g_cfg.lat, g_cfg.lon);
        int n = net_get(url, &body, 64 * 1024);
        if (n > 0 && wx_parse_forecast(body, &w)) {
          w.valid = true;
          w.updated = now;
          changed = true;
          next_fc = now + FORECAST_EVERY_S;
        } else {
          ESP_LOGW(TAG, "forecast failed (%d)", n);
          next_fc = now + 60;  // retry soon
        }
        free(body);
        body = NULL;
      }
      if (now >= next_air) {
        snprintf(url, sizeof url,
                 "https://air-quality-api.open-meteo.com/v1/air-quality?latitude=%.4f&longitude=%.4f"
                 "&current=us_aqi,pm2_5",
                 g_cfg.lat, g_cfg.lon);
        int n = net_get(url, &body, 16 * 1024);
        if (n > 0 && wx_parse_air(body, &w)) {
          w.aqi_valid = true;
          changed = true;
          next_air = now + AIR_EVERY_S;
        } else {
          ESP_LOGW(TAG, "air quality failed (%d)", n);
          next_air = now + 5 * 60;
        }
        free(body);
      }
      if (changed) {
        xSemaphoreTake(s_mtx, portMAX_DELAY);
        s_w = w;
        s_seq++;
        xSemaphoreGive(s_mtx);
      }
    }
    vTaskDelay(pdMS_TO_TICKS(5000));
  }
}

void wx_start(void) {
  s_mtx = xSemaphoreCreateMutex();
  xTaskCreatePinnedToCore(task, "wx", 6144, NULL, 2, NULL, 0);
}

bool wx_get(weather_t *out, uint32_t *seq) {
  bool copied = false;
  if (!s_mtx) return false;  // not started yet: nothing to report (never touch a missing lock)
  xSemaphoreTake(s_mtx, portMAX_DELAY);
  if (*seq != s_seq) {
    *out = s_w;
    *seq = s_seq;
    copied = true;
  }
  xSemaphoreGive(s_mtx);
  return copied;
}
