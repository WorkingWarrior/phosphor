// Host test for the low-battery cut-off decision (core/BatteryGuard.h), on simulated readings only: the battery is never
// run down for a test.
//   g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -I firmware/src -o /tmp/battery_guard firmware/test/battery_guard_host_test.cpp && /tmp/battery_guard

#include "core/BatteryGuard.h"
#include <cstdio>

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

// Feeds readings every step_ms; returns the index of the reading that cut off, -1 if none.
template <int N>
static int run(BatteryGuard &g, const int (&mv)[N], uint32_t step_ms, bool rest, bool external = false, int *lows = nullptr)
{
  uint32_t t = 1000;
  for (int i = 0; i < N; i++, t += step_ms) {
    GuardAction a = g.feed(t, (uint16_t)mv[i], rest, external);
    if (a == GuardAction::Low && lows) (*lows)++;
    if (a == GuardAction::CutOff) return i;
  }
  return -1;
}

int main()
{
  {
    // night: slow decline through 3.40 V, a reading every 30 s; cuts on the third reading under it
    BatteryGuard g;
    const int mv[] = { 3420, 3410, 3401, 3399, 3398, 3397, 3396 };
    int lows = 0;
    int i = run(g, mv, 30000, true, false, &lows);
    CHECK(i == 5, "cut at %d", i);
    CHECK(lows == 1, "one Low before the cut: %d", lows);
  }
  {
    // awake: a burst of load dips one smoothed reading under 3.30 V; no cut
    BatteryGuard g;
    const int mv[] = { 3360, 3290, 3350, 3340, 3295, 3345, 3330 };
    CHECK(run(g, mv, 5000, false) == -1, "bursts cut");
  }
  {
    // awake under load 3.35 V is fine (the load threshold), the same at rest is not
    BatteryGuard g;
    const int mv[] = { 3350, 3350, 3350, 3350 };
    CHECK(run(g, mv, 5000, false) == -1, "3.35 V awake cut");
    BatteryGuard r;
    CHECK(run(r, mv, 30000, true) == 2, "3.35 V at rest did not cut");
  }
  {
    // readings closer together than MIN_GAP_MS count once
    BatteryGuard g;
    const int mv[] = { 3300, 3300, 3300, 3300, 3300, 3300 };
    CHECK(run(g, mv, 1000, true) == -1, "1 s apart counted each");
    CHECK(run(g, mv, BatteryGuard::MIN_GAP_MS, true) != -1, "4 s apart did not count");
  }
  {
    // external power (USB host, charging) never cuts, and resets the count
    BatteryGuard g;
    const int mv[] = { 3200, 3200, 3200, 3200 };
    CHECK(run(g, mv, 30000, true, true) == -1, "external power cut");
    CHECK(g.feed(200000, 3390, true, false) == GuardAction::Low, "count starts again after external power");
  }
  {
    // ADC faults (0 V, absurd values) neither cut nor clear the count
    BatteryGuard g;
    const int mv[] = { 0, 0, 0, 0, 5000, 1200 };
    CHECK(run(g, mv, 30000, true) == -1, "faulty readings cut");
    const int mix[] = { 3390, 0, 3390, 0, 3390 };
    BatteryGuard h;
    CHECK(run(h, mix, 30000, true) == 4, "faults between low readings: %d", run(h, mix, 30000, true));
  }
  {
    // after a cut-off: a start at 3.45 V (the cell recovered a little) cuts again; at 3.52 V it is re-armed and runs
    BatteryGuard g;
    g.setAfterCut(true);
    const int low[] = { 3450, 3452, 3451 };
    CHECK(run(g, low, 5000, false) == 2, "3.45 V after a cut-off did not cut");
    BatteryGuard h;
    h.setAfterCut(true);
    CHECK(h.feed(1000, 3520, false, false) == GuardAction::None && !h.afterCut(), "3.52 V did not re-arm");
    CHECK(h.threshold(true) == BatteryGuard::CUTOFF_REST_MV, "threshold after re-arm");
    // charged on a wall charger (charging reads true) above the re-arm level: cleared too
    BatteryGuard c;
    c.setAfterCut(true);
    c.feed(1000, 3600, true, true);
    CHECK(!c.afterCut(), "charging above re-arm did not clear");
  }
  CHECK(BatteryGuard::REARM_MV > BatteryGuard::CUTOFF_REST_MV && BatteryGuard::CUTOFF_REST_MV > BatteryGuard::CUTOFF_LOAD_MV,
        "threshold order");

  // P2: after the latch release, external power vs. PWR held (LatchReleaseCheck)
  {
    // PWR up all the time: external power proven after EXTERNAL_MS, inside the blocking window
    LatchReleaseCheck c;
    c.start(1000);
    uint32_t t = 1000;
    bool ext = false;
    while (!c.blockExpired(t) && !ext) ext = c.feed(t += 50, false);
    CHECK(ext && t - 1000 == LatchReleaseCheck::EXTERNAL_MS, "external after %u ms", (unsigned)(t - 1000));
    CHECK(!c.active(), "check still active after the verdict");
  }
  {
    // PWR held for good (a stuck key): never "external", and the blocking part ends after BLOCK_MS
    LatchReleaseCheck c;
    c.start(0);
    uint32_t t = 0;
    int steps = 0;
    while (!c.blockExpired(t)) {
      CHECK(!c.feed(t += 50, true), "held PWR read as external at %u ms", (unsigned)t);
      steps++;
    }
    CHECK(t == LatchReleaseCheck::BLOCK_MS && steps == (int)(LatchReleaseCheck::BLOCK_MS / 50), "blocked %u ms", (unsigned)t);
    CHECK(c.active(), "the check must go on from the loop with the latch open");
    // the loop keeps feeding: still held an hour later -> still no verdict; let go -> external after EXTERNAL_MS
    for (; t < 3600000; t += 1000) CHECK(!c.feed(t, true), "held for an hour read as external");
    uint32_t last_down = t - 1000;  // the window runs from the last sample that saw PWR down
    while (!c.feed(t, false)) t += 50;
    CHECK(t - last_down == LatchReleaseCheck::EXTERNAL_MS, "after release: %u ms", (unsigned)(t - last_down));
  }
  {
    // PWR bouncing (taps every second): each press restarts the window, no verdict while it goes on
    LatchReleaseCheck c;
    c.start(0);
    bool ext = false;
    for (uint32_t t = 50; t < 20000; t += 50) ext |= c.feed(t, t % 1000 < 100);
    CHECK(!ext, "taps every second proved external power");
    // a cancelled or finished check never reports and never blocks
    c.cancel();
    CHECK(!c.feed(30000, false) && !c.blockExpired(60000), "inactive check acted");
  }
  {
    // millisecond counter wrap (uint32_t, ~49.7 days): differences stay right
    LatchReleaseCheck c;
    uint32_t t = 0xFFFFFFFFu - 1000;
    c.start(t);
    bool ext = false;
    for (int i = 0; i < 100 && !ext; i++) ext = c.feed(t += 50, false);
    CHECK(ext && !c.blockExpired(t), "wrap: external %d", ext);
  }

  std::printf("%s: %d failure(s)\n", fails ? "FAILED" : "ok", fails);
  return fails ? 1 : 0;
}
