// Host test for the night-sleep policy (boards/touch349/gadget/NightPolicy.h): the window, every blocking reason, the
// clock gate (B10), a failed radio (B5) and the wake-up times of the sleep loop with stray wake-ups (B6).
//   g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -I firmware/src -o /tmp/night_policy firmware/test/night_policy_host_test.cpp && /tmp/night_policy

#include "boards/touch349/gadget/NightPolicy.h"
#include <cstdio>
#include <initializer_list>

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

static NightInputs night(int h, int m, int s = 0)
{
  NightInputs in;
  in.sleep_mode = 1;
  in.has_window = true;
  in.start_min = 23 * 60;  // night=2: 23:00-07:00
  in.end_min = 7 * 60;
  in.year = 2026;
  in.hour = h;
  in.minute = m;
  in.second = s;
  return in;
}

static const char *name(SleepBlock b) { return SLEEP_BLOCK_NAMES[(int)b]; }

// The board's sleep loop, reduced to its timing: sleep min(step, time to the next clock event), wake on the timer or
// on a stray GPIO edge every stray_s seconds, look again after every wake. Returns the second of the day it leaves.
static int sleepLoopExit(NightInputs in, int stray_s, int step_s = 30)
{
  int t = (in.hour * 60 + in.minute) * 60 + in.second;
  for (int i = 0; i < 100000; i++) {
    in.hour = (t / 3600) % 24;
    in.minute = (t / 60) % 60;
    in.second = t % 60;
    if (nightSleepBlock(in) != SleepBlock::None) return t % 86400;
    int sleep_s = nightSecondsToEvent(in, step_s);
    if (stray_s > 0 && stray_s < sleep_s) sleep_s = stray_s;
    t += sleep_s;
  }
  return -1;
}

