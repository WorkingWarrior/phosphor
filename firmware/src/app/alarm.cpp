#include "alarm.h"

namespace app {

uint8_t Alarm::tick(int hour_now, int minute_now, int day_key, int64_t now, bool stream_playing)
{
  uint8_t ev = None;
  if (on && !ringing_ && hour_now == hour && minute_now == minute && fired_day_ != day_key) {
    fired_day_ = day_key;
    ring(now);
    ev |= Start;
  }
  if (ringing_) {
    int64_t t = now - ring_start_ms_;
    if (t > MAX_MS) {
      ringing_ = false;
      ev |= Stop;
    } else if (!stream_playing && t > RADIO_GRACE_MS && now - ring_beep_ms_ > BEEP_EVERY_MS) {
      ring_beep_ms_ = now;
      ev |= Beep;
    }
  }
  return ev;
}

}  // namespace app
