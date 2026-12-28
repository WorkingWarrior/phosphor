// Host test for the app/ rules: the countdown timer (app/egg_timer.h), the alarm clock (app/alarm.h), the backlight
// policy and the night / low-battery dimming (app/display_policy.h). Pure logic with injected time.
//   g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -I firmware/src -o /tmp/app_test firmware/test/app_host_test.cpp firmware/src/app/egg_timer.cpp firmware/src/app/alarm.cpp firmware/src/app/display_policy.cpp && /tmp/app_test

#include "app/alarm.h"
#include "app/buttons.h"
#include "app/display_policy.h"
#include "app/egg_timer.h"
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

using app::Alarm;
using app::DimRules;
using app::DisplayPolicy;
using app::EggTimer;
using Phase = EggTimer::Phase;

static void eggTimer()
{
  EggTimer e;
  CHECK(e.phase() == Phase::Idle && e.setS() == 600 && e.leftMs(0) == 600000, "defaults");
  CHECK(e.startPause(1000), "start from Idle reports a start");
  CHECK(e.phase() == Phase::Running && e.busy(), "running");
  CHECK(e.leftMs(61000) == 540000, "left %d", e.leftMs(61000));
  CHECK(!e.startPause(61000) && e.phase() == Phase::Paused && e.leftMs(999999) == 540000, "pause freezes");
  CHECK(!e.startPause(100000) && e.phase() == Phase::Running && e.leftMs(100000) == 540000, "resume");
  // minutes on a running clock, clamped to 1 s .. 99 min
  CHECK(!e.addMinutes(2, 100000) && e.leftMs(100000) == 660000, "+2 min running");
  e.addMinutes(-30, 100000);
  CHECK(e.leftMs(100000) == 1000, "clamped to 1 s: %d", e.leftMs(100000));
  CHECK(e.tick(100500) == EggTimer::None, "not yet");
  uint8_t ev = e.tick(101000);
  CHECK((ev & EggTimer::Finished) && (ev & EggTimer::Beep) && e.phase() == Phase::Done, "finishes and beeps: %d", ev);
  CHECK(e.doneMs() == 101000 && e.busy(), "done time");
  CHECK(e.tick(102000) == EggTimer::None, "no beep within 1600 ms");
  CHECK(e.tick(102601) == EggTimer::Beep, "beep after 1600 ms");
  // +minutes on a ringing timer: counts again; -minutes does nothing
  e.addMinutes(-1, 103000);
  CHECK(e.phase() == Phase::Done, "minus on Done ignored");
  e.addMinutes(1, 103000);
  CHECK(e.phase() == Phase::Running && e.leftMs(103000) == 60000, "plus on Done counts again");
  e.tick(163000);
  CHECK(e.phase() == Phase::Done, "done again");
  CHECK(e.tick(163000 + EggTimer::RING_MS + 1) & EggTimer::Silenced, "rings 60 s, then Idle");
  CHECK(e.phase() == Phase::Idle && !e.silence(), "idle");
  // silence by touch
  e.startPause(0);
  e.tick(600000);
  CHECK(e.silence() && e.phase() == Phase::Idle, "touch silences");
  // the setting
  CHECK(e.addMinutes(5, 0) && e.setS() == 900, "+5 on Idle changes the setting");
  e.set(-3);
  CHECK(e.setS() == 0 && !e.startPause(0) && e.phase() == Phase::Idle, "0 s does not start");
  e.set(100000);
  CHECK(e.setS() == EggTimer::MAX_S, "setting clamped");
  // paused clamp
  e.set(120);
  e.startPause(0);
  e.startPause(1000);
  e.addMinutes(-10, 5000);
  CHECK(e.leftMs(0) == 1000, "paused clamp %d", e.leftMs(0));
  e.addMinutes(200, 5000);
  CHECK(e.leftMs(0) == EggTimer::MAX_S * 1000, "paused upper clamp");
  // Done + startPause -> Idle
  e.startPause(0);
  e.tick(10'000'000);
  CHECK(e.phase() == Phase::Done, "done");
  e.startPause(10'000'001);
  CHECK(e.phase() == Phase::Idle, "start/pause on Done goes back to Idle");
}

