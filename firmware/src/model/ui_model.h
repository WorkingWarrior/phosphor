#pragma once

// Presentation model: the page ring and its visibility, the auto page, first-visit hints, the banner and the global
// gesture rules. No LVGL, no theme, no hardware, no NVS: the caller passes time and visibility, persists what changed
// and draws the result. Owned by the UI task (architecture/gui-lvgl/02-target-architecture.md 4.7).

#include <cstdint>
#include <string>
#include "views.h"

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

// ---------------------------------------------------------------------------------------------------------------------
// The pages on the device (pages.cpp): their state, what each shows, what a touch, a button or a /cmd does there. The
// UI task calls these; device state the model may not include comes through model::host() (host.h).
// ---------------------------------------------------------------------------------------------------------------------

struct Time;
namespace pages {

void begin();                // once the settings and the alarm and timer are loaded: the first-visit hints
void tick(const Time &now);  // every loop: hints, dimming, auto page, alarm, timer, the open app, motion
bool draws(Page p);          // a page with a screen of its own (not message, info, image)
bool isScene(Page p);        // the ambient pixel scenes
void clockView(const Time &now, ClockView &v);
void timerView(TimerView &v);
// The timer page's picture: the rocket stands, or flies launch_ms into the launch once the time is up.
bool timerDone(uint32_t &launch_ms);
bool forecastOn();           // the weather page shows the next days (a tap on it, for a while)
void weatherView(WeatherView &v);
void weatherSky(Sky &sky, bool &day);  // the sky the page shows: a /cmd sky preview or the real one
// The system pages: the status corner, information, the /text message, the Wi-Fi setup steps (ap_name: the setup
// network).
StatusView statusView();
void infoView(const Time &now, InfoView &v);
void messageView(MessageView &v);
void setupView(const char *ap_name, SetupView &v);
// The clock as Degraded's plain page shows it: "HH:MM" and "Wednesday 16 December 2026".
void plainClock(const Time &now, std::string &time, std::string &date);
// The radio page's view, all but the equalizer's levels, peaks and needles: the screen steps those (ui/scenes/radio_art)
// from radioEq's input, one step a frame.
void radioView(const Time &now, RadioView &v);
struct RadioEqIn {
  static constexpr int BANDS = 14;
  uint8_t bands[BANDS];
  bool vu;          // the VU meters are shown: rms is set
  float rms[2];
};
void radioEq(RadioEqIn &in);
struct RadioArtIn {
  int slot;  // app/radio/RadioLooks.h Slot
  bool playing;
  bool beat_on;
  float bpm, phase;
  uint32_t beats;
};
RadioArtIn radioArt();
std::string sceneCorner(const Time &now);  // the scene's corner text: the time (the aquarium adds the temperature)
// What the overlays over a screen show: the volume while it changes (-1: hidden), the banner line ("" hidden).
void overlays(int &volume, std::string &banner_line);
uint32_t frameMs(Page p);    // redraw period of the page, 0 = only when something changes
int gallery();               // the development gallery (CONFIG_PHOSPHOR_UI_GALLERY): 0 off, 1 on, 2 with the overlays
void gesture(Gesture g, int x, int y);
// A finger just touched down (before any gesture is known). True = an open app (a game) acts on it right now: then no
// tap, swipe or vertical swipe follows for this touch, only a LongPress if the finger stays.
bool touchDown(int x, int y);
bool buttonPressed();        // a back button: true if used (a ringing alarm, a finished timer), then nothing else
// HTTP /cmd: radio, vol, alarm, timer, theme, menu, snow, radioface, sky, hints, app, radiotest, state. Answers with the
// state as JSON; empty for an unknown command.
std::string command(const std::string &name, const std::string &arg);

// The ring's pages as the settings list them: 0..listedCount()-1 in ring order (a page without content, like Play before
// it has an app, is not listed). Clock and Settings can never be hidden.
int listedCount();
const char *listedName(int i);  // translated
bool listedCanHide(int i);
bool listedShown(int i);
void setListedShown(int i, bool shown);  // saved in the settings file ("hide=")

}  // namespace pages

// ---------------------------------------------------------------------------------------------------------------------
// Apps (apps.cpp): the Tools and Play menus, a row of tiles, one per app, and the app opened from one. While an app is
// open it owns tap, hold, vertical swipes and the motion sensor; a left/right swipe closes it and returns to its menu.
// A menu page is in the ring only while it lists at least one app.
// ---------------------------------------------------------------------------------------------------------------------

enum class AppScreen : uint8_t { Tool, Blackjack, Fener, Runner };  // which screen shows it (ui/screens)
struct App {
  const char *key;          // /cmd name=app arg=<key>
  const char *en;           // tile name: up to 9 letters
  // The tile icon: rows of '#' and '.', 4 px blocks, at most 12 x 12 (static table); the menu centers it and adds the glow.
  const char *const *icon;
  uint8_t icon_rows;
  bool needs_speaker;       // the radio is paused while the app is open and resumes when it closes
  bool full_screen;         // draws the whole panel: no theme border or banner over it
  void (*enter)();          // may be null
  void (*exit)();
  // Tap, hold and vertical swipes; true = handled (an unhandled up/down swipe changes the volume).
  bool (*gesture)(Gesture g, int x, int y);
  void (*tick)();           // every loop while open (motion, timers)
  uint32_t (*frame_ms)();   // redraw period, null or 0 = every 50 ms
  // Games only (null = off): act on a finger touching down, not on its release (true = used, then the touch makes no tap or
  // swipe); and, while it returns true, a left/right swipe is swallowed instead of closing the app.
  bool (*touch_down)(int x, int y);
  bool (*swipes_locked)();
  // The finger touching down / lifting (games that need the press length, not just the tap on release); may be null.
  void (*touch)(bool down, int x, int y);
  void (*view)(ToolView &v);  // the tools' view (ui/screens/tool_screen); null for a game
  AppScreen screen;
};
extern const App APP_LEVEL, APP_COIN, APP_BREATHE, APP_SCORE, APP_LAMP;  // tool_apps.cpp
extern const App APP_FENER, APP_BLACKJACK, APP_RUNNER;                    // game_apps.cpp

namespace apps {

int count(Page menu);  // Page::Tools or Page::Play
void menuView(Page menu, MenuView &v);
void tapMenu(Page menu, int x, int y);  // a tile was tapped: open its app
bool open(const char *key);  // HTTP /cmd name=app; false for an unknown key
void close();                // back to the menu it was opened from
bool active();
bool fullScreen();
const char *key();           // of the open app, "" if none
AppScreen screen();          // of the open app (Tool when none)
bool toolView(ToolView &v);  // the open tool's view; false when it has none
bool gesture(Gesture g, int x, int y);  // while Page::App; true = used (a left/right swipe closes the app)
bool touchDown(int x, int y);           // see App::touch_down
void tick();
void touch(bool down, int x, int y);    // finger down / up edge, from the touch driver; ignored unless an app is open
uint32_t frameMs();

// The games' screens (game_apps.cpp).
void blackjackView(BlackjackView &v);
void fenerView(FenerView &v);
void runnerView(RunnerView &v);
void runnerWorld(RunnerWorld &w);
// The runner's world moved since the screen last drew it (the screen clears it when it draws); restart: a new run began,
// so a copy of the world the screen keeps is stale (taken once).
bool runnerWorldPending();
void runnerWorldDrawn();
bool takeRunnerRestart();

}  // namespace apps

}  // namespace model
