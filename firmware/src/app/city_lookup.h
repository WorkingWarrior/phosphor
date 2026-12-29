#pragma once
// The settings page's city (app layer): the built-in list, and the lookup by the public IP address (ip-api.com,
// plain HTTP, no key) in its own task (F-05). Moved unchanged from the settings page (now main/pages/SettingsUi.cpp).
#include <cstdint>
#include <string>

namespace app::city {

struct City {
  const char *name;
  float lat, lon;
};
int count();
const City &at(int i);  // west to east, so stepping walks the time zones
// The list entry named cur (case ignored), else the nearest to lat / lon.
int nearest(const std::string &cur, float lat, float lon);
// The settings lines that save a city ("city=...\nlat=...\nlon=...\n").
std::string line(const char *name, float lat, float lon);

// The lookup. Everything but the task is the UI task's.
enum class Look : uint8_t { Idle, Running, Found, Failed };
// No-op while one runs; Failed at once without a network. True when it went on to start one (the caller forgets a
// list choice then), even if the task could not be created (Failed).
bool start(bool net_up, int64_t now_ms);
// Takes a finished lookup; true when the shown state changed (redraw).
bool take(int64_t now_ms);
// The user picked from the list: a lookup still running is stale (its answer is dropped), the state goes Idle.
void drop();
Look look();
int64_t doneMs();
// Found and not saved yet: the city to save (once).
bool takeFound(std::string &city, float &lat, float &lon);

}  // namespace app::city
