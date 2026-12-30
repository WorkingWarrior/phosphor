// Host test of the settings page's interaction rules (model/settings_menu).
//   g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -I firmware/src -o /tmp/settings_menu_test firmware/test/settings_menu_host_test.cpp firmware/src/model/settings_menu.cpp && /tmp/settings_menu_test
#include <cstdio>

#include "model/settings_menu.h"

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

using namespace model::settings_menu;

static void list()
{
  CHECK(listTop(0, 13) == 0, "first");
  CHECK(listTop(2, 13) == 0, "middle of the first window");
  CHECK(listTop(3, 13) == 1, "scrolls with the selection");
  CHECK(listTop(12, 13) == 8, "last window: %d", listTop(12, 13));
  CHECK(listTop(4, 3) == 0, "short list");
}

static void taps()
{
  const Layout L = { 214, 19, 30, 426, 300, 552 };
  TapResult r = tap(L, 0, 13, 50, 19, false, false);
  CHECK(r.what == Tap::Row && r.item == 0, "first row: %d %d", (int)r.what, r.item);
  r = tap(L, 0, 13, 50, 19 + 4 * 30, false, false);
  CHECK(r.what == Tap::Row && r.item == 4, "fifth row: %d", r.item);
  r = tap(L, 10, 13, 50, 19 + 2 * 30, false, false);  // window 8..12
  CHECK(r.what == Tap::Row && r.item == 10, "row in a scrolled window: %d", r.item);
  r = tap(L, 0, 13, 50, 0, false, false);
  CHECK(r.what == Tap::Row && r.item == 0, "above the rows: the first");
  r = tap(L, 0, 13, 50, 171, false, false);
  CHECK(r.what == Tap::Row && r.item == 4, "below: the last shown");
  CHECK(tap(L, 0, 13, 250, 80, false, false).what == Tap::Back, "back zone");
  CHECK(tap(L, 0, 13, 600, 80, false, false).what == Tap::Next, "next zone");
  CHECK(tap(L, 0, 13, 400, 80, false, false).what == Tap::Value, "the value");
  CHECK(tap(L, 0, 13, 400, 80, true, false).what == Tap::Back, "help: left half");
  CHECK(tap(L, 0, 13, 430, 80, true, false).what == Tap::Next, "help: right half");
  CHECK(tap(L, 0, 13, 600, 80, false, true).what == Tap::None, "a fixed panel takes no taps");
  CHECK(tap(L, 0, 13, 50, 80, false, true).what == Tap::Row, "but the list does");
}

static void steps()
{
  CHECK(brightnessStep(80, 1) == 90 && brightnessStep(80, -1) == 70, "tens");
  CHECK(brightnessStep(85, 1) == 90 && brightnessStep(85, -1) == 80, "to the tens: %d %d", brightnessStep(85, 1), brightnessStep(85, -1));
  CHECK(brightnessStep(100, 1) == 100 && brightnessStep(10, -1) == 5 && brightnessStep(5, -1) == 5, "ends");
  CHECK(brightnessStep(5, 1) == 10, "up from the floor");
  CHECK(cycleStep(0, 1) == 1 && cycleStep(1, 1) == 5 && cycleStep(5, 1) == 15 && cycleStep(15, 1) == 0, "cycle up");
  CHECK(cycleStep(0, -1) == 15, "cycle down wraps");
  CHECK(cycleStep(7, 1) == 1 && cycleStep(7, -1) == 15, "unknown value: from the first");
  CHECK(wrapStep(12, 1, 13) == 0 && wrapStep(0, -1, 13) == 12 && wrapStep(3, 1, 0) == 0, "wrap");
}

int main()
{
  list();
  taps();
  steps();
  if (fails) {
    std::printf("%d FAILED\n", fails);
    return 1;
  }
  std::printf("settings menu host test: all passed\n");
  return 0;
}