static void alarm()
{
  Alarm a;
  a.on = true;
  a.hour = 6;
  a.minute = 45;
  CHECK(a.tick(6, 44, 1, 0, false) == Alarm::None, "early");
  CHECK(a.tick(6, 45, 1, 1000, false) == Alarm::Start && a.ringing(), "fires");
  CHECK(a.tick(6, 45, 1, 2000, false) == Alarm::None, "once");
  CHECK(a.tick(6, 45, 1, 1000 + Alarm::RADIO_GRACE_MS, false) == Alarm::None, "grace for the stream");
  CHECK(a.tick(6, 45, 1, 1001 + Alarm::RADIO_GRACE_MS, false) == Alarm::Beep, "beeps after the grace");
  CHECK(a.tick(6, 45, 1, 2000 + Alarm::RADIO_GRACE_MS, false) == Alarm::None, "beep every 2 s");
  CHECK(a.tick(6, 46, 1, 30000, true) == Alarm::None, "no beeps while the stream plays");
  a.stop();
  CHECK(!a.ringing() && a.tick(6, 45, 1, 40000, false) == Alarm::None, "stopped within the minute: not again today");
  CHECK(a.tick(6, 45, 2, 86400000, false) == Alarm::Start, "next day");
  CHECK(a.tick(7, 15, 2, 86400000 + Alarm::MAX_MS + 1, true) == Alarm::Stop && !a.ringing(), "30 min max");
  a.on = false;
  CHECK(a.tick(6, 45, 3, 2 * 86400000LL, false) == Alarm::None, "off");
  a.ring(500);
  CHECK(a.ringing() && a.ringStartMs() == 500, "by hand");
}

static void displayPolicy()
{
  DisplayPolicy p;
  CHECK(p.brightness() == 78 && p.applied() == 78 && p.dim() == -1, "factory");
  p.setBrightness(10);
  CHECK(p.brightness() == DisplayPolicy::MIN_PCT, "min clamp");
  p.setBrightness(90);
  p.setDim(50);
  CHECK(p.applied() == 50 && p.brightness() == 90, "dim caps, saved level kept");
  p.setDim(100);
  CHECK(p.applied() == 90, "dim above the level does not brighten");
  p.setDim(5);
  CHECK(p.dim() == DisplayPolicy::MIN_PCT, "dim clamp");
  p.setBrightness(75);
  CHECK(p.dim() == -1 && p.applied() == 75, "a hand ends the dimming");
  // BOOT: from 75 down to 45, turn, up to 100, turn
  int seq[] = { 60, 45, 60, 75, 90, 100, 90 };
  for (int v : seq) {
    int got = p.step();
    CHECK(got == v, "step got %d want %d", got, v);
  }
  p.setBrightness(80);  // between levels: from the nearest (75), direction kept (down)
  CHECK(p.step() == 60, "nearest level");
}

static DimRules::In dimIn()
{
  DimRules::In in{};
  in.in_night = false;
  in.night_dim_pct = 50;
  in.low_batt_pct = 20;
  in.low_batt_dim_pct = 45;
  in.charging = false;
  in.batt_pct = 80;
  in.batt_v = 3.9f;
  in.uptime_ms = 60000;
  in.display_on = true;
  in.dim_now = -1;
  return in;
}

static void dimRules()
{
  DimRules r;
  DimRules::In in = dimIn();
  DimRules::Out o = r.tick(in);
  CHECK(!o.set_dim && !o.ask_low_batt, "day, full battery");
  in.in_night = true;
  o = r.tick(in);
  CHECK(o.set_dim && o.dim_pct == 50, "night window: dims");
  in.dim_now = 50;
  CHECK(!r.tick(in).set_dim, "once per window");
  in.in_night = false;
  o = r.tick(in);
  CHECK(o.set_dim && o.dim_pct == -1, "window ends: back to the saved level");
  // a hand ended the dimming during the night: the window's end leaves it alone
  in.in_night = true;
  in.dim_now = -1;
  r.tick(in);
  in.in_night = false;
  in.dim_now = -1;
  CHECK(!r.tick(in).set_dim, "hand change wins");
  // low battery: one question per battery session, not while ringing / banner / display off / early
  in.batt_pct = 15;
  in.ringing = true;
  CHECK(!r.tick(in).ask_low_batt, "not while ringing");
  in.ringing = false;
  in.uptime_ms = 20000;
  CHECK(!r.tick(in).ask_low_batt, "not in the first 30 s");
  in.uptime_ms = 60000;
  in.batt_v = 3.1f;
  CHECK(!r.tick(in).ask_low_batt, "not below 3.2 V (reading)");
  in.batt_v = 3.6f;
  CHECK(r.tick(in).ask_low_batt, "asks");
  CHECK(!r.tick(in).ask_low_batt, "asks once");
  CHECK(r.acceptLowBatt(in.low_batt_dim_pct) == 45, "yes: dims to the low-battery level");
  in.dim_now = 45;
  in.in_night = true;
  o = r.tick(in);
  CHECK(o.set_dim && o.dim_pct == 45, "night while low-battery dim keeps the low level");
  in.dim_now = 45;
  in.charging = true;
  o = r.tick(in);
  CHECK(o.set_dim && o.dim_pct == 50, "charging ends the low-battery dim, night level stays: %d", o.dim_pct);
  in.charging = false;
  in.dim_now = 50;
  CHECK(r.tick(in).ask_low_batt, "re-armed by the charge");
  // same second: the window opens while low-battery dim is on and the charger comes in
  DimRules r2;
  in = dimIn();
  in.batt_pct = 10;
  CHECK(r2.tick(in).ask_low_batt, "asks");
  r2.acceptLowBatt(45);
  in.dim_now = 45;
  in.in_night = true;
  in.charging = true;
  o = r2.tick(in);
  CHECK(o.set_dim && o.dim_pct == 50, "both in one tick ends on the night level: %d", o.dim_pct);
}

