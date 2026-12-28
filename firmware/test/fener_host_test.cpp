// Host test for app/games/fener.h: pace, spawn rules, saves and misses, the bonus, game over and hi-scores, pause,
// the title taps and the sounds. Pure logic with injected time and a scripted random source.
//   g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -I firmware/src -o /tmp/fener_test firmware/test/fener_host_test.cpp firmware/src/app/games/fener.cpp && /tmp/fener_test

#include "app/games/fener.h"
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <vector>

using app::games::Fener;
using Ph = Fener::Phase;
using In = Fener::Input;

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

// Scripted random source: the values in order, then NEVER (no spawn).
constexpr uint32_t SPAWN = 0, NEVER = 0xFFFFFFFFu;
static std::vector<uint32_t> script;
static size_t pos = 0;
static uint32_t rng() { return pos < script.size() ? script[pos++] : NEVER; }
static void feed(std::initializer_list<uint32_t> v)
{
  script.assign(v);
  pos = 0;
}

static void drain(Fener &f)
{
  Fener::Tone t;
  while (f.takeTone(t)) {
  }
}

static bool hasTone(Fener &f, int hz)
{
  Fener::Tone t;
  bool found = false;
  while (f.takeTone(t)) found |= t.hz == hz;
  return found;
}

// A started game in Run at time 'now', with the given random script for the ticks.
static int64_t running(Fener &f, int game, std::initializer_list<uint32_t> v, int64_t now = 1000)
{
  feed(v);
  f.enter(0, 0, false);
  f.start(game, now);
  drain(f);
  now += Fener::READY_MS;
  f.tick(now);
  return now;
}

// Ticks until the next step happens (the tick interval of the current score).
static int64_t step(Fener &f, int64_t now)
{
  now += (int64_t)f.tickMs();
  f.tick(now);
  return now;
}

static void testPace()
{
  Fener f(rng);
  f.start(0, 0);
  CHECK(f.tickMs() == 650, "%f", f.tickMs());
  f.testScore(150);
  CHECK(std::fabs(f.tickMs() - (650 - 30 - 50 * 0.9f)) < 0.01f, "%f", f.tickMs());
  f.testScore(999);
  CHECK(f.tickMs() == 380 - 98 * 0.9f || f.tickMs() >= 320, "%f", f.tickMs());
  f.testScore(1000);  // after the wrap the speed keeps the 500 level
  CHECK(f.tickMs() == 650 - 5 * 30, "%f", f.tickMs());
  f.start(1, 0);
  CHECK(f.tickMs() == 520, "%f", f.tickMs());
  f.testScore(950);
  CHECK(f.tickMs() >= 260, "%f", f.tickMs());
  f.testScore(5000);
  CHECK(f.tickMs() == 520 - 25 * 5, "wrap at 5000 is the 0 hundred, floored at 500: %f", f.tickMs());
}

static void testReady()
{
  Fener f(rng);
  f.enter(0, 0, true);
  f.start(0, 100);
  Fener::Tone t;
  CHECK(f.takeTone(t) && t.hz == 1760 && t.count == 2 && t.gap == 90, "start beeps twice");
  CHECK(f.phase() == Ph::Ready, "ready");
  f.tick(100 + Fener::READY_MS - 1);
  CHECK(f.phase() == Ph::Ready, "still ready");
  CHECK(f.tick(100 + Fener::READY_MS), "changes");
  CHECK(f.phase() == Ph::Run, "runs");
}

// A ship born at the first step walks P5..P1 and reaches the rocks at the 7th step: saved in the lit lane.
static void testSave()
{
  Fener f(rng);
  int64_t now = running(f, 0, { SPAWN, 0 });  // spawn, lane pick 0 % 3 = lane 0
  f.touchDown(10, now);                        // keeper to lane 0
  CHECK(f.keeper() == 0, "keeper %d", f.keeper());
  now = step(f, now);
  CHECK(f.ships() == 1 && f.ship(0).lane == 0 && f.ship(0).pos == Fener::SPAWN_POS, "born");
  for (int i = 0; i < Fener::POSITIONS; i++) now = step(f, now);
  CHECK(f.ships() == 1 && f.ship(0).pos == 1, "at P1: %d", f.ships() ? f.ship(0).pos : -1);
  drain(f);
  now = step(f, now);
  CHECK(f.ships() == 0 && f.score() == 1 && f.turned(0) && f.misses() == 0, "saved: score %d", f.score());
  f.tick(now + 20);
  CHECK(hasTone(f, 2000), "save sound");
  now = step(f, now);
  CHECK(!f.turned(0), "the saved pose shows one tick");
}

static void testMissAndCrash()
{
  Fener f(rng);
  int64_t now = running(f, 0, { SPAWN, 2 });  // lane 2; the keeper stays on lane 1
  for (int i = 0; i < Fener::POSITIONS + 2; i++) now = step(f, now);
  CHECK(f.misses() == 1 && f.wreck(2) && f.phase() == Ph::Crash, "wrecked: misses %d", f.misses());
  f.tick(now + Fener::CRASH_FREEZE_MS - 1);
  CHECK(f.phase() == Ph::Crash, "frozen");
  f.tick(now + Fener::CRASH_FREEZE_MS);
  CHECK(f.phase() == Ph::Run && !f.wreck(2), "back to run");
}

