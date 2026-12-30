#pragma once

// The clock page's alarm and the countdown timer as run on the device, and their NVS namespace "gadget" (the alarm, the
// timer's setting, the radio's volume and station, the first-visit hints, and two once-only migrations). The rules are
// app/alarm.h and app/egg_timer.h; this acts on their events: the radio, the beeps, the screen and the page.
// Runs in the UI task.

#include <cstdint>
#include "alarm.h"
#include "egg_timer.h"

namespace app::clock_play {

int64_t nowMs();  // monotonic ms

// NVS "gadget". begin() opens it; at boot the caller reads the old theme (pre-1.1, -1 none) before the theme starts,
// then drops it.
void begin();
int oldTheme();
void dropOldTheme();
void loadAlarmAndTimer();
uint8_t savedVolume();
uint8_t savedStation();
uint32_t savedHints();
bool hasOldHints();     // the pre-Tools hint bits (ring positions)
uint16_t oldHints();
void dropOldHints();
void saveHints(uint32_t seen);
void saveVolume();      // the radio's current volume
void saveStation();     // the radio's current station
void saveAlarm();       // the alarm, the station and the volume

// The alarm. Changing on/hour/minute is the caller's; saveAlarm() keeps them.
Alarm &alarm();
void startAlarm();      // rings now (by hand)
void stopAlarm();
void alarmTick(int year, int month, int day, int hour, int minute);  // every loop, with the time of day

// The page the alarm (ringing: the clock) or the timer (finished: the timer page) puts on screen; the UI model takes
// it once and shows it until further notice.
enum class Wanted : uint8_t { None, Clock, Timer };
Wanted takeWantedPage();

// The countdown timer
const EggTimer &egg();
int32_t eggLeftMs();
void timerTick();
void timerStartPause();
void timerReset();
void eggSet(int32_t secs);
void eggAddMinutes(int m);  // the running clock, the paused one, a ringing one (counts again) or the setting
bool eggSilence();

}  // namespace app::clock_play
