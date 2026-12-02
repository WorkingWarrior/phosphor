// Host test for core/Weekday.h: every day from 2000 to 2099 against the C library, and a month out of range.
//   g++ -std=c++17 -Wall -Wextra -I firmware/src -o /tmp/weekday_test firmware/test/weekday_host_test.cpp && /tmp/weekday_test

#include "core/Weekday.h"
#include <cstdio>
#include <ctime>
#include <initializer_list>

int main()
{
  int fails = 0, days = 0;
  for (int y = 2000; y < 2100; y++)
    for (int m = 1; m <= 12; m++)
      for (int d = 1; d <= 31; d++) {
        std::tm t = {};
        t.tm_year = y - 1900;
        t.tm_mon = m - 1;
        t.tm_mday = d;
        t.tm_hour = 12;
        std::mktime(&t);
        if (t.tm_mon != m - 1) continue;  // 31 April and the like
        days++;
        if (weekday(y, m, d) != t.tm_wday) {
          if (fails++ < 5) std::printf("FAIL %04d-%02d-%02d: %d, expected %d\n", y, m, d, weekday(y, m, d), t.tm_wday);
        }
      }
  for (int m : { 0, 13, -1 }) {
    if (weekday(2026, m, 1) != 0) {
      std::printf("FAIL month %d: %d, expected 0\n", m, weekday(2026, m, 1));
      fails++;
    }
  }
  std::printf("%d days checked, %s\n", days, fails ? "FAILED" : "all passed");
  return fails ? 1 : 0;
}
