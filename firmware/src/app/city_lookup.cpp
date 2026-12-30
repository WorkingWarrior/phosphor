#include "city_lookup.h"
#include <math.h>
#include <stdlib.h>
#include <strings.h>
#include <atomic>
#include <new>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include "../core/HttpGet.h"
#include "../core/Str.h"

namespace app::city {

namespace {

// Cities for the list, west to east, so stepping through them walks the time zones.
const City CITIES[] = {
  { "Honolulu", 21.31f, -157.86f },     { "Anchorage", 61.22f, -149.90f },   { "Vancouver", 49.28f, -123.12f },
  { "San Francisco", 37.77f, -122.42f }, { "Seattle", 47.61f, -122.33f },     { "Los Angeles", 34.05f, -118.24f },
  { "Phoenix", 33.45f, -112.07f },      { "Denver", 39.74f, -104.99f },      { "Mexico City", 19.43f, -99.13f },
  { "Dallas", 32.78f, -96.80f },        { "Houston", 29.76f, -95.37f },      { "Chicago", 41.88f, -87.63f },
  { "Miami", 25.76f, -80.19f },         { "Toronto", 43.65f, -79.38f },      { "Lima", -12.05f, -77.04f },
  { "Bogota", 4.71f, -74.07f },         { "New York", 40.71f, -74.01f },     { "Boston", 42.36f, -71.06f },
  { "Santiago", -33.45f, -70.67f },     { "Buenos Aires", -34.60f, -58.38f }, { "Sao Paulo", -23.55f, -46.63f },
  { "Rio de Janeiro", -22.91f, -43.17f }, { "Reykjavik", 64.15f, -21.94f },  { "Lisbon", 38.72f, -9.14f },
  { "Dublin", 53.35f, -6.26f },         { "Madrid", 40.42f, -3.70f },        { "London", 51.51f, -0.13f },
  { "Paris", 48.86f, 2.35f },           { "Lagos", 6.52f, 3.38f },           { "Brussels", 50.85f, 4.35f },
  { "Amsterdam", 52.37f, 4.90f },       { "Rome", 41.90f, 12.50f },          { "Berlin", 52.52f, 13.40f },
  { "Vienna", 48.21f, 16.37f },         { "Stockholm", 59.33f, 18.07f },     { "Warsaw", 52.23f, 21.01f },
  { "Athens", 37.98f, 23.73f },         { "Helsinki", 60.17f, 24.94f },      { "Johannesburg", -26.20f, 28.05f },
  { "Istanbul", 41.01f, 28.98f },       { "Kyiv", 50.45f, 30.52f },          { "Cairo", 30.04f, 31.24f },
  { "Ankara", 39.93f, 32.86f },         { "Nairobi", -1.29f, 36.82f },       { "Moscow", 55.76f, 37.62f },
  { "Riyadh", 24.71f, 46.68f },         { "Tehran", 35.69f, 51.39f },        { "Dubai", 25.20f, 55.27f },
  { "Karachi", 24.86f, 67.01f },        { "Mumbai", 19.08f, 72.88f },        { "Delhi", 28.61f, 77.21f },
  { "Bangalore", 12.97f, 77.59f },      { "Dhaka", 23.81f, 90.41f },         { "Bangkok", 13.76f, 100.50f },
  { "Singapore", 1.35f, 103.82f },      { "Jakarta", -6.21f, 106.85f },      { "Hong Kong", 22.32f, 114.17f },
  { "Perth", -31.95f, 115.86f },        { "Beijing", 39.90f, 116.41f },      { "Manila", 14.60f, 120.98f },
  { "Shanghai", 31.23f, 121.47f },      { "Taipei", 25.03f, 121.57f },       { "Seoul", 37.57f, 126.98f },
  { "Tokyo", 35.68f, 139.69f },         { "Melbourne", -37.81f, 144.96f },   { "Sydney", -33.87f, 151.21f },
  { "Auckland", -36.85f, 174.76f },
};
constexpr int CITY_COUNT = sizeof(CITIES) / sizeof(CITIES[0]);

// The lookup runs in its own task (F-05). It writes only its own result object and hands it over by pointer
// (release); the UI task takes it in take() (acquire), and everything below is the UI task's. A result whose
// generation is older than look_gen (the user picked a city from the list meanwhile) is dropped, so a late answer
// never overrides that choice. look_inflight keeps a second task from starting before the first has handed over.
struct LookResult {
  uint32_t gen;
  bool ok;
  std::string city;
  float lat, lon;
};
std::atomic<LookResult *> look_result{ nullptr };
std::atomic<bool> look_inflight{ false };
uint32_t look_gen = 0;
Look look_ = Look::Idle;
int64_t look_done_ms = 0;
bool look_saved = false;
std::string look_city;
float look_lat = 0, look_lon = 0;

bool jsonText(const std::string &b, const char *key, std::string &out)
{
  std::string k = std::string("\"") + key + "\":\"";
  size_t i = b.find(k);
  if (i == std::string::npos) return false;
  i += k.size();
  size_t j = b.find('"', i);
  if (j == std::string::npos) return false;
  out = str::sub(b, i, j);
  return out.length() > 0;
}

bool jsonNumber(const std::string &b, const char *key, float &out)
{
  std::string k = std::string("\"") + key + "\":";
  size_t i = b.find(k);
  if (i == std::string::npos) return false;
  out = (float)atof(b.c_str() + i + k.size());
  return true;
}

void lookupTask(void *arg)
{
  LookResult *r = new (std::nothrow) LookResult{ (uint32_t)(uintptr_t)arg, false, std::string(), 0, 0 };
  if (r) {
    std::string raw;
    if (Http_Get("http://ip-api.com/json/?fields=status,city,lat,lon", raw, 6000) == 200) {
      const std::string &b = raw;
      r->ok = b.find("\"success\"") != std::string::npos && jsonText(b, "city", r->city) && jsonNumber(b, "lat", r->lat) &&
              jsonNumber(b, "lon", r->lon);
    }
    delete look_result.exchange(r, std::memory_order_acq_rel);  // an untaken older result cannot exist; be safe anyway
  }
  look_inflight.store(false, std::memory_order_release);
  vTaskDelete(nullptr);
}

}  // namespace

int count() { return CITY_COUNT; }
const City &at(int i) { return CITIES[i]; }

int nearest(const std::string &cur, float lat, float lon)
{
  for (int i = 0; i < CITY_COUNT; i++) {
    if (!strcasecmp(cur.c_str(), CITIES[i].name)) return i;
  }
  float best = 1e9;
  int bi = 0;
  for (int i = 0; i < CITY_COUNT; i++) {
    float d = fabsf(CITIES[i].lon - lon) + 0.5f * fabsf(CITIES[i].lat - lat);
    if (d < best) best = d, bi = i;
  }
  return bi;
}

std::string line(const char *name, float lat, float lon)
{
  return std::string("city=") + name + "\nlat=" + str::fmt("%.4f", lat) + "\nlon=" + str::fmt("%.4f", lon) + "\n";
}

bool take(int64_t now_ms)
{
  LookResult *r = look_result.exchange(nullptr, std::memory_order_acquire);
  if (!r) {
    if (look_ == Look::Running && !look_inflight.load(std::memory_order_acquire) && !look_result.load(std::memory_order_acquire)) {
      look_ = Look::Failed;  // the task could not allocate its result
      look_done_ms = now_ms;
    }
    return false;
  }
  bool changed = false;
  if (r->gen == look_gen && look_ == Look::Running) {
    look_city = r->city;
    look_lat = r->lat;
    look_lon = r->lon;
    look_saved = false;
    look_done_ms = now_ms;
    look_ = r->ok ? Look::Found : Look::Failed;
    changed = true;
  }
  delete r;
  return changed;
}

bool start(bool net_up, int64_t now_ms)
{
  if (look_ == Look::Running || look_inflight.load(std::memory_order_acquire)) return false;
  if (!net_up) {
    look_ = Look::Failed;
    look_done_ms = now_ms;
    return false;
  }
  look_ = Look::Running;
  look_inflight.store(true, std::memory_order_relaxed);
  if (xTaskCreatePinnedToCore(lookupTask, "iplookup", 6144, (void *)(uintptr_t)look_gen, 1, nullptr, 0) != pdPASS) {
    look_inflight.store(false, std::memory_order_relaxed);
    look_ = Look::Failed;
    look_done_ms = now_ms;
  }
  return true;
}

void drop()
{
  look_ = Look::Idle;
  look_gen++;
}

Look look() { return look_; }
int64_t doneMs() { return look_done_ms; }

bool takeFound(std::string &city, float &lat, float &lon)
{
  if (look_ != Look::Found || look_saved) return false;
  look_saved = true;
  city = look_city;
  lat = look_lat;
  lon = look_lon;
  return true;
}

}  // namespace app::city
