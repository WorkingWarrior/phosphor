#ifdef BOARD_TOUCH349

#include "clock_play.h"
#include <esp_timer.h>
#include "../core/Board.h"
#include "../core/Prefs.h"
#include "../core/state.h"
#include "radio/Radio.h"

namespace app::clock_play {
namespace {

Prefs prefs;
Alarm clock_alarm;
bool radio_by_alarm = false;
EggTimer egg_;
Wanted wanted_ = Wanted::None;
using Phase = EggTimer::Phase;

// The alarm rings (fired, or by hand): screen on, the clock, the radio unless it already plays.
void alarmStarted()
{
  board().setDisplayOn(true);
  wanted_ = Wanted::Clock;
  state.dirty = true;
  if (!Radio_Active()) {
    radio_by_alarm = true;
    Radio_Play(Radio_Station());
    Radio_RampVolume(60000);
  }
}

}  // namespace

int64_t nowMs() { return esp_timer_get_time() / 1000; }

// ---------------------------------------------------------------------------------------------------------------------
// NVS "gadget"
// ---------------------------------------------------------------------------------------------------------------------

void begin() { prefs.begin("gadget", false); }

int oldTheme() { return prefs.isKey("theme") ? prefs.getUChar("theme", 2) : -1; }  // pre-1.1 scene colors, migrated once

void dropOldTheme() { prefs.remove("theme"); }

void loadAlarmAndTimer()
{
  clock_alarm.on = prefs.getBool("al_on", false);
  clock_alarm.hour = prefs.getUChar("al_h", 7);
  clock_alarm.minute = prefs.getUChar("al_m", 30);
  egg_.set(prefs.getUShort("egg", 600));
}

uint8_t savedVolume() { return prefs.getUChar("volume", 30); }

uint8_t savedStation() { return prefs.getUChar("st2", 6); }

uint32_t savedHints() { return prefs.getUInt("hints2", 0); }

bool hasOldHints() { return prefs.isKey("hints"); }  // before the Tools page the bits counted ring positions

uint16_t oldHints() { return prefs.getUShort("hints", 0); }

void dropOldHints() { prefs.remove("hints"); }

void saveHints(uint32_t seen) { prefs.putUInt("hints2", seen); }

void saveVolume() { prefs.putUChar("volume", Radio_Volume()); }

void saveStation() { prefs.putUChar("st2", Radio_Station()); }

void saveAlarm()
{
  prefs.putBool("al_on", clock_alarm.on);
  prefs.putUChar("al_h", clock_alarm.hour);
  prefs.putUChar("al_m", clock_alarm.minute);
  prefs.putUChar("st2", Radio_Station());
  prefs.putUChar("volume", Radio_Volume());
}

// ---------------------------------------------------------------------------------------------------------------------
// Alarm: the rules in app/alarm.h; here the radio, the beeps and the screen
// ---------------------------------------------------------------------------------------------------------------------

Alarm &alarm() { return clock_alarm; }

void stopAlarm()
{
  clock_alarm.stop();
  if (radio_by_alarm) {
    Radio_Stop();
    Radio_SetVolume(prefs.getUChar("volume", 30));
  }
  radio_by_alarm = false;
  state.dirty = true;
}

void startAlarm()
{
  clock_alarm.ring(nowMs());
  alarmStarted();
}

void alarmTick(int year, int month, int mday, int hour, int minute)
{
  int day = year * 400 + month * 32 + mday;
  bool stream = radio_by_alarm && Radio_State() == RadioState::Playing;
  uint8_t ev = clock_alarm.tick(hour, minute, day, nowMs(), stream);
  if (ev & Alarm::Start) alarmStarted();
  if (ev & Alarm::Stop) stopAlarm();
  if (ev & Alarm::Beep) Radio_Beep(1046, 140, 3, 90);  // no stream: plain beeps
}

// ---------------------------------------------------------------------------------------------------------------------
// Countdown timer: the rules in app/egg_timer.h; here the beeps, the screen and NVS "egg"
// ---------------------------------------------------------------------------------------------------------------------

Wanted takeWantedPage()
{
  Wanted w = wanted_;
  wanted_ = Wanted::None;
  return w;
}

const EggTimer &egg() { return egg_; }

int32_t eggLeftMs() { return egg_.leftMs(nowMs()); }

void timerTick()
{
  uint8_t ev = egg_.tick(nowMs());
  if (ev & EggTimer::Finished) {
    board().setDisplayOn(true);
    wanted_ = Wanted::Timer;
    state.dirty = true;
  }
  if (ev & EggTimer::Silenced) state.dirty = true;
  if (ev & EggTimer::Beep) Radio_Beep(1318, 110, 2, 90);
}

void timerStartPause()
{
  if (egg_.phase() == Phase::Idle && egg_.setS() <= 0) return;
  if (egg_.startPause(nowMs())) Radio_Beep(880, 60);
  state.dirty = true;
}

void timerReset()
{
  egg_.reset();
  state.dirty = true;
}

void eggSet(int32_t secs)
{
  egg_.set(secs);
  prefs.putUShort("egg", egg_.setS());
  state.dirty = true;
}

void eggAddMinutes(int m)
{
  if (egg_.addMinutes(m, nowMs())) prefs.putUShort("egg", egg_.setS());
  state.dirty = true;
}

bool eggSilence() { return egg_.silence(); }

}  // namespace app::clock_play

#endif
