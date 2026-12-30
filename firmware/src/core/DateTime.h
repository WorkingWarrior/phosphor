#pragma once

// The time of day as the board's clock keeps it (hal/rtc.h), local time.
struct DateTime {
  int year, month, day, hour, minute, second;
};
