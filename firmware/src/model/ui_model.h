#pragma once

// Presentation model: the page ring and its visibility, the auto page, first-visit hints, the banner and the global
// gesture rules. No LVGL, no theme, no hardware, no NVS: the caller passes time and visibility, persists what changed
// and draws the result. Owned by the UI task (architecture/gui-lvgl/02-target-architecture.md 4.7).

#include <cstdint>
#include <string>

namespace model {

// Same values and order as today's Mode (core/state.h); MODE_NAMES stays the public vocabulary.
enum class Page : uint8_t {
  Clock, Info, Message, Image, Aquarium, AquariumNight, Radio, Weather, Timer, Snow, Fire, Sea, Study, Wave, Lava,
  Hourglass, Settings, Tools, Play, App
};

// The page on screen, owned by the UI task (until GUI refactor stage 4 it was DeviceState in core/state.h).
struct Nav {
  Page page = Page::Clock;
  Page home = Page::Clock;  // where taps on a message or image and timeouts return
  int64_t until_ms = 0;     // 0 = a message or image stays until a key
  std::string message, message_title;
};
extern Nav nav_state;  // the one instance (ui_model.cpp)
inline Nav &nav() { return nav_state; }

// The swipe ring, in order. key is what "hide=" in the settings file and the web page use; en is the English name
// (translated by the caller).
struct PageInfo {
  Page page;
  const char *key, *en;
  bool can_hide;
};
extern const PageInfo PAGES[];
constexpr int PAGE_COUNT = 15;

int ringIndex(Page p);  // position in PAGES, -1 if the page is not a ring page
bool ambient(Page p);   // pages the auto page turns through: the ones that only show something
const char *hintFor(Page p);  // the first-visit hint (English), nullptr if none

// What decides whether a ring page is on the ring: pages hidden in the settings (bit = ring index) and whether the
// menu pages list any app.
struct RingFilter {
  uint32_t hidden = 0;
  bool tools_listed = true, play_listed = true;
};
bool listed(int ring_index, const RingFilter &f);  // the menu page has apps (Clock .. Settings: always)
bool inRing(int ring_index, const RingFilter &f);  // listed and not hidden
// The next page in the ring from cur, dir = +1 / -1. A page off the ring (cur not on it) counts from Clock.
Page step(Page cur, int dir, const RingFilter &f);

// Auto page: after `minutes` without a touch, and then every `minutes`, the next ambient page of the ring.
class AutoPage {
 public:
  void touched(int64_t now) { last_touch_ = now; }
  // Returns true and sets next when it turns.
  bool tick(int64_t now, Page cur, int minutes, bool ringing, const RingFilter &f, Page &next);

 private:
  int64_t last_touch_ = 0, last_cycle_ = 0;
};

// One-line banner over the bottom of the page: first-visit hints and prompts. prompt = the low-battery question (a tap
// answers yes).
class Banner {
 public:
  void show(const char *en, int64_t now, uint32_t ms)
  {
    text_ = en;
    until_ = now + ms;
  }
  void clear() { until_ = 0; }
  bool on(int64_t now) const { return until_ && until_ - now > 0; }
  bool pending() const { return until_ != 0; }  // shown, or timed out but not yet cleared by tick()
  const char *text() const { return text_; }
  bool prompt = false;
  // Clears a timed-out banner (true: redraw). The prompt flag ends with the banner.
  bool tick(int64_t now)
  {
    bool expired = until_ && !on(now);
    if (expired) until_ = 0;
    if (!until_) prompt = false;
    return expired;
  }

 private:
  const char *text_ = "";
  int64_t until_ = 0;
};

// First-visit hints: each ring page shows its hint the first time it is entered. seen: bit = Page value (NVS
// "hints2", persisted by the caller when enter() reports a change).
class Hints {
 public:
  static constexpr uint32_t SHOW_MS = 3000;
  uint32_t seen = 0;
  // A page was entered: the hint to show (English) or nullptr. Marks it seen.
  const char *enter(Page p);
  // Before the Tools page the bits counted ring positions (NVS "hints", 13 pages): carried over by page.
  static uint32_t migrate(uint16_t old_bits);
};

// Global gesture rules (4.7): what a gesture means before any page sees it.
enum class Gesture : uint8_t { Tap, LongPress, SwipeLeft, SwipeRight, SwipeUp, SwipeDown };
enum class Route : uint8_t {
  AcceptPrompt,  // tap on the low-battery question: yes
  StopAlarm,     // any touch stops a ringing alarm
  SilenceTimer,  // ... and a finished egg timer
  ToApp,         // an open app gets it first (it may decline: then route(…, app_declined=true) again)
  NextPage, PrevPage,
  SettingsStep,  // vertical swipe on Settings walks the list (arg = +1 finger up / -1)
  Volume,        // vertical swipe elsewhere: volume (arg = delta)
  PageHold,      // long press on the page
  PageTap,       // tap on the page
};
struct RouteIn {
  Page page;
  bool prompt_on, ringing, timer_done;
  bool app_open;      // page == App with an app
  bool app_declined;  // the app did not take it
  int volume;         // for the step size
};
Route route(Gesture g, const RouteIn &in, int &arg);
// Volume steps: 5 below 20 %, 10 above.
int volumeStep(int volume, bool up);

}  // namespace model
