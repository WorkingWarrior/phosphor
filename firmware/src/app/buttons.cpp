#include "buttons.h"

namespace app {

unsigned Buttons::sample(bool pwr, bool boot, int64_t now_ms)
{
  unsigned ev = None;
  if (!pwr_armed_) {
    pwr_armed_ = !pwr;
  } else if (pwr) {
    if (!pwr_down_ms_) {
      pwr_down_ms_ = now_ms;
      pwr_held_ = false;
    }
    if (!pwr_held_ && now_ms - pwr_down_ms_ >= PWR_HOLD_MS) {
      pwr_held_ = true;
      ev |= PwrHold;
    }
  } else if (pwr_down_ms_) {
    bool tap = !pwr_held_ && now_ms - pwr_down_ms_ > DEBOUNCE_MS;
    pwr_down_ms_ = 0;
    if (tap) ev |= PwrTap;
  }

  if (boot) {
    if (!boot_down_ms_) {
      boot_down_ms_ = now_ms;
      boot_held_ = false;
    }
    if (!boot_held_ && now_ms - boot_down_ms_ >= BOOT_HOLD_MS) {
      boot_held_ = true;
      ev |= BootHold;
    }
  } else if (boot_down_ms_) {
    bool tap = !boot_held_ && now_ms - boot_down_ms_ > DEBOUNCE_MS;
    boot_down_ms_ = 0;
    if (tap) ev |= BootTap;
  }
  return ev;
}

void Buttons::rearmPwr(bool pressed)
{
  pwr_armed_ = !pressed;
  pwr_down_ms_ = 0;
  pwr_held_ = false;
}

void Buttons::bootUsed(int64_t now_ms)
{
  boot_down_ms_ = now_ms;
  boot_held_ = true;
}

ButtonResponse buttonResponse(Buttons::Event e, bool stopped_alarm, bool display_on)
{
  switch (e) {
    case Buttons::PwrHold: return ButtonResponse::PowerOff;
    case Buttons::BootHold: return ButtonResponse::WifiReset;
    case Buttons::PwrTap:
      if (stopped_alarm || !display_on) return ButtonResponse::ScreenOn;
      return ButtonResponse::ScreenOff;
    case Buttons::BootTap:
      if (stopped_alarm) return ButtonResponse::None;
      return display_on ? ButtonResponse::StepBrightness : ButtonResponse::ScreenOn;
    default: return ButtonResponse::None;
  }
}

}  // namespace app
