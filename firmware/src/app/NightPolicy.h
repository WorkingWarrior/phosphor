#pragma once

// When the bar may go into its night light sleep, and for how long it may sleep before it has to look again. Plain
// functions of their inputs, no hardware and no globals, so the host test (firmware/test/night_policy_host_test.cpp)
// runs the same code as the board. pagesNightInputs() (main/model_host) fills the inputs from the pages' state, the power manager
// (app/power.cpp) asks it before and after every light-sleep step.

#include <algorithm>
#include <cstdint>

// Why the board stays awake; None = it may sleep. Values are stored in the power log (core/PowerLog.h): append only.
enum class SleepBlock : uint8_t {
  None = 0,
  Disabled,      // sleep=0, or no night window (night=0, or a custom window that starts where it ends)
  NotNight,      // outside the night window
  ClockInvalid,  // the RTC reads a year before 2024 (never set, or a failed read gives 2000-01-01)
  AlarmNear,     // the alarm is due within NIGHT_ALARM_LEAD_MIN
  Ringing,       // the alarm rings
  Timer,         // the egg timer counts down or waits to be acknowledged
  Radio,         // the radio plays or is connecting (not: it failed for good, see Radio_Active)
  Study,         // a study session runs
  UsbHost,       // sleep=1 and a USB host is connected
  Charging,      // sleep=1 and the battery reads as charging
  SleepFailing,  // light sleep could not be entered several times in a row: no new attempt for NIGHT_SLEEP_HOLDOFF_S
  COUNT
};

const char *const SLEEP_BLOCK_NAMES[] = { "none", "disabled", "not_night", "clock_invalid", "alarm_near", "ringing",
                                          "timer", "radio", "study", "usb_host", "charging",
                                          "sleep_failing" };
static_assert(sizeof(SLEEP_BLOCK_NAMES) / sizeof(SLEEP_BLOCK_NAMES[0]) == (int)SleepBlock::COUNT, "a name per block");

// The radio needs Wi-Fi back before the alarm, so the board wakes this many minutes early.
#define NIGHT_ALARM_LEAD_MIN 2
#define NIGHT_MIN_VALID_YEAR 2024

struct NightInputs {
  int sleep_mode = 0;          // settings::sleepMode(): 0 off, 1 on battery only, 2 also on USB
  bool has_window = false;     // settings::nightWindow() returned a window
  int start_min = 0, end_min = 0;  // the window, minutes of the day; wraps past midnight when start > end
  int year = 0, hour = 0, minute = 0, second = 0;  // local time from the RTC
  bool ringing = false, timer_busy = false, radio_active = false, study = false;
  bool alarm_on = false;
  int alarm_min = 0;           // alarm, minute of the day
  bool usb_host = false, charging = false;
  bool sleep_holdoff = false;  // the last night sleep gave up after failed light-sleep entries (SleepEntryFailures)
};

// Inside [start, end) of a window that may wrap past midnight.
inline bool nightInWindow(int start_min, int end_min, int minute_of_day)
{
  if (start_min == end_min) return false;
  return start_min < end_min ? minute_of_day >= start_min && minute_of_day < end_min
                             : minute_of_day >= start_min || minute_of_day < end_min;
}

inline SleepBlock nightSleepBlock(const NightInputs &in)
{
  if (!in.sleep_mode || !in.has_window) return SleepBlock::Disabled;
  if (in.year < NIGHT_MIN_VALID_YEAR) return SleepBlock::ClockInvalid;
  int m = in.hour * 60 + in.minute;
  if (!nightInWindow(in.start_min, in.end_min, m)) return SleepBlock::NotNight;
  if (in.ringing) return SleepBlock::Ringing;
  if (in.timer_busy) return SleepBlock::Timer;
  if (in.radio_active) return SleepBlock::Radio;
  if (in.study) return SleepBlock::Study;
  if (in.alarm_on && (in.alarm_min - m + 1440) % 1440 <= NIGHT_ALARM_LEAD_MIN) return SleepBlock::AlarmNear;
  if (in.sleep_mode < 2 && in.usb_host) return SleepBlock::UsbHost;
  if (in.sleep_mode < 2 && in.charging) return SleepBlock::Charging;
  if (in.sleep_holdoff) return SleepBlock::SleepFailing;
  return SleepBlock::None;
}

// Seconds from now to the next moment the clock alone changes the answer of nightSleepBlock(): the end of the night
// window, or the start of the alarm's lead time. The board sleeps at most this long (and at most max_s), so it wakes
// on time instead of up to one whole step late. At least 1 s, so a clock that reads a few hundred ms early only costs
// a short extra step, never a busy loop.
inline int nightSecondsToEvent(const NightInputs &in, int max_s)
{
  int now_s = (in.hour * 60 + in.minute) * 60 + in.second;
  int best = max_s;
  auto until = [&](int minute_of_day) {
    int s = (minute_of_day * 60 - now_s + 86400) % 86400;
    return s == 0 ? 86400 : s;
  };
  if (in.has_window) best = std::min(best, until(in.end_min));
  if (in.alarm_on) best = std::min(best, until((in.alarm_min - NIGHT_ALARM_LEAD_MIN + 1440) % 1440));
  return best < 1 ? 1 : best;
}

// Failed light-sleep entries (esp_light_sleep_start() or the step's timer wake-up refused). Each failure costs an awake
// pause that grows with the run of failures, so a cause that persists can never turn the sleep loop into a busy loop;
// after NIGHT_SLEEP_MAX_FAILS in a row, or at once for a failure that cannot go away by itself (the task's stack is not
// in internal RAM), the night sleep gives up and the board stays awake for NIGHT_SLEEP_HOLDOFF_S before it tries again.
// A refused entry is often harmless (a wake-up line went low just before: a hand on the glass), so one is no reason to
// give up. A step that really slept ends the run.
#define NIGHT_SLEEP_MAX_FAILS 5
#define NIGHT_SLEEP_BACKOFF_MS 500       // the pause after the n-th failure in a row: n * this, at most the cap
#define NIGHT_SLEEP_BACKOFF_MAX_MS 2000
#define NIGHT_SLEEP_HOLDOFF_S (15 * 60)

class SleepEntryFailures {
 public:
  // One failed entry. Returns false when the night sleep must give up; else pause_ms is the awake pause before the next
  // attempt.
  bool onFailure(bool permanent, uint32_t &pause_ms)
  {
    total_++;
    run_++;
    pause_ms = 0;
    if (permanent || run_ >= NIGHT_SLEEP_MAX_FAILS) return false;
    pause_ms = std::min<uint32_t>((uint32_t)run_ * NIGHT_SLEEP_BACKOFF_MS, NIGHT_SLEEP_BACKOFF_MAX_MS);
    return true;
  }
  void onSlept() { run_ = 0; }
  int run() const { return run_; }
  int total() const { return total_; }

 private:
  int run_ = 0;    // failures in a row
  int total_ = 0;  // in this night sleep
};