// Three wrecks end the game; a score above the hi-score replaces it.
static void testOver()
{
  Fener f(rng);
  feed({ SPAWN, 0 });
  f.enter(0, 5, false);
  f.start(1, 0);
  int64_t now = Fener::READY_MS;
  f.tick(now);
  f.touchDown(10, now);
  for (int i = 0; i < Fener::POSITIONS + 2; i++) now = step(f, now);
  CHECK(f.score() == 1, "one save");
  for (int m = 0; m < Fener::MAX_MISS; m++) {
    feed({ SPAWN, 1 });  // lane 1 is free: 1 % 3
    now += 2000;
    f.tick(now);  // out of the crash freeze
    f.touchDown(150, now);  // the keeper waits on lane 2
    while (f.misses() == m && f.phase() != Ph::Over) {
      now = step(f, now);
      f.touchDown(150, now);
    }
  }
  CHECK(f.phase() == Ph::Over && f.misses() == 3, "over: %d", f.misses());
  CHECK(!f.newHi() && f.hi(1) == 5, "1 is not above 5");
  f.tick(now + Fener::OVER_TOTAL_MS - 1);
  CHECK(f.phase() == Ph::Over, "over still");
  f.tick(now + Fener::OVER_TOTAL_MS);
  CHECK(f.phase() == Ph::Title, "title");

  // a new hi-score
  Fener g(rng);
  feed({});
  g.enter(0, 0, false);
  g.start(0, 0);
  g.testScore(42);
  now = Fener::READY_MS;
  g.tick(now);
  for (int m = 0; m < Fener::MAX_MISS; m++) {
    feed({ SPAWN, 0 });
    now += 2000;
    g.tick(now);
    g.touchDown(150, now);
    while (g.misses() == m && g.phase() != Ph::Over) now = step(g, now);
  }
  drain(g);  // the crash tunes; the over tune starts on the next tick
  CHECK(g.phase() == Ph::Over && g.newHi() && g.hi(0) == 42 && g.hi(1) == 0, "hi %d", g.hi(0));
  // equal to the hi-score is not a new one
  Fener e(rng);
  feed({});
  e.enter(0, 0, false);
  e.start(0, 0);
  now = Fener::READY_MS;
  e.tick(now);
  for (int m = 0; m < Fener::MAX_MISS; m++) {
    feed({ SPAWN, 0 });
    now += 2000;
    e.tick(now);
    e.touchDown(150, now);
    while (e.misses() == m && e.phase() != Ph::Over) now = step(e, now);
  }
  CHECK(e.phase() == Ph::Over && !e.newHi(), "0 on a 0 hi-score");
  g.tick(now + 1);
  CHECK(hasTone(g, 400), "over tune");
}

// A lane takes a new ship only when its P4, P5 and birth place are empty; at a slow tick the next ship may go elsewhere.
static void testGap()
{
  Fener f(rng);
  int64_t now = running(f, 0, { SPAWN, 0, SPAWN, 0, SPAWN, 0 });
  now = step(f, now);  // lane 0 born (pos 6)
  now = step(f, now);  // lane 0 at 5: busy; free lanes 1, 2; pick 0 -> lane 1
  CHECK(f.ships() == 2 && f.ship(1).lane == 1, "second ship lane %d", f.ships() > 1 ? f.ship(1).lane : -1);
  now = step(f, now);  // lane 0 at 4 busy, lane 1 at 5 busy -> lane 2
  CHECK(f.ships() == 3 && f.ship(2).lane == 2, "third lane %d", f.ships() > 2 ? f.ship(2).lane : -1);
  feed({ SPAWN, 0 });
  now = step(f, now);  // Game A below 500: at most 3 ships
  CHECK(f.ships() == 3, "max 3 ships: %d", f.ships());
}

// Below FAST_TICK_MS, right after a spawn only the same lane may take the next ship.
static void testFastTick()
{
  Fener f(rng);
  feed({ SPAWN, 1 });
  f.enter(0, 0, false);
  f.start(1, 0);
  f.testScore(900);  // Game B at 900: tick 520-225-0 = 295 < 400
  int64_t now = Fener::READY_MS;
  f.tick(now);
  CHECK(f.tickMs() < Fener::FAST_TICK_MS, "%f", f.tickMs());
  now = step(f, now);  // lane 1 born
  CHECK(f.ships() == 1 && f.ship(0).lane == 1, "born lane 1");
  feed({ SPAWN, 0 });
  now = step(f, now);  // lane 1 busy (pos 5), others barred by the fast rule: no spawn
  CHECK(f.ships() == 1, "no second ship: %d", f.ships());
  feed({ SPAWN, 0 });
  now = step(f, now);  // no spawn last tick: any free lane (0 or 2), pick 0 -> lane 0
  CHECK(f.ships() == 2 && f.ship(1).lane == 0, "lane %d", f.ships() > 1 ? f.ship(1).lane : -1);
}

