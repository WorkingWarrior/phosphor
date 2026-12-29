// Host test for the presentation model (model/ui_model.h): ring order and visibility, page stepping, the auto page,
// first-visit hints and their migration, the banner, the global gesture rules and the pages' tap intents
// (model/intents.h).
//   g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -I firmware/src -o /tmp/model_test firmware/test/model_host_test.cpp firmware/src/model/ui_model.cpp firmware/src/model/intents.cpp && /tmp/model_test

#include "model/ui_model.h"
#include "model/intents.h"
#include <cstdio>
#include <cstring>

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

using namespace model;

static void ring()
{
  CHECK(PAGES[0].page == Page::Clock && PAGES[PAGE_COUNT - 1].page == Page::Settings, "ends");
  CHECK(!PAGES[0].can_hide && !PAGES[PAGE_COUNT - 1].can_hide, "clock and settings cannot hide");
  for (int i = 0; i < PAGE_COUNT; i++) CHECK(ringIndex(PAGES[i].page) == i, "index %d", i);
  CHECK(ringIndex(Page::App) == -1 && ringIndex(Page::Message) == -1, "not ring pages");
  RingFilter all;
  Page p = Page::Clock;
  for (int i = 1; i <= PAGE_COUNT; i++) {
    p = step(p, 1, all);
    CHECK(p == PAGES[i % PAGE_COUNT].page, "forward %d", i);
  }
  CHECK(step(Page::Clock, -1, all) == Page::Settings, "backwards wraps");
  RingFilter f;
  f.hidden = (1u << ringIndex(Page::Radio)) | (1u << ringIndex(Page::Weather)) | 1u;  // bit 0 = clock: ignored
  f.tools_listed = false;
  CHECK(step(Page::Clock, 1, f) == Page::Timer, "hidden skipped");
  CHECK(inRing(0, f), "clock cannot be hidden");
  CHECK(step(Page::Lava, 1, f) == Page::Play, "unlisted tools skipped");
  CHECK(!listed(ringIndex(Page::Tools), f) && listed(ringIndex(Page::Play), f), "listed");
  CHECK(step(Page::App, 1, all) == Page::Radio, "off the ring counts from clock");
  RingFilter none;
  none.hidden = 0xFFFFFFFFu;
  none.tools_listed = none.play_listed = false;
  CHECK(step(Page::Clock, 1, none) == Page::Settings && step(Page::Settings, 1, none) == Page::Clock, "minimal ring");
}

static void autoPage()
{
  RingFilter f;
  AutoPage a;
  Page next = Page::Clock;
  CHECK(!a.tick(1000, Page::Clock, 0, false, f, next), "off");
  CHECK(!a.tick(59999, Page::Clock, 1, false, f, next), "not before a minute");
  CHECK(a.tick(60000, Page::Clock, 1, false, f, next) && next == Page::Weather, "clock -> weather");
  CHECK(!a.tick(60001, Page::Weather, 1, false, f, next), "waits another period");
  CHECK(a.tick(120000, Page::Weather, 1, false, f, next) && next == Page::Aquarium, "weather -> aquarium (skips non-ambient)");
  CHECK(!a.tick(999999, Page::Radio, 1, false, f, next), "not on a non-ambient page");
  CHECK(!a.tick(999999, Page::Lava, 1, true, f, next), "not while ringing");
  a.touched(1000000);
  CHECK(!a.tick(1059999, Page::Lava, 1, false, f, next), "a touch restarts the wait");
  CHECK(a.tick(1060000, Page::Lava, 1, false, f, next) && next == Page::Clock, "lava wraps to clock");
  f.hidden = 1u << ringIndex(Page::Weather);
  CHECK(a.tick(1200000, Page::Clock, 1, false, f, next) && next == Page::Aquarium, "hidden skipped");
}

static void hints()
{
  Hints h;
  const char *t = h.enter(Page::Clock);
  CHECK(t && !std::strcmp(t, "TAP THE BELL: ALARM ON/OFF"), "clock hint");
  CHECK(h.seen == (1u << (int)Page::Clock), "seen bit = page value");
  CHECK(!h.enter(Page::Clock), "once");
  CHECK(!h.enter(Page::App) && h.seen == (1u << (int)Page::Clock), "no hint, no bit");
  for (int i = 0; i < PAGE_COUNT; i++) CHECK(hintFor(PAGES[i].page), "every ring page has a hint: %d", i);
  // old bits: ring positions of the 13-page ring
  uint32_t m = Hints::migrate((1 << 0) | (1 << 3) | (1 << 12));
  CHECK(m == ((1u << (int)Page::Clock) | (1u << (int)Page::Timer) | (1u << (int)Page::Settings)), "migrate %x", m);
}

static void banner()
{
  Banner b;
  CHECK(!b.on(0) && !b.pending(), "empty");
  b.show("X", 1000, 3000);
  b.prompt = true;
  CHECK(b.on(3999) && !b.tick(3999) && b.prompt, "shown");
  CHECK(!b.on(4000) && b.pending(), "timed out, not cleared");
  CHECK(b.tick(4000) && !b.pending() && !b.prompt, "cleared with its prompt");
  CHECK(!b.tick(5000), "once");
}

