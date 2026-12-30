#pragma once

// Day of the week, 0 = Sunday (the order of the RTC's weekday register and of the weekday name tables), from a
// Gregorian date (Sakamoto's method). A month outside 1..12 (a bad date from the network) gives 0.
inline int weekday(int y, int m, int d)
{
  static const int t[] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
  if (m < 1 || m > 12) return 0;
  if (m < 3) y--;
  return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
}