// Crossing 300 clears the misses; with none to clear it gives 20 saves at double points.
static void testBonus()
{
  Fener f(rng);
  int64_t now = running(f, 0, { SPAWN, 2 });
  for (int i = 0; i < Fener::POSITIONS + 2; i++) now = step(f, now);
  CHECK(f.misses() == 1, "a miss");
  f.testScore(299);
  feed({ SPAWN, 0 });
  now += 2000;
  f.tick(now);
  f.touchDown(10, now);
  while (f.score() == 299) now = step(f, now);
  CHECK(f.score() == 300 && f.misses() == 0 && f.bonusLeft() == 0, "misses cleared: %d %d", f.misses(), f.bonusLeft());

  Fener g(rng);
  now = running(g, 0, { SPAWN, 0 });
  g.testScore(699);
  g.touchDown(10, now);
  while (g.score() == 699) now = step(g, now);
  CHECK(g.score() == 700 && g.bonusLeft() == Fener::BONUS_SAVES, "bonus %d", g.bonusLeft());
  feed({ SPAWN, 0 });
  int before = g.score();
  while (g.score() == before) now = step(g, now);
  CHECK(g.score() == before + 2 && g.bonusLeft() == Fener::BONUS_SAVES - 1, "double: %d", g.score() - before);
}

static void testPause()
{
  Fener f(rng);
  int64_t now = running(f, 0, {});
  f.tick(now + Fener::AUTO_PAUSE_MS - 1);
  CHECK(f.phase() == Ph::Run, "not yet");
  f.touchDown(100, now + Fener::AUTO_PAUSE_MS - 1);  // input resets the idle time
  f.tick(now + Fener::AUTO_PAUSE_MS + 10);
  CHECK(f.phase() == Ph::Run, "input keeps it running");
  now += 2 * Fener::AUTO_PAUSE_MS;
  f.tick(now);
  CHECK(f.phase() == Ph::Pause, "auto pause");
  CHECK(f.gesture(In::Tap, 300, 80, now), "tap taken");
  CHECK(f.phase() == Ph::Run, "resumed");
  feed({ SPAWN, 0 });
  f.tick(now + Fener::RESUME_DELAY_MS - 1);
  CHECK(f.ships() == 0, "no step before the resume delay");
  f.tick(now + Fener::RESUME_DELAY_MS);
  CHECK(f.ships() == 1, "the first step after the delay");
  // hold pauses
  f.gesture(In::Hold, 300, 80, now + 800);
  CHECK(f.phase() == Ph::Pause, "hold pauses");
  CHECK(!f.gesture(In::Other, 300, 80, now + 900), "a swipe in pause goes to the framework");
  CHECK(!f.swipesLocked(), "swipes free in pause");
}

static void testTitle()
{
  Fener f(rng);
  f.enter(3, 4, true);
  CHECK(!f.touchDown(50, 0), "title: touch-down not taken");
  CHECK(f.gesture(In::Tap, 500, 10, 0) && !f.click() && f.phase() == Ph::Title, "click off");
  Fener::Tone t;
  CHECK(f.takeTone(t) && t.hz == 523, "off beep");
  f.gesture(In::Tap, 500, 10, 0);
  CHECK(f.click() && f.takeTone(t) && t.hz == 1046, "on again");
  CHECK(!f.gesture(In::Other, 100, 100, 0), "title swipe goes to the framework");
  f.gesture(In::Tap, Fener::TITLE_SPLIT_X - 1, 100, 0);
  CHECK(f.phase() == Ph::Ready && f.game() == 0 && f.swipesLocked(), "Game A");
  f.enter(3, 4, true);
  f.gesture(In::Tap, Fener::TITLE_SPLIT_X, 100, 0);
  CHECK(f.game() == 1, "Game B");
  // lanes by y
  int64_t now = running(f, 0, {});
  for (int y : { 0, 68, 69, 116, 117, 171 }) {
    f.touchDown(y, now);
    int want = y < 69 ? 0 : y < 117 ? 1 : 2;
    CHECK(f.keeper() == want, "y %d lane %d", y, f.keeper());
  }
}

// The tick click: only with click on, on a step without another sound.
static void testClick()
{
  Fener f(rng);
  feed({});
  f.enter(0, 0, true);
  f.start(0, 0);
  int64_t now = Fener::READY_MS;
  f.tick(now);
  drain(f);
  now = step(f, now);
  CHECK(hasTone(f, 1000), "click");
  Fener g(rng);
  now = running(g, 0, {});
  now = step(g, now);
  CHECK(!hasTone(g, 1000), "no click when off");
}

int main()
{
  testPace();
  testReady();
  testSave();
  testMissAndCrash();
  testOver();
  testGap();
  testFastTick();
  testBonus();
  testPause();
  testTitle();
  testClick();
  if (fails) {
    std::printf("fener: %d failure(s)\n", fails);
    return 1;
  }
  std::printf("fener: all passed\n");
  return 0;
}