static RouteIn rin(Page p)
{
  RouteIn in{};
  in.page = p;
  in.volume = 30;
  return in;
}

static void routes()
{
  int arg;
  RouteIn in = rin(Page::Clock);
  CHECK(route(Gesture::SwipeLeft, in, arg) == Route::NextPage, "left");
  CHECK(route(Gesture::SwipeRight, in, arg) == Route::PrevPage, "right");
  CHECK(route(Gesture::SwipeUp, in, arg) == Route::Volume && arg == 10, "up 10 above 20");
  in.volume = 15;
  CHECK(route(Gesture::SwipeUp, in, arg) == Route::Volume && arg == 5, "up 5 below 20");
  in.volume = 20;
  CHECK(route(Gesture::SwipeUp, in, arg) == Route::Volume && arg == 10, "up from 20: 10");
  CHECK(route(Gesture::SwipeDown, in, arg) == Route::Volume && arg == -5, "down from 20: 5");
  in = rin(Page::Settings);
  CHECK(route(Gesture::SwipeUp, in, arg) == Route::SettingsStep && arg == 1, "settings: up walks down the list");
  CHECK(route(Gesture::SwipeDown, in, arg) == Route::SettingsStep && arg == -1, "settings: down");
  CHECK(route(Gesture::Tap, in, arg) == Route::PageTap && route(Gesture::LongPress, in, arg) == Route::PageHold, "page");
  // priorities: prompt (tap only) > alarm > timer > app
  in = rin(Page::App);
  in.app_open = true;
  CHECK(route(Gesture::SwipeLeft, in, arg) == Route::ToApp, "app first");
  in.app_declined = true;
  CHECK(route(Gesture::SwipeLeft, in, arg) == Route::NextPage, "declined: page rules");
  in.timer_done = true;
  CHECK(route(Gesture::SwipeLeft, in, arg) == Route::SilenceTimer, "any touch silences the timer");
  in.ringing = true;
  CHECK(route(Gesture::LongPress, in, arg) == Route::StopAlarm, "any touch stops the alarm");
  in.prompt_on = true;
  CHECK(route(Gesture::Tap, in, arg) == Route::AcceptPrompt, "tap answers the prompt");
  CHECK(route(Gesture::SwipeUp, in, arg) == Route::StopAlarm, "a swipe does not answer it");
}

// The pages' own taps (model/intents.h): the zones of the clock, radio and timer pages.
static uint8_t GROUPS_OF[6] = { 0, 1, 0, 2, 1, 0 };
static uint8_t groupOf(int i) { return GROUPS_OF[i]; }

static void intents()
{
  CHECK(clockTap(479, 100) == ClockTap::None && clockTap(480, 87) == ClockTap::None, "outside the alarm corner");
  CHECK(clockTap(480, 88) == ClockTap::AlarmToggle && clockTap(639, 115) == ClockTap::AlarmToggle, "switch row");
  CHECK(clockTap(552, 116) == ClockTap::HourUp && clockTap(553, 116) == ClockTap::MinuteUp, "hour | minute at x 553");

  CHECK(radioTap(300, 129, 7).kind == RadioTap::Kind::Toggle, "above the presets: play / stop");
  RadioTap t = radioTap(16 + 87 * 2, 130, 7);
  CHECK(t.kind == RadioTap::Kind::Group && t.group == 2, "third preset: %d", t.group);
  CHECK(radioTap(16 + 87 * 3, 150, 3).kind == RadioTap::Kind::None, "past the last preset");

  CHECK(presetStation(0, 1, 6, true, groupOf) == 0, "another genre: its first station");
  CHECK(presetStation(0, 0, 6, true, groupOf) == 2, "same genre playing: the next one in it");
  CHECK(presetStation(0, 5, 6, true, groupOf) == 0, "... wrapping round");
  CHECK(presetStation(0, 2, 6, false, groupOf) == 0, "same genre, radio off: its first");
  CHECK(presetStation(3, 0, 6, true, groupOf) == -1, "a genre with no station");

  CHECK(radioHold(422, 50) == RadioHold::NextEq && radioHold(421, 50) == RadioHold::NextSlot, "eq from x 422");
  CHECK(radioHold(338, 50) == RadioHold::None && radioHold(500, 130) == RadioHold::None, "elsewhere");

  CHECK(timerTap(300, 129).kind == TimerTap::Kind::StartPause, "above the buttons");
  CHECK(timerTap(0, 140).kind == TimerTap::Kind::AddMinutes && timerTap(0, 140).minutes == -1, "-1 MIN (clamped)");
  CHECK(timerTap(16 + 122 * 3, 140).minutes == 10, "+10 MIN");
  CHECK(timerTap(639, 171).kind == TimerTap::Kind::Reset, "reset");
}

int main()
{
  ring();
  autoPage();
  hints();
  banner();
  routes();
  intents();
  if (fails) {
    std::printf("%d FAILED\n", fails);
    return 1;
  }
  std::printf("model host test: all passed\n");
  return 0;
}
