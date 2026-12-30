#pragma once
// The bar's PCF85063 real-time clock on the shared I2C bus (hal/i2c_equipment). Reads are cached: within a second of
// the last seen tick the cached time is returned, so the main loop can ask every pass without an I2C read each time.
// Main loop only.
#include <stdint.h>

class I2cMasterBus;

namespace hal::rtc {

struct Time {
  int year, month, day, hour, minute, second;
};

void begin(I2cMasterBus *bus);
Time now();
void set(const Time &t);
// The cache no longer holds: read the chip again at the next now() (after a light-sleep step, where the timer froze).
void stale();

}  // namespace hal::rtc
