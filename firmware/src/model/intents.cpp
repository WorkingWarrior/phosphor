#include "intents.h"
#include <algorithm>

namespace model {

ClockTap clockTap(int x, int y)
{
  if (x < 480) return ClockTap::None;
  if (y >= 88 && y < 116) return ClockTap::AlarmToggle;
  if (y >= 116 && x < 553) return ClockTap::HourUp;
  if (y >= 116) return ClockTap::MinuteUp;
  return ClockTap::None;
}

RadioTap radioTap(int x, int y, int groups)
{
  RadioTap t;
  if (y < 130) return t;
  int g = (x - 16) / 87;
  if (g >= groups) {
    t.kind = RadioTap::Kind::None;
    return t;
  }
  t.kind = RadioTap::Kind::Group;
  t.group = g;
  return t;
}

int presetStation(int g, int cur, int n, bool playing, uint8_t (*group_of)(int))
{
  int pick = -1;
  if (group_of(cur) == g && playing) {  // same genre again: next station in it
    for (int i = 1; i <= n && pick < 0; i++) {
      int k = (cur + i) % n;
      if (group_of(k) == g) pick = k;
    }
  } else {
    for (int k = 0; k < n && pick < 0; k++) {
      if (group_of(k) == g) pick = k;
    }
  }
  return pick;
}

// The page's layout: the slot from x 343, the equalizer from x 426, both above y 130.
RadioHold radioHold(int x, int y)
{
  constexpr int EQ_X = 426, SLOT_X = 343;
  if (y >= 130) return RadioHold::None;
  if (x >= EQ_X - 4) return RadioHold::NextEq;
  if (x >= SLOT_X - 4) return RadioHold::NextSlot;
  return RadioHold::None;
}

TimerTap timerTap(int x, int y)
{
  static const int8_t STEPS[] = { -1, 1, 5, 10 };
  TimerTap t;
  if (y < 130) return t;
  int i = std::clamp((x - 16) / 122, 0, 4);
  if (i == 4) {
    t.kind = TimerTap::Kind::Reset;
  } else {
    t.kind = TimerTap::Kind::AddMinutes;
    t.minutes = STEPS[i];
  }
  return t;
}

}  // namespace model
