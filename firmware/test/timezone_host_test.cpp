// Host test for core/TimeZone.h: the POSIX strings picked per zone, the offsets they give around the daylight saving
// transitions of 2026, and the correction of an RTC that was written under the old offset.
//   g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -I firmware/src -o /tmp/timezone firmware/test/timezone_host_test.cpp && /tmp/timezone

#include "core/TimeZone.h"
#include <cstdio>
#include <cstdlib>
#include <string>

static int fails = 0;

#define CHECK(cond)                                              \
  do {                                                           \
    if (!(cond)) {                                               \
      std::printf("FAIL line %d: %s\n", __LINE__, #cond);        \
      fails++;                                                   \
    }                                                            \
  } while (0)

static void useTz(const char *posix)
{
  setenv("TZ", posix, 1);
  tzset();
}

static time_t utc(int y, int mo, int d, int h, int mi) { return tz_timegm(y, mo, d, h, mi, 0); }

static std::string posixFor(const char *zone, int off, time_t now, bool *rules = nullptr)
{
  char buf[64];
  bool r = tz_posixFor(zone, off, now, buf, sizeof(buf));
  if (rules) *rules = r;
  return buf;
}

// The offset the generated string gives at a UTC instant.
static int offsetOf(const std::string &posix, time_t t)
{
  useTz(posix.c_str());
  return tz_offsetAt(t);
}

int main()
{
  // The date helpers against the C library
  CHECK(tz_daysFromCivil(1970, 1, 1) == 0);
  CHECK(tz_timegm(2026, 3, 29, 1, 0, 0) == 1774746000);
  useTz("UTC0");
  for (time_t t = -86400 * 400; t < 86400LL * 365 * 80; t += 86399 * 7 + 1234) {
    struct tm a, b;
    gmtime_r(&t, &a);
    tz_civilFromSeconds(t, b);
    CHECK(a.tm_year == b.tm_year && a.tm_mon == b.tm_mon && a.tm_mday == b.tm_mday && a.tm_hour == b.tm_hour &&
          a.tm_min == b.tm_min && a.tm_sec == b.tm_sec && a.tm_wday == b.tm_wday);
    if (fails > 5) break;
  }

  time_t summer = utc(2026, 7, 1, 12, 0), winter = utc(2026, 12, 4, 12, 0);

  // Warsaw: the summer and the winter offset give the same string
  bool rules;
  std::string w1 = posixFor("Europe/Warsaw", 7200, summer, &rules), w2 = posixFor("Europe/Warsaw", 3600, winter);
  CHECK(rules);
  CHECK(w1 == w2);
  CHECK(w1 == "<+01>-1<+02>,M3.5.0/2,M10.5.0/3");
  // London, Lisbon, Helsinki: the same offsets as the canonical strings at every probe instant over a year
  struct Canon { const char *zone; int std_off; const char *canonical; };
  const Canon canon[] = { { "Europe/London", 0, "GMT0BST,M3.5.0/1,M10.5.0" },
                          { "Europe/Lisbon", 0, "WET0WEST,M3.5.0/1,M10.5.0" },
                          { "Europe/Warsaw", 3600, "CET-1CEST,M3.5.0,M10.5.0/3" },
                          { "Europe/Helsinki", 7200, "EET-2EEST,M3.5.0/3,M10.5.0/4" } };
  for (const Canon &c : canon) {
    std::string mine = posixFor(c.zone, c.std_off + 3600, summer);
    CHECK(mine == posixFor(c.zone, c.std_off, winter));
    for (time_t t = utc(2026, 1, 1, 0, 0); t < utc(2027, 1, 1, 0, 0); t += 1800) {
      int a = offsetOf(mine, t), b = offsetOf(c.canonical, t);
      if (a != b) {
        std::printf("FAIL %s at %lld: %d, canonical %d (%s)\n", c.zone, (long long)t, a, b, mine.c_str());
        fails++;
        break;
      }
    }
  }
  CHECK(posixFor("Europe/London", 3600, summer) == "<+00>-0<+01>,M3.5.0/1,M10.5.0/2");
  CHECK(posixFor("Atlantic/Madeira", 3600, summer) == "<+00>-0<+01>,M3.5.0/1,M10.5.0/2");
  CHECK(posixFor("Asia/Nicosia", 10800, summer) == "<+02>-2<+03>,M3.5.0/3,M10.5.0/4");

  // US: New_York in summer and winter, and within an hour of both transitions (2026-03-08 07:00 UTC, 2026-11-01 06:00 UTC)
  std::string ny = posixFor("America/New_York", -14400, summer, &rules);
  CHECK(rules && ny == "<-05>5<-04>,M3.2.0,M11.1.0");
  CHECK(posixFor("America/New_York", -18000, winter) == ny);
  CHECK(posixFor("America/New_York", -18000, utc(2026, 3, 8, 6, 30)) == ny);   // just before spring forward
  CHECK(posixFor("America/New_York", -14400, utc(2026, 3, 8, 7, 30)) == ny);   // just after
  CHECK(posixFor("America/New_York", -14400, utc(2026, 11, 1, 5, 30)) == ny);  // the hour before fall back (offset alone is ambiguous: the zone's standard offset decides)
  CHECK(posixFor("America/New_York", -18000, utc(2026, 11, 1, 6, 30)) == ny);  // just after
  CHECK(posixFor("America/Chicago", -18000, utc(2026, 11, 1, 6, 30)) == "<-06>6<-05>,M3.2.0,M11.1.0");  // CDT, ambiguous with EST
  CHECK(posixFor("America/Halifax", -14400, utc(2026, 11, 1, 5, 30)) == "<-04>4<-03>,M3.2.0,M11.1.0");  // AST, ambiguous with EDT
  CHECK(posixFor("America/St_Johns", -9000, summer) == "<-0330>3:30<-0230>,M3.2.0,M11.1.0");
  CHECK(posixFor("America/Indiana/Knox", -18000, summer) == "<-06>6<-05>,M3.2.0,M11.1.0");
  CHECK(offsetOf(ny, utc(2026, 3, 8, 6, 59)) == -18000 && offsetOf(ny, utc(2026, 3, 8, 7, 0)) == -14400);
  CHECK(offsetOf(ny, utc(2026, 11, 1, 5, 59)) == -14400 && offsetOf(ny, utc(2026, 11, 1, 6, 0)) == -18000);

  // Fixed zones and unknown names: the fixed format, no rules
  std::string ph = posixFor("America/Phoenix", -25200, summer, &rules);
  CHECK(!rules && ph == "<-07>7");
  CHECK(posixFor("Europe/Istanbul", 10800, summer, &rules) == "<+03>-3" && !rules);
  CHECK(posixFor("Asia/Kolkata", 19800, summer, &rules) == "<+0530>-5:30" && !rules);
  CHECK(posixFor("America/Mexico_City", -21600, summer, &rules) == "<-06>6" && !rules);
  CHECK(posixFor("Nowhere/Land", 3600, summer, &rules) == "<+01>-1" && !rules);
  CHECK(posixFor(nullptr, 0, summer, &rules) == "<+00>-0" && !rules);
  CHECK(posixFor("Europe/Moscow", 10800, summer, &rules) == "<+03>-3" && !rules);

  // Offsets around the 2026 transitions with the Warsaw string
  useTz(w1.c_str());
  CHECK(tz_offsetAt(utc(2026, 3, 29, 0, 30)) == 3600);
  CHECK(tz_offsetAt(utc(2026, 3, 29, 1, 30)) == 7200);
  CHECK(tz_offsetAt(utc(2026, 10, 25, 0, 30)) == 7200);
  CHECK(tz_offsetAt(utc(2026, 10, 25, 1, 30)) == 3600);

  // The RTC was written in CET (+1) at 2026-03-28 23:00 local; by 03:30 on its face the transition has passed
  struct tm o;
  int off = 0;
  CHECK(tz_rtcShift(2026, 3, 28, 23, 0, 0, 3600, off, o) == false);  // still winter time: nothing to correct
  CHECK(tz_rtcShift(2026, 3, 29, 3, 30, 0, 3600, off, o));           // 03:30 CET = 02:30 UTC = 04:30 CEST
  CHECK(off == 7200 && o.tm_hour == 4 && o.tm_min == 30 && o.tm_mday == 29 && o.tm_mon == 2);
  CHECK(!tz_rtcShift(2026, 3, 29, 3, 30, 0, 7200, off, o));  // once corrected (now written under +2) there is no further shift
  // Autumn, the other way: written in CEST (+2), at 2026-10-25 03:30 on its face (= 01:30 UTC) it is 02:30 CET
  CHECK(tz_rtcShift(2026, 10, 25, 3, 30, 0, 7200, off, o));
  CHECK(off == 3600 && o.tm_hour == 2 && o.tm_min == 30 && o.tm_mday == 25 && o.tm_mon == 9);
  // Mid-season: no shift in either season
  CHECK(!tz_rtcShift(2026, 7, 15, 12, 0, 0, 7200, off, o));
  CHECK(!tz_rtcShift(2026, 1, 15, 12, 0, 0, 3600, off, o));
  // Across the new year too (the date rolls back)
  CHECK(!tz_rtcShift(2026, 12, 31, 23, 59, 59, 3600, off, o));

  // The night window 23:00 to 07:00 of the night of the spring transition. The RTC was written at 23:00 CET (22:00 UTC);
  // at the real 07:00 CEST (05:00 UTC) the RTC, never corrected, reads 06:00 and the night would run an hour too long.
  // A corrected RTC reads 07:00: the end of the window.
  time_t real_end = utc(2026, 3, 29, 5, 0);  // 07:00 CEST
  time_t rtc_secs = real_end + 3600;         // what the uncorrected RTC counts: CET wall clock
  struct tm rt;
  tz_civilFromSeconds(rtc_secs, rt);
  CHECK(rt.tm_hour == 6);  // the bug: the window has not ended yet
  CHECK(tz_rtcShift(rt.tm_year + 1900, rt.tm_mon + 1, rt.tm_mday, rt.tm_hour, rt.tm_min, rt.tm_sec, 3600, off, o));
  CHECK(o.tm_hour == 7 && o.tm_min == 0);  // after the shift it is 07:00 local, the end of the window
  // The night of the autumn transition: written at 23:00 CEST (21:00 UTC); at real 07:00 CET (06:00 UTC) the RTC says 08:00
  tz_civilFromSeconds(utc(2026, 10, 25, 6, 0) + 7200, rt);
  CHECK(rt.tm_hour == 8);
  CHECK(tz_rtcShift(rt.tm_year + 1900, rt.tm_mon + 1, rt.tm_mday, rt.tm_hour, rt.tm_min, rt.tm_sec, 7200, off, o));
  CHECK(o.tm_hour == 7 && o.tm_min == 0);

  if (fails) {
    std::printf("%d FAILED\n", fails);
    return 1;
  }
  std::printf("timezone_host_test: all passed\n");
  return 0;
}
