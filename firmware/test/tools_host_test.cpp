// Host test for app/tools.h: the five tools' rules (spirit level, coin, box breathing, scoreboard, lamp). Pure logic with
// injected time, readings and random bits.
//   g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -I firmware/src -o /tmp/tools_test firmware/test/tools_host_test.cpp firmware/src/app/tools.cpp && /tmp/tools_test

#include "app/tools.h"
#include <cmath>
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

static bool near(float a, float b) { return std::fabs(a - b) < 0.05f; }

static void level()
{
  app::Tilt t = app::tiltFromGravity(0, 0, 1);
  CHECK(t.flat && near(t.ax, 0) && near(t.ay, 0), "flat %f %f", t.ax, t.ay);
  t = app::tiltFromGravity(0.5f, 0, 0.866f);
  CHECK(t.flat && near(t.ax, 30), "30 deg on x: %f", t.ax);
  t = app::tiltFromGravity(0, -1, 0.1f);
  CHECK(!t.flat && near(t.ay, std::asin(0.1f / std::sqrt(1.01f)) * 57.2958f), "on its edge the second angle is z: %f", t.ay);
  t = app::tiltFromGravity(0, 0, 0);
  CHECK(t.flat == false && near(t.ax, 0), "no reading: no NaN");

  app::Level l;
  l.load(1.0f, -2.0f);
  app::Tilt raw{ 1.2f, -2.1f, true };
  app::Tilt r = l.relative(raw);
  CHECK(near(r.ax, 0.2f) && near(r.ay, -0.1f) && app::Level::isLevel(r), "relative to the saved zero");
  CHECK(!app::Level::isLevel({ 0.5f, 0, true }), "0.5 deg is not level");
  CHECK(!l.note(0), "no note at first");
  l.setZero({ 3, 4, true }, 1000);
  CHECK(near(l.zeroX(), 3) && near(l.zeroY(), 4) && l.note(2799) && !l.note(2800) && !l.noteCleared(), "zero set");
  l.clearZero(5000);
  CHECK(l.zeroX() == 0 && l.zeroY() == 0 && l.note(5000) && l.noteCleared(), "zero cleared");
  l.enter();
  CHECK(!l.note(5000), "entering drops the note");
}

static void coin()
{
  app::Coin c;
  c.enter(0);
  CHECK(c.lastFace() == -1 && !c.flipping(), "fresh");
  CHECK(!c.tick(500, 1.0f, true) && !c.flipping(), "no shake flip in the entry cool-down");
  CHECK(c.flip(1000, true) && c.flipping() && !c.flip(1100, false), "tap flips once");
  app::Coin::Pose p0 = c.pose(1000);
  CHECK(near(p0.c, 1) && p0.hop == 0, "starts face on");
  CHECK(!c.tick(1999, 0, false), "still in the air");
  CHECK(c.tick(2000, 0, false) && c.lastFace() == 1 && c.count(1) == 1 && c.count(0) == 0, "lands tails");
  app::Coin::Pose p = c.pose(2000);
  CHECK(p.face == 1 && p.c == 1, "rests on its face");
  CHECK(!c.tick(2700, 1.0f, false) && !c.flipping(), "landing cool-down");
  CHECK(!c.tick(2801, 0.5f, false) && !c.flipping(), "a small shake does nothing");
  CHECK(!c.tick(2802, 0.6f, false) && c.flipping(), "a shake flips");
  // the last frames of a flip show the face it lands on
  app::Coin::Pose q = c.pose(2802 + 990);
  CHECK(q.face == 0, "heads flip ends heads up: c=%f", q.c);
  c.tick(3802, 0, false);
  CHECK(c.count(0) == 1 && c.lastFace() == 0, "landed heads");
  c.reset();
  CHECK(c.count(0) == 0 && c.count(1) == 0 && c.lastFace() == -1, "reset");
}

