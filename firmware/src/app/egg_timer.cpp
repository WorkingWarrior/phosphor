#include "egg_timer.h"
#include <algorithm>

namespace app {

int32_t EggTimer::leftMs(int64_t now) const
{
  switch (phase_) {
    case Phase::Idle: return set_s_ * 1000;
    case Phase::Paused: return left_ms_;
    case Phase::Running: return (int32_t)std::max<int64_t>(0, end_ms_ - now);
    default: return 0;
  }
}

bool EggTimer::startPause(int64_t now)
{
  switch (phase_) {
    case Phase::Idle:
      if (set_s_ <= 0) return false;
      end_ms_ = now + set_s_ * 1000;
      phase_ = Phase::Running;
      return true;
    case Phase::Running:
      left_ms_ = leftMs(now);
      phase_ = Phase::Paused;
      break;
    case Phase::Paused:
      end_ms_ = now + left_ms_;
      phase_ = Phase::Running;
      break;
    case Phase::Done: phase_ = Phase::Idle; break;
  }
  return false;
}

void EggTimer::set(int32_t secs)
{
  set_s_ = std::clamp<int32_t>(secs, 0, MAX_S);
  phase_ = Phase::Idle;
}

bool EggTimer::addMinutes(int m, int64_t now)
{
  int32_t d = m * 60000;
  if (phase_ == Phase::Running) {
    int32_t left = (int32_t)std::max<int64_t>(0, end_ms_ - now);
    end_ms_ = now + std::clamp<int32_t>(left + d, 1000, MAX_S * 1000);
  } else if (phase_ == Phase::Paused) {
    left_ms_ = std::clamp<int32_t>(left_ms_ + d, 1000, MAX_S * 1000);
  } else if (phase_ == Phase::Done) {
    if (m > 0) {
      end_ms_ = now + d;
      phase_ = Phase::Running;
    }
  } else {
    set(set_s_ + m * 60);
    return true;
  }
  return false;
}

bool EggTimer::silence()
{
  if (phase_ != Phase::Done) return false;
  phase_ = Phase::Idle;
  return true;
}

uint8_t EggTimer::tick(int64_t now)
{
  uint8_t ev = None;
  if (phase_ == Phase::Running && end_ms_ - now <= 0) {
    phase_ = Phase::Done;
    done_ms_ = now;
    beep_ms_ = 0;
    ev |= Finished;
  }
  if (phase_ == Phase::Done) {
    if (now - done_ms_ > RING_MS) {
      phase_ = Phase::Idle;
      ev |= Silenced;
    } else if (now - beep_ms_ > BEEP_EVERY_MS) {
      beep_ms_ = now;
      ev |= Beep;
    }
  }
  return ev;
}

}  // namespace app
