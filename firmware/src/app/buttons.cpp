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

#ifdef BOARD_TOUCH349

#include "display_policy.h"
#include "power.h"
#include "../hal/buttons.h"

namespace app::keys {

namespace {
Host host = {};
Buttons buttons;
}

void begin(const Host &h)
{
  host = h;
  buttons.rearmPwr(hal::buttons::pwr());
}

void poll(int64_t now_ms)
{
  bool pwr = hal::buttons::pwr(), boot = hal::buttons::boot();
  if (pwr || boot) power().noteInput(now_ms);
  unsigned ev = buttons.sample(pwr, boot, now_ms);
  for (Buttons::Event e : { Buttons::PwrHold, Buttons::PwrTap, Buttons::BootHold, Buttons::BootTap }) {
    if (!(ev & e)) continue;
    bool tap = e == Buttons::PwrTap || e == Buttons::BootTap;
    switch (buttonResponse(e, tap && host.tap_used(), display::on())) {
      case ButtonResponse::ScreenOn: display::setOn(true); break;
      case ButtonResponse::ScreenOff: display::setOn(false); break;
      case ButtonResponse::StepBrightness: display::step(); break;
      case ButtonResponse::PowerOff: power().powerOff(); break;
      case ButtonResponse::WifiReset: host.wifi_reset(); break;
      case ButtonResponse::None: break;
    }
  }
}

Buttons &state() { return buttons; }

}  // namespace app::keys

#endif
