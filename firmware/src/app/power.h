#pragma once

// Power manager: the night light sleep, the low-battery cut-off and the power log (core/PowerLog.h). Every change of
// the power state that is not a plain screen off/on goes through here; runs in the main loop.
// - Night light sleep: decided by NightPolicy.h from the pages' state (PowerHost::nightInputs) plus USB and charging;
//   the chip sleeps in steps that end at the next clock event, and after every wake-up, whatever caused it, the
//   decision is made again (clock, battery, USB host, charger).
// - Low-battery cut-off: BatteryGuard.h decides, cutOff() releases the battery latch.
// - Power log: boot, sleep in and out, refusals, charging, night start and end, cut-off.
// The hardware is hal/ (expander latch, buttons, sleep lines, USB, touch); the screen and the pages are the host's.
#include "BatteryGuard.h"
#include "NightPolicy.h"
#include "../core/DateTime.h"
#include <string>

namespace app {

// What the power manager needs from the device around it (the board, the composition root).
class PowerHost {
 public:
  virtual DateTime now() = 0;
  virtual bool displayIsOn() const = 0;
  virtual void setDisplayOn(bool on) = 0;
  virtual void displayOffNow() = 0;  // off, and the transition played to its end
  virtual void notice(const char *title, const char *line) = 0;  // English keys: the host translates them
  virtual NightInputs nightInputs(const DateTime &t) = 0;  // the pages' part (settings, window, alarm, radio, ...)
  virtual void sensorsSleep(bool asleep) = 0;              // the IMU's low-power mode around the night sleep
  virtual void clockStale() = 0;                           // the RTC must be read again (after a sleep step)
  virtual void wokeByHand() = 0;  // the touch or press that ended a night sleep must do nothing else
  virtual void pwrUsed() = 0;     // PWR is down and used (a held cut-off): its release is no tap
 protected:
  ~PowerHost() = default;
};

class Power {
 public:
  void begin(PowerHost *host);
  // Every battery reading: awake (smoothed, rest false), or in the night sleep (fresh, rest true).
  void batteryReading(float volts, bool rest);
  // Once a second from the main loop (cheaper calls return at once): logs what changed, then sleeps for the night
  // when the policy allows it. idle: the board may sleep now (V2 with the expander interrupt, nobody has touched it
  // for the configured time, no touch or press in progress).
  void tick(bool idle);
  // A cut-off waits for PWR to come up: the screen must stay dark (on battery the board goes off first).
  bool cutOffWaiting() const { return latch_check_.active(); }
  // PWR held: dark screen, then the battery latch opens. On battery the board is off once PWR is let go.
  void powerOff();
  // /cmd battsim: the guard sees this voltage instead of the ADC's for a while (0 ends it); answers JSON.
  std::string battsim(const std::string &arg);
  // The user's last touch or press, or the screen switched on: the night sleep waits for a quiet spell after it.
  void noteInput(int64_t now_ms) { last_input_ms_ = now_ms; }
  int64_t lastInput() const { return last_input_ms_; }

 private:
  void nightSleep(NightInputs in);
  void cutOff(uint16_t mv, uint16_t thr);  // thr: the threshold the reading fell under (for the log)
  void pollLatchCheck();                   // a cut-off that waits for PWR to come up
  void cutOffSurvived();                   // still running with the latch open: external power

  PowerHost *host_ = nullptr;
  BatteryGuard guard_;
  int64_t guard_quiet_until_ms_ = 0;  // a cut-off found external power: no new attempt before this
  LatchReleaseCheck latch_check_;     // active from a cut-off's latch release until external power is proven
  uint16_t cut_mv_ = 0, cut_thr_ = 0;  // the cut-off in progress, for the log
  bool cut_was_on_ = false;            // the screen was on when it began: back on if external power is proven
  int64_t sleep_holdoff_until_ms_ = 0;  // a night sleep gave up after failed entries: no new one before this
  int64_t power_tick_ms_ = 0;
  int8_t night_seen_ = -1, charge_seen_ = -1;  // last logged state, -1 = not known yet (no record at boot)
  SleepBlock blocked_logged_ = SleepBlock::None;
  int batt_sim_mv_ = 0;  // a simulated battery voltage for the cut-off test, until batt_sim_until_ms_
  int64_t batt_sim_until_ms_ = 0;
  int64_t last_input_ms_ = 0;
};

// The device's power manager (UI task).
Power &power();

}  // namespace app
