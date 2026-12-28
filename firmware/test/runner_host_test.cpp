// Host test for app/games/runner.h: the title, run and game-over flow around the world, the best score, the retry
// delay, the zone banner, the sounds and the fall into a pit. (The world itself: runner_fair_test.cpp.)
//   g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -I firmware/src -o /tmp/runner_test firmware/test/runner_host_test.cpp firmware/src/app/games/runner.cpp && /tmp/runner_test

#include "app/games/runner.h"
#include <cstdio>

using app::games::Runner;
using Ph = Runner::Phase;
using In = Runner::Input;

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

static uint32_t seed() { return 12345; }
constexpr float VIEW = 160;
constexpr int HGT = 172;

static bool tone(Runner &r, int hz)
{
  Runner::Tone t;
  bool f = false;
  while (r.takeTone(t)) f |= t.hz == hz;
  return f;
}

// Runs until the runner dies (it never acts: the first crate ends it).
static int64_t runToDeath(Runner &r, int64_t now)
{
  for (int i = 0; i < 2000 && r.phase() == Ph::Run; i++) {
    now += 16;
    r.tick(now, VIEW);
  }
  return now;
}

static void testFlow()
{
  Runner r(seed);
  r.enter(0, VIEW, 0);
  CHECK(r.phase() == Ph::Ready && !r.touchDown() && !r.swipesLocked(), "title");
  CHECK(!r.tick(100, VIEW), "the title does not move");
  r.touch(true, 10, HGT);
  CHECK(r.sim().on_ground, "a touch on the title does not jump");
  CHECK(!r.gesture(In::Other, 100), "a sideways swipe goes to the framework");
  CHECK(r.gesture(In::Tap, 100) && r.phase() == Ph::Run, "tap runs");
  CHECK(r.touchDown() && r.swipesLocked(), "run takes touches");
  CHECK(r.tick(116, VIEW), "the run moves");
  r.touch(true, 10, HGT);
  r.tick(132, VIEW);
  CHECK(!r.sim().on_ground && tone(r, 740), "upper half jumps");
  r.touch(false, 10, HGT);
  int64_t now = runToDeath(r, 132);
  CHECK(r.phase() == Ph::Dead && r.sim().dead, "dead");
  CHECK(tone(r, 150), "death sound");
  CHECK(r.newHi() && r.hi() == r.score() && r.score() > 0, "a first score is a best: %u", (unsigned)r.score());
  CHECK(!r.retryOpen(now + Runner::RETRY_AFTER_MS), "retry closed");
  CHECK(r.gesture(In::Tap, now + Runner::RETRY_AFTER_MS) && r.phase() == Ph::Dead, "an early tap is taken but does not retry");
  CHECK(r.gesture(In::Tap, now + Runner::RETRY_AFTER_MS + 1) && r.phase() == Ph::Run, "retry");
  CHECK(!r.newHi(), "new run clears the best flag");
}

static void testBestKept()
{
  Runner r(seed);
  r.enter(99999, VIEW, 0);
  r.gesture(In::Tap, 0);
  runToDeath(r, 0);
  CHECK(!r.newHi() && r.hi() == 99999, "a lower score keeps the best");
}

static void testDuck()
{
  Runner r(seed);
  r.enter(0, VIEW, 0);
  r.gesture(In::Tap, 0);
  r.touch(true, HGT - 1, HGT);
  r.tick(16, VIEW);
  CHECK(r.sim().ducking && tone(r, 420), "lower half ducks");
}

static void testLongGap()
{
  Runner r(seed);
  r.enter(0, VIEW, 0);
  r.gesture(In::Tap, 0);
  float d0 = r.sim().dist;
  r.tick(5000, VIEW);  // a 5 s stall plays as 0.1 s
  float moved = r.sim().dist - d0;
  CHECK(moved > 0 && moved < runner::SPEED0 * 0.11f, "moved %f", moved);
}

static void testZoneBanner()
{
  Runner r(seed);
  r.enter(0, VIEW, 0);
  r.gesture(In::Tap, 0);
  runner::Sim &s = const_cast<runner::Sim &>(r.sim());
  s.dist = 399.9f / runner::M_PER_CELL;  // just before the desert
  for (auto &o : s.obs) o.alive = false;
  s.next_x = s.dist + 1000;
  r.tick(10, VIEW);
  CHECK(r.zoneBanner(10) && r.zoneBanner(10 + Runner::ZONE_BANNER_MS - 1) && !r.zoneBanner(10 + Runner::ZONE_BANNER_MS), "banner");
}

static void testFall()
{
  Runner r(seed);
  r.enter(0, VIEW, 0);
  r.gesture(In::Tap, 0);
  runner::Sim &s = const_cast<runner::Sim &>(r.sim());
  for (auto &o : s.obs) o.alive = false;
  s.obs[0].alive = true, s.obs[0].type = runner::PIT, s.obs[0].x = s.dist, s.obs[0].w = 30;
  s.next_x = s.dist + 1000;
  r.tick(16, VIEW);
  CHECK(r.phase() == Ph::Dead && r.sim().fell, "fell");
  CHECK(r.tick(116, VIEW) && r.sim().y < 0, "sinks: %f", r.sim().y);
  for (int i = 0; i < 10; i++) r.tick(216 + i * 100, VIEW);
  CHECK(!r.tick(2000, VIEW) && r.sim().y <= Runner::FALL_TO, "stops: %f", r.sim().y);
}

int main()
{
  testFlow();
  testBestKept();
  testDuck();
  testLongGap();
  testZoneBanner();
  testFall();
  if (fails) {
    std::printf("runner: %d failure(s)\n", fails);
    return 1;
  }
  std::printf("runner: all passed\n");
  return 0;
}
