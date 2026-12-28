#ifdef BOARD_TOUCH349

#include "Weather.h"
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include <esp_log.h>
#include <esp_timer.h>
#include "../../../core/HttpGet.h"
#include "../../../core/net.h"
#include "../../../core/Str.h"

#include "../../../app/settings/Settings.h"
#include "../../../core/Weekday.h"

// For the city chosen on the settings page; timezone=auto also tells the clock its UTC offset (summer time included).
static std::string weatherUrl()
{
  std::shared_ptr<const settings::Data> s = settings::snapshot();  // this task is not the settings owner (F-04)
  return "http://api.open-meteo.com/v1/forecast?latitude=" + str::fmt("%.4f", s->lat) +
         "&longitude=" + str::fmt("%.4f", s->lon) +
         "&current=temperature_2m,relative_humidity_2m,wind_speed_10m,weather_code,is_day"
         "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max&timezone=auto&forecast_days=4" +
         (s->fahr ? "&temperature_unit=fahrenheit&wind_speed_unit=mph" : "");
}
#define REFRESH_MS (20 * 60 * 1000UL)
#define RETRY_MS (60 * 1000UL)

static SemaphoreHandle_t mx = nullptr;
static WeatherNow current;

static Sky skyFromCode(int code)
{
  if (code == 0) return Sky::Clear;
  if (code <= 2) return Sky::PartCloud;
  if (code == 3) return Sky::Cloud;
  if (code == 45 || code == 48) return Sky::Fog;
  if (code >= 51 && code <= 57) return Sky::Drizzle;
  if ((code >= 61 && code <= 67)) return Sky::Rain;
  if ((code >= 71 && code <= 77) || code == 85 || code == 86) return Sky::Snow;
  if (code >= 80 && code <= 82) return Sky::Shower;
  if (code >= 95) return Sky::Storm;
  return Sky::Unknown;
}

const char *Weather_SkyName(Sky s)
{
  switch (s) {
    case Sky::Clear: return T("CLEAR");
    case Sky::PartCloud: return T("PARTLY CLOUDY");
    case Sky::Cloud: return T("CLOUDY");
    case Sky::Fog: return T("FOG");
    case Sky::Drizzle: return T("DRIZZLE");
    case Sky::Rain: return T("RAIN");
    case Sky::Shower: return T("SHOWERS");
    case Sky::Snow: return T("SNOW");
    case Sky::Storm: return T("STORM");
    default: return "---";
  }
}

// Number after "key": inside the section that starts at section (e.g. "\"current\":{").
static bool numberAfter(const std::string &body, const char *section, const char *key, float &out)
{
  size_t s = body.find(section);
  if (s == std::string::npos) return false;
  size_t k = body.find(key, s + strlen(section));
  if (k == std::string::npos) return false;
  out = (float)atof(body.c_str() + k + strlen(key));
  return true;
}

// Values of a JSON array "key":[a,b,c] inside a section.
static int arrayAfter(const std::string &body, const char *section, const char *key, std::string *out, int max_n)
{
  size_t s = body.find(section);
  if (s == std::string::npos) return 0;
  size_t k = body.find(key, s);
  if (k == std::string::npos) return 0;
  size_t open = body.find('[', k), close = open == std::string::npos ? open : body.find(']', open);
  if (open == std::string::npos || close == std::string::npos) return 0;
  std::string list = str::sub(body, open + 1, close);
  int n = 0;
  size_t start = 0;
  while (n < max_n && start <= list.size()) {
    size_t comma = list.find(',', start);
    if (comma == std::string::npos) comma = list.size();
    std::string v = str::sub(list, start, comma);
    str::replaceAll(v, "\"", "");
    out[n++] = v;
    start = comma + 1;
  }
  return n;
}

static int weekdayOf(const std::string &date)  // "2026-11-19"
{
  int y = atol(str::sub(date, 0, 4).c_str()), m = atol(str::sub(date, 5, 7).c_str()), d = atol(str::sub(date, 8, 10).c_str());
  return weekday(y, m, d);
}

