#pragma once
// Semantic intents of the pages' own taps and holds (02-target-architecture.md section 3, model/intents): where a
// touch lands on a page and what it asks for, without acting on it. The caller (the composition root) acts. Pure C++.
#include <cstdint>

namespace model {

// The clock page's alarm corner (x from 480): the switch row, the hour and the minute buttons.
enum class ClockTap : uint8_t { None, AlarmToggle, HourUp, MinuteUp };
ClockTap clockTap(int x, int y);

// The radio page: the genre presets along the bottom (y from 130), else play / stop.
struct RadioTap {
  enum class Kind : uint8_t { Toggle, Group, None } kind = Kind::Toggle;
  int group = -1;
};
RadioTap radioTap(int x, int y, int groups);

// Which station a genre preset plays: the next one in that genre when it already plays (playing: the current one's
// genre is g and the radio is on), else the genre's first. group_of(i): station i's genre. -1: the genre has none.
int presetStation(int g, int current, int stations, bool playing, uint8_t (*group_of)(int));

// A hold on the radio page: on the equalizer its next look, on the companion slot the next companion.
enum class RadioHold : uint8_t { None, NextEq, NextSlot };
RadioHold radioHold(int x, int y);

// The egg timer page: the five buttons along the bottom (-1, +1, +5, +10 min, reset), else start / pause.
struct TimerTap {
  enum class Kind : uint8_t { StartPause, AddMinutes, Reset } kind = Kind::StartPause;
  int minutes = 0;
};
TimerTap timerTap(int x, int y);

}  // namespace model
