#pragma once

// Low-battery cut-off decision: when the board should release its battery latch (TCA9554 EXIO6 -> SYS_EN) so the cell
// is not run down by the board. No hardware here, the host test (firmware/test/battery_guard_host_test.cpp) runs it.
//
// Thresholds (what they rest on; none of it is measured on this board's own cell, see the audit report):
// - The firmware's own curve (adc_bsp.cpp) puts 0 % at 3.30 V and 10 % at 3.64 V: below about 3.4 V open-circuit a
//   Li-ion/LiPo cell holds only a few percent of its charge (the knee of the discharge curve), so cutting there wastes
//   almost nothing.
// - The 3V3 rail comes from an MP1605 buck from VSYS; with the battery as the source it leaves regulation once VBAT
//   falls toward 3.3 V plus its dropout, and the ESP32-S3 brownout (level 7, ~2.44 V) is far below that: running on
//   past ~3.3 V gives no useful time, only a rail out of spec.
// - After the cut-off the cell still feeds the 200k+100k divider (~14 uA), the protection IC and the RTC diode: with
//   the few percent left at 3.4 V that is weeks to months before the cell protection (unknown HM5411H threshold, Li-ion
//   protectors trip at roughly 2.5-3.0 V) cuts it, instead of hours when the board runs on.
// - At rest (light sleep, a few mA) the reading is near the open-circuit voltage: CUTOFF_REST_MV. Awake the backlight,
//   Wi-Fi and the speaker draw 100-300 mA; through the cell's internal resistance and the wiring (a few hundred mOhm)
//   that is a sag of tens of mV, hence the lower CUTOFF_LOAD_MV on the smoothed (50 s) voltage.
// - Confirmation: CONFIRM readings in a row under the threshold, at least MIN_GAP_MS apart (5 s awake, 30 s asleep),
//   so a dip under a burst of load or one bad ADC read never cuts.
// - Hysteresis: after a cut-off the next start on battery must read at least REARM_MV (cut-off + 100 mV: a cell that
//   was cut under load recovers by tens of mV once relieved), else it cuts again; it never loops by itself, because
//   without USB the board only starts again on a press of PWR.
// - External power: never with a USB host or while the battery reads as charging. A wall charger is not visible to the
//   firmware (no VBUS or charge-status signal), so the board side checks whether it still runs after the release.

#include <cstdint>

enum class GuardAction : uint8_t { None, Low, CutOff };

class BatteryGuard {
 public:
  static constexpr uint16_t CUTOFF_REST_MV = 3400;
  static constexpr uint16_t CUTOFF_LOAD_MV = 3300;
  static constexpr uint16_t REARM_MV = CUTOFF_REST_MV + 100;
  static constexpr uint16_t MIN_VALID_MV = 2500;  // under this the reading is wrong (the chip browns out first)
  static constexpr uint16_t MAX_VALID_MV = 4500;
  static constexpr int CONFIRM = 3;
  static constexpr uint32_t MIN_GAP_MS = 4000;

  // The run before ended with a low-battery cut-off (stored by the board): hold the higher threshold until the battery
  // has been charged above it.
  void setAfterCut(bool v) { after_cut_ = v; }
  bool afterCut() const { return after_cut_; }

  uint16_t threshold(bool rest) const { return after_cut_ ? REARM_MV : rest ? CUTOFF_REST_MV : CUTOFF_LOAD_MV; }

  // One battery reading. rest: taken in the night light sleep (fresh average of raw reads), else the smoothed voltage
  // while awake. external: a USB host, or the battery reads as charging.
  GuardAction feed(uint32_t now_ms, uint16_t mv, bool rest, bool external)
  {
    if (mv < MIN_VALID_MV || mv > MAX_VALID_MV) return GuardAction::None;  // ADC fault: neither counts nor clears
    if (after_cut_ && mv >= REARM_MV) after_cut_ = false;
    if (external || mv >= threshold(rest)) {
      below_ = 0;
      return GuardAction::None;
    }
    if (below_ && now_ms - last_ms_ < MIN_GAP_MS) return GuardAction::None;  // too close to count again
    last_ms_ = now_ms;
    below_++;
    if (below_ >= CONFIRM) return GuardAction::CutOff;
    return below_ == 1 ? GuardAction::Low : GuardAction::None;
  }

  void reset() { below_ = 0; }

 private:
  int below_ = 0;
  uint32_t last_ms_ = 0;
  bool after_cut_ = false;
};