static bool fetch()
{
  std::string raw;
  int code = Http_Get(weatherUrl().c_str(), raw, 8000);
  if (code != 200) {
    ESP_LOGW("weather", "HTTP %d", code);
    return false;
  }
  std::string body = std::move(raw);  // one copy of the body in memory

  WeatherNow w;
  float v;
  size_t k = body.find("\"utc_offset_seconds\":");
  if (k != std::string::npos) {
    char zone[48] = "";
    size_t z = body.find("\"timezone\":\"");  // the IANA name, "Europe/Warsaw"; not "timezone_abbreviation"
    if (z != std::string::npos) {
      size_t e = body.find('"', z + 12);
      if (e != std::string::npos && e - (z + 12) < sizeof(zone)) snprintf(zone, sizeof(zone), "%.*s", (int)(e - (z + 12)), body.c_str() + z + 12);
    }
    settings::setZone(zone, atol(body.c_str() + k + 21));
  }
  const char *cur = "\"current\":{";
  if (!numberAfter(body, cur, "\"temperature_2m\":", v)) return false;
  w.temp = lroundf(v);
  if (numberAfter(body, cur, "\"relative_humidity_2m\":", v)) w.humidity = lroundf(v);
  if (numberAfter(body, cur, "\"wind_speed_10m\":", v)) w.wind = lroundf(v);
  if (numberAfter(body, cur, "\"weather_code\":", v)) w.sky = skyFromCode((int)v);
  if (numberAfter(body, cur, "\"is_day\":", v)) w.day = v > 0.5f;

  std::string dates[4], codes[4], maxes[4], mins[4], rains[4];
  const char *daily = "\"daily\":{";
  int n = arrayAfter(body, daily, "\"time\":", dates, 4);
  arrayAfter(body, daily, "\"weather_code\":", codes, 4);
  arrayAfter(body, daily, "\"temperature_2m_max\":", maxes, 4);
  int n_min = arrayAfter(body, daily, "\"temperature_2m_min\":", mins, 4);
  int n_rain = arrayAfter(body, daily, "\"precipitation_probability_max\":", rains, 4);
  for (int i = 1; i < n && i <= 3; i++) {  // tomorrow and the two days after
    w.next[i - 1].weekday = weekdayOf(dates[i]);
    w.next[i - 1].t_max = lroundf((float)atof(maxes[i].c_str()));
    if (i < n_min) w.next[i - 1].t_min = lroundf((float)atof(mins[i].c_str()));
    if (i < n_rain && rains[i] != "null") w.next[i - 1].rain = lroundf((float)atof(rains[i].c_str()));
    w.next[i - 1].sky = skyFromCode(atol(codes[i].c_str()));
  }
  w.valid = true;
  w.fetched_ms = (esp_timer_get_time() / 1000);
  xSemaphoreTake(mx, portMAX_DELAY);
  current = w;
  xSemaphoreGive(mx);
  ESP_LOGI("weather", "%d C, %s", w.temp, Weather_SkyName(w.sky));
  return true;
}

static void weatherTask(void *)
{
  for (;;) {
    if (!Net_Connected()) {
      vTaskDelay(pdMS_TO_TICKS(5000));
      continue;
    }
    uint32_t ver = settings::version();
    uint32_t wait = fetch() ? REFRESH_MS : RETRY_MS;
    int64_t t0 = (esp_timer_get_time() / 1000);
    while ((esp_timer_get_time() / 1000) - t0 < wait && settings::version() == ver) vTaskDelay(pdMS_TO_TICKS(1000));  // a new city fetches at once
  }
}

void Weather_Begin()
{
  mx = xSemaphoreCreateMutex();
  xTaskCreatePinnedToCore(weatherTask, "weather", 6144, nullptr, 1, nullptr, 0);
}

WeatherNow Weather_Get()
{
  if (!mx) return WeatherNow();
  xSemaphoreTake(mx, portMAX_DELAY);
  WeatherNow w = current;
  xSemaphoreGive(mx);
  return w;
}

#endif
