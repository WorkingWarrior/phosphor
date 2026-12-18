#pragma once

// The alarm clock: when it fires, how long it rings, when beeps stand in for the radio. The caller passes the wall
// clock (hour, minute, a day key) and monotonic ms, and acts on the events: Start (wake the screen, show the clock,
// start the radio unless it already plays), Beep, Stop (stop the radio it started). Runs in the UI task.

#include <cstdint>

namespace app {

class Alarm {
 public:
  enum Event : uint8_t { None = 0, Start = 1, Stop = 2, Beep = 4 };
  static constexpr int64_t MAX_MS = 30 * 60 * 1000;  // rings this long at most
  static constexpr int64_t RADIO_GRACE_MS = 12000;    // the stream gets this long before beeps stand in
  static constexpr int64_t BEEP_EVERY_MS = 2000;

  bool on = false;
  int hour = 7, minute = 30;

  bool ringing() const { return ringing_; }
  int64_t ringStartMs() const { return ring_start_ms_; }

  // day_key: any number that changes once a day (it fires once per day even if stopped within the same minute).
  // stream_playing: the alarm's own radio stream plays (no beeps then).
  uint8_t tick(int hour_now, int minute_now, int day_key, int64_t now, bool stream_playing);
  void ring(int64_t now)  // by hand (/cmd alarm ring): rings as if it had fired
  {
    ringing_ = true;
    ring_start_ms_ = now;
    ring_beep_ms_ = 0;
  }
  void stop() { ringing_ = false; }  // by hand (a touch); the caller stops the radio it started

 private:
  bool ringing_ = false;
  int64_t ring_start_ms_ = 0, ring_beep_ms_ = 0;
  int fired_day_ = -1;
};

}  // namespace app
