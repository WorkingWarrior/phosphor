// Host test for the touch gesture classifier (ui/runtime/gesture.h): pins the product thresholds (50 px horizontal,
// 34 px vertical, 6/5 dominance, 700 ms hold, < 20 px hold movement) and the one-gesture-per-touch rule.
//   g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -I firmware/src -o /tmp/gesture firmware/test/gesture_host_test.cpp && /tmp/gesture

#include "ui/runtime/gesture.h"
#include <cstdio>

using gesture::Kind;

static int fails = 0;
#define CHECK(cond, ...)                                       \
  do {                                                         \
    if (!(cond)) {                                             \
      fails++;                                                 \
      std::printf("FAIL line %d: %s: ", __LINE__, #cond);     \
      std::printf(__VA_ARGS__);                                \
      std::printf("\n");                                       \
    }                                                          \
  } while (0)

static const char *name(Kind k)
{
  static const char *n[] = { "none", "tap", "hold", "left", "right", "up", "down" };
  return n[(int)k];
}

// One touch: down at (x0, y0) at t = 0, readings every 30 ms along a straight line to (x1, y1) reached at `ms`, then
// held there until `hold_ms`, then released. Counts the hold events; returns the release result.
static Kind touch(int x0, int y0, int x1, int y1, int ms, int hold_ms, int *holds = nullptr, bool used = false)
{
  gesture::Tracker t;
  t.down(x0, y0, 0);
  if (used) t.markUsed();
  int n = 0;
  for (int now = 30; now <= hold_ms; now += 30) {
    int f = ms > 0 ? (now >= ms ? 1000 : now * 1000 / ms) : 1000;
    if (t.move(x0 + (x1 - x0) * f / 1000, y0 + (y1 - y0) * f / 1000, now)) n++;
  }
  if (holds) *holds = n;
  return t.up();
}

int main()
{
  // The thresholds, edge by edge.
  CHECK(gesture::classifyRelease(-50, 0) == Kind::SwipeLeft, "50 px left is a swipe");
  CHECK(gesture::classifyRelease(50, 0) == Kind::SwipeRight, "50 px right is a swipe");
  CHECK(gesture::classifyRelease(49, 0) == Kind::Tap, "49 px is a tap");
  CHECK(gesture::classifyRelease(0, -34) == Kind::SwipeUp, "34 px up is a swipe");
  CHECK(gesture::classifyRelease(0, 34) == Kind::SwipeDown, "34 px down is a swipe");
  CHECK(gesture::classifyRelease(0, 33) == Kind::Tap, "33 px vertical is a tap");
  // dominance 6/5 in integer arithmetic: |dy| = 50 -> |dy| * 6 / 5 = 60, so |dx| must be at least 61
  CHECK(gesture::classifyRelease(61, 50) == Kind::SwipeRight, "61/50 is horizontal");
  // 60/50 is neither: horizontal fails the dominance (60 > 60 is false), vertical needs |dy| > |dx|: a tap
  CHECK(gesture::classifyRelease(60, 50) == Kind::Tap, "60/50 is a tap, got %s", name(gesture::classifyRelease(60, 50)));
  CHECK(gesture::classifyRelease(-30, 35) == Kind::SwipeDown, "35 down beats 30 sideways");
  CHECK(gesture::classifyRelease(-41, 35) == Kind::Tap, "41 sideways (< 50) and 35 down (not > 41): a tap");
  CHECK(gesture::classifyRelease(35, 35) == Kind::Tap, "35/35 is a tap (vertical needs |dy| > |dx|)");
  CHECK(gesture::classifyRelease(0, 0) == Kind::Tap, "no movement is a tap");

  // Whole touches.
  int holds = 0;
  CHECK(touch(300, 80, 300, 80, 0, 690, &holds) == Kind::Tap && holds == 0, "690 ms still: tap, no hold");
  CHECK(touch(300, 80, 300, 80, 0, 720, &holds) == Kind::None && holds == 1, "720 ms still: one hold, release is nothing");
  CHECK(touch(300, 80, 300, 80, 0, 3000, &holds) == Kind::None && holds == 1, "a long hold fires once");
  CHECK(touch(300, 80, 319, 80, 0, 720, &holds) == Kind::None && holds == 1, "19 px is still a hold");
  CHECK(touch(300, 80, 310, 90, 0, 720, &holds) == Kind::Tap && holds == 0, "10+10 = 20 px is no hold: %d", holds);
  CHECK(touch(300, 80, 200, 80, 200, 400, &holds) == Kind::SwipeLeft && holds == 0, "fast swipe left");
  CHECK(touch(300, 80, 300, 30, 200, 400, &holds) == Kind::SwipeUp && holds == 0, "swipe up");
  // a slow swipe that pauses longer than the hold time after moving away: the hold is measured from the start point
  CHECK(touch(300, 80, 400, 80, 300, 1500, &holds) == Kind::SwipeRight && holds == 0, "slow swipe, then still: swipe");
  // a swipe after a hold is no swipe: the hold already acted
  {
    gesture::Tracker t;
    t.down(300, 80, 0);
    int n = 0;
    for (int now = 30; now <= 750; now += 30) n += t.move(300, 80, now);
    for (int now = 780; now <= 900; now += 30) n += t.move(300 + (now - 750), 80, now);
    CHECK(n == 1 && t.up() == Kind::None, "hold then move: one hold, no swipe");
  }
  // used at touch-down (a game): neither a hold nor a gesture on release
  CHECK(touch(300, 80, 300, 80, 0, 100, &holds, true) == Kind::None, "used: no tap");
  CHECK(touch(300, 80, 100, 80, 100, 200, &holds, true) == Kind::None, "used: no swipe");
  // the release gesture is located at the touch-down point
  {
    gesture::Tracker t;
    t.down(120, 40, 0);
    t.move(10, 40, 100);
    CHECK(t.up() == Kind::SwipeLeft && t.x0() == 120 && t.y0() == 40 && t.x() == 10, "positions");
    CHECK(t.up() == Kind::None, "a second release without a touch is nothing");
    CHECK(!t.move(1, 1, 5000), "moves without a touch are nothing");
  }

  if (fails) {
    std::printf("%d failure(s)\n", fails);
    return 1;
  }
  std::printf("gesture: all checks passed\n");
  return 0;
}