static void breathe()
{
  app::Breathe b;
  b.enter();
  CHECK(b.fresh() && !b.running() && b.beep() && b.secondsLeft() == 4, "fresh");
  CHECK(b.size(36, 132) == 36, "starts small");
  CHECK(!b.tick(1000), "paused: nothing");
  CHECK(b.toggle(1000) && b.running() && !b.fresh(), "tap runs");
  CHECK(!b.tick(3000) && b.elapsed() == 2000 && b.secondsLeft() == 2, "half way in");
  CHECK(b.size(36, 132) == 84, "eased half way: %d", b.size(36, 132));
  CHECK(b.tick(5000) && b.phase() == 1 && b.elapsed() == 0 && b.size(36, 132) == 132, "hold");
  b.tick(6000);
  CHECK(!b.toggle(6000) && !b.tick(60000) && b.elapsed() == 1000, "pause keeps time");
  b.toggle(60000);
  b.tick(63000);
  b.tick(67000);
  CHECK(b.phase() == 3 && b.cycles() == 0, "second hold");
  CHECK(b.tick(71000) && b.phase() == 0 && b.cycles() == 1, "a cycle");
  b.toggleBeep();
  CHECK(!b.beep(), "beep off");
  CHECK(app::Breathe::toneHz(0) == 523 && app::Breathe::toneHz(2) == 392, "tones");
  b.enter();
  CHECK(b.fresh() && !b.beep(), "enter resets the run, not the beep");
}

static void score()
{
  app::Score s;
  using Tap = app::Score::Tap;
  for (int i = 0; i < 120; i++) s.tap(0, false, 0);
  CHECK(s.points(0) == 99 && s.points(1) == 0, "capped at 99");
  s.hold(1, false);
  CHECK(s.points(1) == 0, "not below 0");
  s.hold(0, false);
  CHECK(s.points(0) == 98, "hold takes one off");
  s.hold(0, true);
  CHECK(s.points(0) == 98, "hold on the reset key does nothing");
  CHECK(s.tap(0, true, 1000) == Tap::Armed && s.armed(1000) && s.points(0) == 98, "first tap arms");
  CHECK(!s.tick(2999) && s.tick(3000) && !s.armed(3000) && !s.arming(), "arming runs out");
  s.tap(0, true, 4000);
  CHECK(s.tap(0, true, 5999) == Tap::Reset && s.points(0) == 0 && !s.arming(), "second tap resets");
  s.tap(1, false, 6000);
  s.tap(0, true, 7000);
  CHECK(s.tap(0, true, 9000) == Tap::Armed && s.points(1) == 1, "too late: arms again");
}

static void lamp()
{
  app::Lamp l;
  l.enter(0);
  CHECK(l.nameShown(0) && !l.tick(1499) && l.tick(1500) && !l.nameShown(1500), "name on entry");
  CHECK(l.rgb(0) == 0xFFBE6E && l.darkInk(), "warm white");
  for (int i = 0; i < 3; i++) l.tap(2000);
  CHECK(l.index() == 3 && l.rgb(0) == 0xFF0000 && !l.darkInk() && l.nameShown(3499), "red, white name");
  for (int i = 0; i < 3; i++) l.tap(2000);
  CHECK(l.rainbow() && l.rgb(0) == 0xFF0000 && l.rgb(45 * 120) == 0x00FF00 && l.darkInk(), "rainbow");
  l.tap(2000);
  CHECK(l.index() == 0, "wraps");
  CHECK(app::Lamp::brighter(45) == 50 && app::Lamp::brighter(100) == 100 && app::Lamp::brighter(5) == 10, "brighter");
  CHECK(app::Lamp::dimmer(50) == 40 && app::Lamp::dimmer(45) == 40 && app::Lamp::dimmer(10) == 5 && app::Lamp::dimmer(5) == 5, "dimmer");
}

int main()
{
  level();
  coin();
  breathe();
  score();
  lamp();
  if (fails) {
    std::printf("%d FAILED\n", fails);
    return 1;
  }
  std::printf("tools host test: all passed\n");
  return 0;
}
