#pragma once

// Countdown timer ("egg timer", the TIMER page): the rules only. No clock, no sound, no NVS: the caller passes the
// time (ms, monotonic) and acts on the events tick() returns (wake the screen, beep, redraw). Runs in the UI task.

#include <cstdint>

namespace app {

class EggTimer {
 public:
  enum class Phase : uint8_t { Idle, Running, Paused, Done };
  enum Event : uint8_t { None = 0, Finished = 1, Beep = 2, Silenced = 4 };  // tick() result, a bit set

  static constexpr int32_t MAX_S = 99 * 60;
  static constexpr int64_t RING_MS = 60000;  // a finished timer rings this long, then goes back to Idle
  static constexpr int64_t BEEP_EVERY_MS = 1600;

  Phase phase() const { return phase_; }
  bool busy() const { return phase_ == Phase::Running || phase_ == Phase::Done; }  // keeps the board awake
  int32_t setS() const { return set_s_; }   // what it counts down from
  int64_t doneMs() const { return done_ms_; }  // when it finished (Done)
  int32_t leftMs(int64_t now) const;

  // Returns true if it started from Idle (the caller beeps once).
  bool startPause(int64_t now);
  void reset() { phase_ = Phase::Idle; }
  void set(int32_t secs);  // the setting; back to Idle
  // Minutes on (or off): the running clock, the paused one, a ringing one (counts again) or the setting.
  // Returns true when the setting changed (the caller saves it).
  bool addMinutes(int m, int64_t now);
  // Any touch while it rings: back to Idle. True if it was ringing.
  bool silence();

  uint8_t tick(int64_t now);

 private:
  Phase phase_ = Phase::Idle;
  int32_t set_s_ = 600;
  int64_t end_ms_ = 0;
  int32_t left_ms_ = 0;  // while paused
  int64_t done_ms_ = 0, beep_ms_ = 0;
};

}  // namespace app
