#pragma once
// Time zone helpers that do not depend on the ESP-IDF, so they run in the host test (test/timezone_host_test.cpp).
//
// The weather service reports only a UTC offset and a zone name, which is a fixed offset: no daylight saving. While the
// Wi-Fi is off all night the RTC (which holds local time) cannot learn about a change, so the firmware picks a POSIX TZ
// string with the daylight saving rules for the zones it knows (tz_posixFor), and corrects an RTC that was written under
// another offset (tz_rtcShift).

#include <cstdio>
#include <cstring>
#include <ctime>

// Days since 1970-01-01 of a civil date (proleptic Gregorian); no timegm() needed, it is missing or slow on some C libraries.
inline long long tz_daysFromCivil(int y, int m, int d)
{
  y -= m <= 2;
  long long era = (y >= 0 ? y : y - 399) / 400;
  long long yoe = y - era * 400;
  long long doy = (153LL * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  long long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}

inline time_t tz_timegm(int y, int mo, int d, int h, int mi, int s)
{
  return (time_t)(tz_daysFromCivil(y, mo, d) * 86400 + h * 3600 + mi * 60 + s);
}

// Year, month, day and time of day of a UTC instant, from the same day count (the inverse of tz_daysFromCivil).
inline void tz_civilFromSeconds(time_t t, struct tm &out)
{
  long long secs = (long long)t, days = secs / 86400, rem = secs % 86400;
  if (rem < 0) rem += 86400, days--;
  long long z = days + 719468, era = (z >= 0 ? z : z - 146096) / 146097, doe = z - era * 146097;
  long long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  long long mp = (5 * doy + 2) / 153;
  int d = (int)(doy - (153 * mp + 2) / 5 + 1), m = (int)(mp < 10 ? mp + 3 : mp - 9);
  int y = (int)(yoe + era * 400 + (m <= 2));
  out = tm{};
  out.tm_year = y - 1900;
  out.tm_mon = m - 1;
  out.tm_mday = d;
  out.tm_hour = (int)(rem / 3600);
  out.tm_min = (int)(rem % 3600 / 60);
  out.tm_sec = (int)(rem % 60);
  out.tm_wday = (int)(((days % 7) + 11) % 7);  // 1970-01-01 was a Thursday
}

// UTC offset in seconds of the process time zone (TZ, after tzset) at a UTC instant.
inline int tz_offsetAt(time_t utc)
{
  struct tm t;
  localtime_r(&utc, &t);
  return (int)(tz_timegm(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec) - utc);
}

// "<+0530>-5:30": a POSIX TZ with a fixed offset. POSIX counts the other way: UTC+3 is "<+03>-3".
inline void tz_fixedPosix(int off, char *out, size_t n)
{
  int a = (off < 0 ? -off : off) / 60, h = a / 60, m = a % 60;
  const char *sign = off >= 0 ? "+" : "-", *posix_sign = off >= 0 ? "-" : "";
  if (m) snprintf(out, n, "<%s%02d%02d>%s%d:%02d", sign, h, m, posix_sign, h, m);
  else snprintf(out, n, "<%s%02d>%s%d", sign, h, posix_sign, h);
}

enum class TzRule { None, EU, US };

inline bool tz_prefix(const char *s, const char *p) { return strncmp(s, p, strlen(p)) == 0; }

// The daylight saving family of a zone by its IANA name. Only these are known; anything else gets a fixed offset.
inline TzRule tz_ruleOf(const char *iana)
{
  static const char *const EU_OTHER[] = { "Atlantic/Canary", "Atlantic/Faroe", "Atlantic/Madeira", "Atlantic/Azores",
                                          "Asia/Nicosia", "Asia/Famagusta" };
  static const char *const EU_NONE[] = { "Europe/Istanbul", "Europe/Minsk", "Europe/Moscow", "Europe/Kaliningrad",
                                         "Europe/Simferopol", "Europe/Volgograd", "Europe/Kirov", "Europe/Astrakhan",
                                         "Europe/Saratov", "Europe/Ulyanovsk", "Europe/Samara" };
  static const char *const US_LIST[] = { "America/New_York", "America/Chicago", "America/Denver", "America/Los_Angeles",
                                         "America/Anchorage", "America/Toronto", "America/Vancouver", "America/Edmonton",
                                         "America/Winnipeg", "America/Halifax", "America/St_Johns", "America/Detroit",
                                         "America/Boise", "America/Juneau", "America/Sitka", "America/Nome",
                                         "America/Moncton", "America/Glace_Bay", "America/Goose_Bay", "America/Menominee" };
  if (!iana) return TzRule::None;
  if (tz_prefix(iana, "Europe/")) {
    for (const char *n : EU_NONE)
      if (!strcmp(iana, n)) return TzRule::None;
    return TzRule::EU;
  }
  for (const char *n : EU_OTHER)
    if (!strcmp(iana, n)) return TzRule::EU;
  for (const char *n : US_LIST)
    if (!strcmp(iana, n)) return TzRule::US;
  if (tz_prefix(iana, "America/Indiana/") || tz_prefix(iana, "America/Kentucky/") || tz_prefix(iana, "America/North_Dakota/"))
    return TzRule::US;
  return TzRule::None;
}

// Nominal standard offset of the US and Canadian zones, in seconds; 0 for a name that is not one of them.
inline int tz_usStd(const char *iana)
{
  struct E { const char *name; int hours_x2; };  // half hours: St. John's
  static const E T[] = { { "America/New_York", -10 }, { "America/Toronto", -10 }, { "America/Detroit", -10 },
                         { "America/Kentucky/", -10 }, { "America/Chicago", -12 }, { "America/Winnipeg", -12 },
                         { "America/Menominee", -12 }, { "America/North_Dakota/", -12 }, { "America/Indiana/Knox", -12 },
                         { "America/Indiana/Tell_City", -12 }, { "America/Indiana/", -10 }, { "America/Denver", -14 },
                         { "America/Edmonton", -14 }, { "America/Boise", -14 }, { "America/Los_Angeles", -16 },
                         { "America/Vancouver", -16 }, { "America/Anchorage", -18 }, { "America/Juneau", -18 },
                         { "America/Sitka", -18 }, { "America/Nome", -18 }, { "America/Halifax", -8 },
                         { "America/Moncton", -8 }, { "America/Glace_Bay", -8 }, { "America/Goose_Bay", -8 },
                         { "America/St_Johns", -7 } };
  for (const E &e : T) {  // names ending in "/" are prefixes, the rest whole; the first match wins
    size_t n = strlen(e.name);
    if (e.name[n - 1] == '/' ? !strncmp(iana, e.name, n) : !strcmp(iana, e.name)) return e.hours_x2 * 1800;
  }
  return 0;
}

// Day of the month of the n-th Sunday (n = 1..4) or the last one (n = 0) of a month.
inline int tz_sunday(int y, int m, int n)
{
  auto dow = [](int yy, int mm, int dd) { return (int)(((tz_daysFromCivil(yy, mm, dd) % 7) + 11) % 7); };
  if (n > 0) return 1 + (7 - dow(y, m, 1)) % 7 + (n - 1) * 7;
  int last = (m == 3 || m == 10) ? 31 : 30;  // the months of the two rules; November has 30 days
  return last - dow(y, m, last);
}

// Is daylight saving in effect at a UTC instant under the rule, for a zone whose standard offset is std_s?
inline bool tz_dstActive(TzRule r, int std_s, time_t utc)
{
  struct tm t;
  tz_civilFromSeconds(utc, t);
  int y = t.tm_year + 1900;
  time_t on, off;
  if (r == TzRule::EU) {  // last Sunday of March to last Sunday of October, both at 01:00 UTC
    on = tz_timegm(y, 3, tz_sunday(y, 3, 0), 1, 0, 0);
    off = tz_timegm(y, 10, tz_sunday(y, 10, 0), 1, 0, 0);
  } else {  // second Sunday of March at 02:00 standard time to first Sunday of November at 02:00 daylight time
    on = tz_timegm(y, 3, tz_sunday(y, 3, 2), 2, 0, 0) - std_s;
    off = tz_timegm(y, 11, tz_sunday(y, 11, 1), 2, 0, 0) - (std_s + 3600);
  }
  return utc >= on && utc < off;
}

// "<+01>" for a UTC offset: a numeric name, so no table of abbreviations is needed.
inline void tz_name(int off, char *out, size_t n)
{
  int a = (off < 0 ? -off : off) / 60, h = a / 60, m = a % 60;
  if (m) snprintf(out, n, "<%s%02d%02d>", off >= 0 ? "+" : "-", h, m);
  else snprintf(out, n, "<%s%02d>", off >= 0 ? "+" : "-", h);
}

// POSIX TZ with the daylight saving rules for the zone `iana` that is at utc_off_now_s from UTC at utc_now. Returns false
// and writes a fixed offset (the same format as tz_fixedPosix) when the zone has no known rule.
inline bool tz_posixFor(const char *iana, int utc_off_now_s, time_t utc_now, char *out, size_t n)
{
  TzRule r = tz_ruleOf(iana);
  if (r == TzRule::None) {
    tz_fixedPosix(utc_off_now_s, out, n);
    return false;
  }
  // The offset now is either the standard one or the daylight one. The two readings overlap for an hour on each side of
  // the US end of daylight saving (-5 h at 06:30 UTC is New York on standard time or Chicago still on daylight time); the
  // nominal standard offset of the zone then decides.
  bool as_std = !tz_dstActive(r, utc_off_now_s, utc_now), as_dst = tz_dstActive(r, utc_off_now_s - 3600, utc_now);
  int std_s = utc_off_now_s;
  if (as_dst && (!as_std || r == TzRule::EU || tz_usStd(iana) != utc_off_now_s)) std_s = utc_off_now_s - 3600;
  char sn[16], dn[16], sp[24];
  tz_name(std_s, sn, sizeof(sn));
  tz_name(std_s + 3600, dn, sizeof(dn));
  tz_fixedPosix(std_s, sp, sizeof(sp));
  const char *posix_off = strchr(sp, '>') + 1;  // "-1" or "5:30" of the standard name
  char buf[96];  // the longest result is about 36 characters; built here so the compiler sees no truncation of `out`
  if (r == TzRule::EU) {
    int h = std_s / 3600;  // whole hours in every EU zone; the rule is at 01:00 UTC
    snprintf(buf, sizeof(buf), "%s%s%s,M3.5.0/%d,M10.5.0/%d", sn, posix_off, dn, 1 + h, 2 + h);
  } else {
    snprintf(buf, sizeof(buf), "%s%s%s,M3.2.0,M11.1.0", sn, posix_off, dn);
  }
  size_t len = strlen(buf);
  if (len >= n) len = n ? n - 1 : 0;
  if (n) {
    memcpy(out, buf, len);
    out[len] = 0;
  }
  return true;
}

// The RTC holds local time that was written while the offset was rtc_off_s. When the process TZ now gives another offset for
// that instant (daylight saving changed while nothing could tell the RTC), returns true with the corrected local time in
// `out` (year, month, day, hour, min, sec) and the new offset.
inline bool tz_rtcShift(int y, int mo, int d, int h, int mi, int s, int rtc_off_s, int &new_off_s, struct tm &out)
{
  time_t utc = tz_timegm(y, mo, d, h, mi, s) - rtc_off_s;
  new_off_s = tz_offsetAt(utc);
  if (new_off_s == rtc_off_s) return false;
  tz_civilFromSeconds(utc + new_off_s, out);
  return true;
}
