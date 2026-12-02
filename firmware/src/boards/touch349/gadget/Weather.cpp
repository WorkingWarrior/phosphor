#ifdef BOARD_TOUCH349

#include "Weather.h"
#include <esp_log.h>
#include <esp_timer.h>
#include "../../../core/HttpGet.h"
#include "../../../core/net.h"

#include "Settings.h"

// For the city chosen on the settings page; timezone=auto also tells the clock its UTC offset (summer time included).
static String weatherUrl()
{
  return "http://api.open-meteo.com/v1/forecast?latitude=" + String(settings::lat(), 4) +
         "&longitude=" + String(settings::lon(), 4) +
         "&current=temperature_2m,relative_humidity_2m,wind_speed_10m,weather_code,is_day"
         "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max&timezone=auto&forecast_days=4" +
         (settings::fahrenheit() ? "&temperature_unit=fahrenheit&wind_speed_unit=mph" : "");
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
static bool numberAfter(const String &body, const char *section, const char *key, float &out)
{
  int s = body.indexOf(section);
  if (s < 0) return false;
  int k = body.indexOf(key, s + strlen(section));
  if (k < 0) return false;
  out = body.substring(k + strlen(key)).toFloat();
  return true;
}

// Values of a JSON array "key":[a,b,c] inside a section.
static int arrayAfter(const String &body, const char *section, const char *key, String *out, int max_n)
{
  int s = body.indexOf(section);
  if (s < 0) return 0;
  int k = body.indexOf(key, s);
  if (k < 0) return 0;
  int open = body.indexOf('[', k), close = body.indexOf(']', open);
  if (open < 0 || close < 0) return 0;
  String list = body.substring(open + 1, close);
  int n = 0, start = 0;
  while (n < max_n && start <= (int)list.length()) {
    int comma = list.indexOf(',', start);
    if (comma < 0) comma = list.length();
    String v = list.substring(start, comma);
    v.replace("\"", "");
    out[n++] = v;
    start = comma + 1;
  }
  return n;
}

static int weekdayOf(const String &date)  // "2026-11-19"
{
  int y = date.substring(0, 4).toInt(), m = date.substring(5, 7).toInt(), d = date.substring(8, 10).toInt();
  static const int t[] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
  if (m < 3) y--;
  return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
}

static bool fetch()
{
  std::string raw;
  int code = Http_Get(weatherUrl().c_str(), raw, 8000);
  if (code != 200) {
    ESP_LOGW("weather", "HTTP %d", code);
    return false;
  }
  String body(raw.c_str());
  std::string().swap(raw);  // one copy of the body in memory

  WeatherNow w;
  float v;
  int k = body.indexOf("\"utc_offset_seconds\":");
  if (k >= 0) settings::setUtcOffset(body.substring(k + 21).toInt());
  const char *cur = "\"current\":{";
  if (!numberAfter(body, cur, "\"temperature_2m\":", v)) return false;
  w.temp = lroundf(v);
  if (numberAfter(body, cur, "\"relative_humidity_2m\":", v)) w.humidity = lroundf(v);
  if (numberAfter(body, cur, "\"wind_speed_10m\":", v)) w.wind = lroundf(v);
  if (numberAfter(body, cur, "\"weather_code\":", v)) w.sky = skyFromCode((int)v);
  if (numberAfter(body, cur, "\"is_day\":", v)) w.day = v > 0.5f;

  String dates[4], codes[4], maxes[4], mins[4], rains[4];
  const char *daily = "\"daily\":{";
  int n = arrayAfter(body, daily, "\"time\":", dates, 4);
  arrayAfter(body, daily, "\"weather_code\":", codes, 4);
  arrayAfter(body, daily, "\"temperature_2m_max\":", maxes, 4);
  int n_min = arrayAfter(body, daily, "\"temperature_2m_min\":", mins, 4);
  int n_rain = arrayAfter(body, daily, "\"precipitation_probability_max\":", rains, 4);
  for (int i = 1; i < n && i <= 3; i++) {  // tomorrow and the two days after
    w.next[i - 1].weekday = weekdayOf(dates[i]);
    w.next[i - 1].t_max = lroundf(maxes[i].toFloat());
    if (i < n_min) w.next[i - 1].t_min = lroundf(mins[i].toFloat());
    if (i < n_rain && rains[i] != "null") w.next[i - 1].rain = lroundf(rains[i].toFloat());
    w.next[i - 1].sky = skyFromCode(codes[i].toInt());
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
