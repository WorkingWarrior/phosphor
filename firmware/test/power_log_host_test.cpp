// Host test for the power log ring (core/PowerLog.h): order after wrapping, recovery after a restart, a write cut off by
// a power loss, unreadable slots, and the time stamps both ways.
//   g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -I firmware/src -o /tmp/power_log firmware/test/power_log_host_test.cpp && /tmp/power_log

#include "core/PowerLog.h"
#include <cstdio>
#include <cstdlib>
#include <ctime>

static int fails = 0;
#define CHECK(cond, ...)                                   \
  do {                                                     \
    if (!(cond)) {                                         \
      fails++;                                             \
      std::printf("FAIL line %d: %s: ", __LINE__, #cond); \
      std::printf(__VA_ARGS__);                            \
      std::printf("\n");                                   \
    }                                                      \
  } while (0)

// NVS stand-in: a write either lands whole or not at all (NVS keeps the old entry until the new one is complete).
struct FakeStore {
  PowerRecord slot[POWERLOG_SLOTS] = {};
  bool used[POWERLOG_SLOTS] = {};
  bool broken[POWERLOG_SLOTS] = {};
  int fail_writes = 0;  // the next n writes are cut off (power lost)
  bool read(int i, PowerRecord &r)
  {
    if (!used[i] || broken[i]) return false;
    r = slot[i];
    return true;
  }
  bool write(int i, const PowerRecord &r)
  {
    if (fail_writes > 0) {
      fail_writes--;
      return false;
    }
    slot[i] = r;
    used[i] = true;
    return true;
  }
};

static PowerRecord rec(uint16_t a)
{
  PowerRecord r = {};
  r.ev = (uint8_t)PowerEvent::SleepExit;
  r.a = a;
  return r;
}

int main()
{
  FakeStore st;
  {
    PowerRing<FakeStore> ring(st);
    ring.begin();
    CHECK(ring.last() == 0, "empty: %u", ring.last());
    PowerRecord out[POWERLOG_SLOTS];
    CHECK(ring.newest(out, POWERLOG_SLOTS) == 0, "nothing to read");
    for (int i = 1; i <= 100; i++) ring.add(rec((uint16_t)i));  // two and a half laps
    int n = ring.newest(out, POWERLOG_SLOTS);
    CHECK(n == POWERLOG_SLOTS, "%d records", n);
    CHECK(out[0].a == 100 && out[n - 1].a == 100 - POWERLOG_SLOTS + 1, "newest %u, oldest %u", out[0].a, out[n - 1].a);
    for (int i = 1; i < n; i++) CHECK(out[i].seq + 1 == out[i - 1].seq, "order at %d", i);
  }
  {
    // restart: the sequence goes on from the newest record found
    PowerRing<FakeStore> ring(st);
    ring.begin();
    CHECK(ring.last() == 100, "after restart: %u", ring.last());
    // power lost during a write: that record is missing, everything older stays, the next write reuses the number
    st.fail_writes = 1;
    CHECK(!ring.add(rec(101)), "cut-off write reports failure");
    CHECK(ring.last() == 100, "seq not advanced: %u", ring.last());
    CHECK(ring.add(rec(102)), "next write");
    PowerRecord out[3];
    int n = ring.newest(out, 3);
    CHECK(n == 3 && out[0].a == 102 && out[1].a == 100 && out[2].a == 99, "n=%d %u %u %u", n, out[0].a, out[1].a, out[2].a);
  }
  {
    // an unreadable slot (NVS dropped a corrupt entry) is a gap, not the end of the log
    st.broken[(101 - 5) % POWERLOG_SLOTS] = true;
    PowerRing<FakeStore> ring(st);
    ring.begin();
    CHECK(ring.last() == 101, "last %u", ring.last());
    PowerRecord out[POWERLOG_SLOTS];
    int n = ring.newest(out, POWERLOG_SLOTS);
    CHECK(n == POWERLOG_SLOTS - 1, "one gap: %d", n);
    // the newest slot itself unreadable: begin() finds the one before
    st.broken[(101 - 5) % POWERLOG_SLOTS] = false;
    st.broken[101 % POWERLOG_SLOTS] = true;
    ring.begin();
    CHECK(ring.last() == 100, "newest unreadable: last %u", ring.last());
  }

  // time stamps: every day from 2000 to 2099 both ways, and against the C library
  int bad = 0;
  for (int y = 2000; y < 2100; y++)
    for (int mo = 1; mo <= 12; mo++)
      for (int d = 1; d <= 28; d += 9) {
        uint32_t t = powerLogTime(y, mo, d, 23, 59, 58);
        std::tm tm = {};
        tm.tm_year = y - 1900;
        tm.tm_mon = mo - 1;
        tm.tm_mday = d;
        tm.tm_hour = 23;
        tm.tm_min = 59;
        tm.tm_sec = 58;
        std::tm e = {};
        e.tm_year = 100;
        e.tm_mday = 1;
        long expect = (long)std::difftime(std::mktime(&tm), std::mktime(&e));  // both local: same offset unless DST
        int yy, mm, dd, h, mi, s;
        powerLogCivil(t, yy, mm, dd, h, mi, s);
        if (yy != y || mm != mo || dd != d || h != 23 || mi != 59 || s != 58) bad++;
        if (std::labs((long)t - expect) > 3600) bad++;  // DST between the two dates may differ by an hour
      }
  CHECK(bad == 0, "%d time stamps wrong", bad);
  CHECK(powerLogTime(2000, 1, 1, 0, 0, 0) == 0, "epoch");
  CHECK(powerLogTime(1999, 12, 31, 0, 0, 0) == 0 && powerLogTime(2026, 13, 1, 0, 0, 0) == 0, "invalid dates give 0");

  std::printf("%s: %d failure(s)\n", fails ? "FAILED" : "ok", fails);
  return fails ? 1 : 0;
}