static void buttons()
{
  using app::Buttons;
  using R = app::ButtonResponse;
  Buttons b;
  CHECK(b.sample(false, false, 0) == Buttons::None, "arms with PWR up");
  // PWR tap: on release, only after the debounce
  CHECK(b.sample(true, false, 100) == Buttons::None && b.down(), "press");
  CHECK(b.sample(false, false, 120) == Buttons::None && !b.down(), "20 ms bounce is no tap");
  b.sample(true, false, 200);
  CHECK(b.sample(false, false, 300) == Buttons::PwrTap, "tap on release");
  // PWR hold: at 3 s while down, once; its release is no tap
  b.sample(true, false, 1000);
  CHECK(b.sample(true, false, 3999) == Buttons::None, "not yet");
  CHECK(b.sample(true, false, 4000) == Buttons::PwrHold, "hold at 3 s");
  CHECK(b.sample(true, false, 9000) == Buttons::None, "hold acts once");
  CHECK(b.sample(false, false, 9100) == Buttons::None, "release after a hold is no tap");
  // PWR down at power-on: ignored until released
  Buttons on;
  on.rearmPwr(true);
  CHECK(on.sample(true, false, 0) == Buttons::None && on.sample(true, false, 5000) == Buttons::None, "power-on press ignored");
  CHECK(on.sample(false, false, 5100) == Buttons::None, "its release ignored");
  on.sample(true, false, 6000);
  CHECK(on.sample(false, false, 6100) == Buttons::PwrTap, "next press counts");
  // BOOT tap and 5 s hold
  b.sample(false, true, 10000);
  CHECK(b.sample(false, false, 10100) == Buttons::BootTap, "boot tap");
  b.sample(false, true, 11000);
  CHECK(b.sample(false, true, 15999) == Buttons::None && b.sample(false, true, 16000) == Buttons::BootHold, "boot hold at 5 s");
  CHECK(b.sample(false, false, 16100) == Buttons::None, "boot release after hold");
  // a BOOT press that woke the board
  b.bootUsed(20000);
  CHECK(b.down() && b.sample(false, false, 20500) == Buttons::None, "used boot press is no tap");
  // both at once
  b.sample(true, true, 30000);
  CHECK(b.sample(false, false, 30100) == (Buttons::PwrTap | Buttons::BootTap), "both taps");
  // responses
  CHECK(app::buttonResponse(Buttons::PwrTap, false, true) == R::ScreenOff, "PWR tap, screen on");
  CHECK(app::buttonResponse(Buttons::PwrTap, false, false) == R::ScreenOn, "PWR tap, screen off");
  CHECK(app::buttonResponse(Buttons::PwrTap, true, true) == R::ScreenOn, "PWR tap stopping the alarm keeps the screen on");
  CHECK(app::buttonResponse(Buttons::BootTap, false, true) == R::StepBrightness, "BOOT tap steps");
  CHECK(app::buttonResponse(Buttons::BootTap, false, false) == R::ScreenOn, "BOOT tap wakes");
  CHECK(app::buttonResponse(Buttons::BootTap, true, true) == R::None, "BOOT tap stopping the alarm");
  CHECK(app::buttonResponse(Buttons::PwrHold, false, true) == R::PowerOff, "PWR hold");
  CHECK(app::buttonResponse(Buttons::BootHold, false, false) == R::WifiReset, "BOOT hold");
}

int main()
{
  eggTimer();
  alarm();
  displayPolicy();
  dimRules();
  buttons();
  if (fails) {
    std::printf("%d FAILED\n", fails);
    return 1;
  }
  std::printf("app host test: all passed\n");
  return 0;
}