int main()
{
  // window edges, with and without the wrap past midnight
  CHECK(nightInWindow(23 * 60, 7 * 60, 23 * 60), "start is inside");
  CHECK(!nightInWindow(23 * 60, 7 * 60, 7 * 60), "end is outside");
  CHECK(nightInWindow(23 * 60, 7 * 60, 0), "midnight inside");
  CHECK(!nightInWindow(23 * 60, 7 * 60, 22 * 60 + 59), "22:59 outside");
  CHECK(nightInWindow(0, 8 * 60, 0) && !nightInWindow(0, 8 * 60, 8 * 60), "night=3");
  CHECK(!nightInWindow(5 * 60, 5 * 60, 5 * 60), "empty window");

  CHECK(nightSleepBlock(night(23, 0)) == SleepBlock::None, "%s", name(nightSleepBlock(night(23, 0))));
  CHECK(nightSleepBlock(night(22, 59)) == SleepBlock::NotNight, "%s", name(nightSleepBlock(night(22, 59))));
  CHECK(nightSleepBlock(night(7, 0)) == SleepBlock::NotNight, "%s", name(nightSleepBlock(night(7, 0))));

  NightInputs in = night(2, 0);
  in.sleep_mode = 0;
  CHECK(nightSleepBlock(in) == SleepBlock::Disabled, "sleep=0: %s", name(nightSleepBlock(in)));
  in = night(2, 0);
  in.has_window = false;
  CHECK(nightSleepBlock(in) == SleepBlock::Disabled, "night=0: %s", name(nightSleepBlock(in)));

  // B10: a failed RTC read gives 2000-01-01 00:00, inside most night windows
  in = night(0, 0);
  in.year = 2000;
  CHECK(nightSleepBlock(in) == SleepBlock::ClockInvalid, "RTC 2000: %s", name(nightSleepBlock(in)));

  // B5: the radio counts only while it plays or connects; a stream that failed for good leaves radio_active false
  in = night(1, 0);
  in.radio_active = true;
  CHECK(nightSleepBlock(in) == SleepBlock::Radio, "%s", name(nightSleepBlock(in)));
  in.radio_active = false;
  CHECK(nightSleepBlock(in) == SleepBlock::None, "failed radio: %s", name(nightSleepBlock(in)));

  in = night(1, 0);
  in.ringing = true;
  CHECK(nightSleepBlock(in) == SleepBlock::Ringing, "%s", name(nightSleepBlock(in)));
  in = night(1, 0);
  in.timer_busy = true;
  CHECK(nightSleepBlock(in) == SleepBlock::Timer, "%s", name(nightSleepBlock(in)));
  in = night(1, 0);
  in.study = true;
  CHECK(nightSleepBlock(in) == SleepBlock::Study, "%s", name(nightSleepBlock(in)));

  // USB host and charging block only with sleep=1
  in = night(1, 0);
  in.usb_host = true;
  CHECK(nightSleepBlock(in) == SleepBlock::UsbHost, "%s", name(nightSleepBlock(in)));
  in.sleep_mode = 2;
  CHECK(nightSleepBlock(in) == SleepBlock::None, "sleep=2 on USB: %s", name(nightSleepBlock(in)));
  in = night(1, 0);
  in.charging = true;
  CHECK(nightSleepBlock(in) == SleepBlock::Charging, "%s", name(nightSleepBlock(in)));

  // alarm lead: 06:30 alarm blocks from 06:28 to 06:30, not at 06:27 or 06:31
  in = night(6, 27);
  in.alarm_on = true;
  in.alarm_min = 6 * 60 + 30;
  CHECK(nightSleepBlock(in) == SleepBlock::None, "06:27: %s", name(nightSleepBlock(in)));
  in.minute = 28;
  CHECK(nightSleepBlock(in) == SleepBlock::AlarmNear, "06:28: %s", name(nightSleepBlock(in)));
  in.minute = 31;
  CHECK(nightSleepBlock(in) == SleepBlock::None, "06:31: %s", name(nightSleepBlock(in)));
  // an alarm just after midnight, window wrapping
  in = night(23, 58);
  in.alarm_on = true;
  in.alarm_min = 0;
  CHECK(nightSleepBlock(in) == SleepBlock::AlarmNear, "23:58 for 00:00: %s", name(nightSleepBlock(in)));

  // step length: never past the end of the night or the alarm lead, never 0, never more than the step
  in = night(6, 59, 45);
  CHECK(nightSecondsToEvent(in, 30) == 15, "%d", nightSecondsToEvent(in, 30));
  in = night(3, 0, 0);
  CHECK(nightSecondsToEvent(in, 30) == 30, "%d", nightSecondsToEvent(in, 30));
  in = night(6, 27, 50);
  in.alarm_on = true;
  in.alarm_min = 6 * 60 + 30;
  CHECK(nightSecondsToEvent(in, 30) == 10, "%d", nightSecondsToEvent(in, 30));

  // B6: the loop leaves at 07:00:00 exactly, with no stray wake-ups and with one every 10 s or 7 s (an expander input
  // that keeps changing); before, a stray wake-up restarted the 30 s step without looking at the clock
  const int END = 7 * 3600;
  for (int stray : { 0, 10, 7, 29 }) {
    int t = sleepLoopExit(night(23, 0, 3), stray);
    CHECK(t == END, "stray every %d s: left at %d, expected %d", stray, t, END);
  }
  // with the alarm at 06:30 it leaves at 06:28:00, the start of the lead
  in = night(23, 0, 3);
  in.alarm_on = true;
  in.alarm_min = 6 * 60 + 30;
  CHECK(sleepLoopExit(in, 0) == 6 * 3600 + 28 * 60, "alarm lead: %d", sleepLoopExit(in, 0));
  CHECK(sleepLoopExit(in, 10) == 6 * 3600 + 28 * 60, "alarm lead, strays: %d", sleepLoopExit(in, 10));

  // a night sleep that gave up after failed entries holds off: the last reason, after every user-facing one
  in = night(3, 0);
  in.sleep_holdoff = true;
  CHECK(nightSleepBlock(in) == SleepBlock::SleepFailing, "holdoff: %s", name(nightSleepBlock(in)));
  in.radio_active = true;
  CHECK(nightSleepBlock(in) == SleepBlock::Radio, "radio before holdoff: %s", name(nightSleepBlock(in)));
  in = night(12, 0);
  in.sleep_holdoff = true;
  CHECK(nightSleepBlock(in) == SleepBlock::NotNight, "holdoff by day: %s", name(nightSleepBlock(in)));

  // P1: failed light-sleep entries. A cause that persists ends the sleep after NIGHT_SLEEP_MAX_FAILS attempts, every
  // attempt after an awake pause, so the loop can never spin; the total pause stays far below the watchdog (40 s).
  {
    SleepEntryFailures f;
    uint32_t pause = 0, total_pause = 0;
    int attempts = 0;
    while (f.onFailure(false, pause)) {
      attempts++;
      CHECK(pause >= NIGHT_SLEEP_BACKOFF_MS && pause <= NIGHT_SLEEP_BACKOFF_MAX_MS, "pause %u", (unsigned)pause);
      total_pause += pause;
      CHECK(attempts < 100, "never gives up");
      if (attempts >= 100) break;
    }
    CHECK(attempts == NIGHT_SLEEP_MAX_FAILS - 1, "retries before giving up: %d", attempts);
    CHECK(f.total() == NIGHT_SLEEP_MAX_FAILS && pause == 0, "total %d, pause %u", f.total(), (unsigned)pause);
    CHECK(total_pause == 500 + 1000 + 1500 + 2000, "total pause %u ms", (unsigned)total_pause);
  }
  {
    // pauses grow, then hold at the cap; a step that really slept ends the run (isolated refusals never add up)
    SleepEntryFailures f;
    uint32_t p1, p2;
    f.onFailure(false, p1);
    f.onFailure(false, p2);
    CHECK(p2 > p1, "pause grows: %u then %u", (unsigned)p1, (unsigned)p2);
    for (int night_step = 0; night_step < 1000; night_step++) {
      uint32_t p;
      CHECK(f.onFailure(false, p), "an isolated refusal gave up at step %d", night_step);
      f.onSlept();
    }
    CHECK(f.run() == 0 && f.total() == 1002, "run %d total %d", f.run(), f.total());
  }
  {
    // a failure that cannot go away by itself (ESP_ERR_NOT_ALLOWED: stack not in internal RAM) gives up at once
    SleepEntryFailures f;
    uint32_t p = 123;
    CHECK(!f.onFailure(true, p) && p == 0, "permanent failure retried");
  }
  CHECK(NIGHT_SLEEP_HOLDOFF_S >= 60, "holdoff too short to stop a sleep/wake cycle");

  std::printf("%s: %d failure(s)\n", fails ? "FAILED" : "ok", fails);
  return fails ? 1 : 0;
}
