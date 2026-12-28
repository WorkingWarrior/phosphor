#include "rtc.h"

#include "../hw/i2c_equipment.h"
#include <esp_timer.h>

namespace hal::rtc {

namespace {
constexpr uint8_t ADDR = 0x51;
Time cached = {};
int64_t sec_ms = 0;  // when cached.second was first seen
bool valid = false;
}  // namespace

void begin(I2cMasterBus *bus) { Rtc_Setup(bus, ADDR); }

// The RTC is read again only once the second it last showed should be over: about once a second instead of on every
// pass of the main loop. sec_ms is when that second was first seen (late by at most one loop sleep, so the next read
// is never early); until a read shows the next second, every call reads again.
Time now()
{
  int64_t ms = esp_timer_get_time() / 1000;
  if (valid && ms - sec_ms < 1000) return cached;
  rtcTimeStruct_t t;
  Rtc_GetTime(&t);
  Time d = { t.year, t.month, t.day, t.hour, t.minute, t.second };
  if (!valid || d.second != cached.second) {
    sec_ms = ms;
    valid = true;
  }
  cached = d;
  return d;
}

void set(const Time &t)
{
  Rtc_SetTime(t.year, t.month, t.day, t.hour, t.minute, t.second);
  valid = false;
}

void stale() { valid = false; }

}  // namespace hal::rtc
