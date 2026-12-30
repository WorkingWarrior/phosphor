#ifndef CHARGE_TREND_H
#define CHARGE_TREND_H

#include <cmath>
#include <cstdint>

// Infers "the battery is on a charger" from the battery voltage alone, and smooths that voltage.
//
// THIS IS AN INFERENCE, NOT A MEASUREMENT. The Touch LCD 3.49 has no charge-status signal for the MCU (the charger's
// STAT pin only drives an LED), so all we see is the cell voltage. Known limits:
//  - Right after boot or a long gap in samples there is no history, so the rise rule is silent for about
//    MIN_SPAN_MS; a cell charging below 4.18 V is only recognised after that.
//  - A rise that is not charging (relaxation after a heavy load stops: +30..60 mV over ~5 min) reads as charging
//    until it leaves the window, up to about WINDOW_MS later. That is the price for never getting stuck.
//  - A cell held at 4.18 V or more reads as charging, whatever the source. Charging that stalls below 4.18 V (a
//    charger load that eats all the current) is seen as "not charging".
//  - A charger that is plugged in but whose cell sits flat just under 4.18 V is seen as "not charging".
//
// Rule, evaluated on the smoothed voltage after every sample:
//  1. smoothed >= FULL_V: charging. A cell only sits this high while the charger holds it (CV phase / full hold).
//  2. else charging when the smoothed voltage is at least RISE_V above where it was about WINDOW_MS ago (debounced).
//  There is no latch: the state is recomputed from the window every time, so a false positive always drains out of the
//  window and cannot stick (the old rule cleared only on a fall, which never comes at night).
//
// Time constants, from the profiles in firmware/test/charge_trend_host_test.cpp:
//  - SMOOTH_TAU_S 50: what 5 s samples x alpha 0.1 gave before. A 30 s radio burst of -40 mV moves the smoothed value
//    by at most ~18 mV for about a minute.
//  - RISE_V 15 mV: well above the smoothed ADC noise of a resting cell (+-3 mV, so a few mV of difference) and the
//    window-start average, and above what a 30 s radio burst leaves (its dip, ~18 mV smoothed, is averaged down to
//    under 10 mV in the window start); below what constant-current charging gives (3 mV/min x 10 min = 30 mV, minus
//    the filter lag and the averaged window start, ~25 mV, which leaves margin against noise).
//  - WINDOW_MS 10 min: the slowest charge (3 mV/min) needs ~7 min to rise 15 mV, so it reads true within 10 min, and a
//    relaxation rise (done in ~5-8 min) is out of the window ~10 min after it stops rising, inside the 15 min limit.
//  - DEBOUNCE_MS 90 s: the rise verdict must hold this long (three night samples) to change; it removes one-sample
//    flips from noise and costs 90 s of delay in both directions, which fits in the limits above.
//  - MIN_SPAN_MS 5 min: do not judge a rise from less history than this (two close samples are only noise).
//  - SETTLE_MS 8 min: after a load step the firmware itself makes (the night sleep switching Wi-Fi and the screen off),
//    loadStep() drops the history and records none until the relaxation is done (~5-8 min), so that rise is never read
//    as charging. The price: a charger plugged in during those minutes is seen up to SETTLE_MS + MIN_SPAN_MS later
//    (a USB host is seen at once through its own signal, and 4.18 V still counts).
class ChargeTrend {
public:
  static constexpr float SMOOTH_TAU_S = 50.0f;
  static constexpr float FULL_V = 4.18f;
  static constexpr float RISE_V = 0.015f;
  static constexpr int64_t WINDOW_MS = 10 * 60 * 1000;
  static constexpr int64_t MIN_SPAN_MS = 5 * 60 * 1000;
  static constexpr int REF_N = 4;  // snapshots averaged for the window start (~100 s)
  static constexpr int64_t DEBOUNCE_MS = 90 * 1000;
  static constexpr int64_t SNAP_MS = 25 * 1000;  // history resolution; the night loop samples every 30 s
  static constexpr int64_t SETTLE_MS = 8 * 60 * 1000;

  // The load just dropped (known to the caller): the voltage will creep up for minutes without any charger.
  void loadStep(int64_t t_ms) {
    n_ = 0;
    rise_ = pending_ = false;
    settle_until_ = t_ms + SETTLE_MS;
    charging_ = smooth_ >= FULL_V;
  }

  // Feed one raw voltage (volts, >0) taken at t_ms (any monotonic clock). The first sample initialises the filter.
  void update(int64_t t_ms, float raw_v) {
    if (smooth_ <= 0) {
      smooth_ = raw_v;
    } else if (t_ms > last_ms_) {
      float alpha = 1.0f - std::exp(-(float)(t_ms - last_ms_) / (SMOOTH_TAU_S * 1000.0f));
      smooth_ += alpha * (raw_v - smooth_);
    }
    last_ms_ = t_ms;

    if (t_ms < settle_until_) {  // relaxing after a load step: no history, no rise verdict
      charging_ = smooth_ >= FULL_V;
      return;
    }
    // Keep one snapshot per SNAP_MS, drop those older than the window (plus one snapshot of slack).
    if (n_ == 0 || t_ms - t_[n_ - 1] >= SNAP_MS) {
      if (n_ == CAP) shift(1);
      t_[n_] = t_ms;
      v_[n_] = smooth_;
      n_++;
    }
    int drop = 0;
    while (drop < n_ && t_ms - t_[drop] > WINDOW_MS) drop++;
    if (drop) shift(drop);

    bool rising = false;
    if (n_ > 0 && t_ms - t_[0] >= MIN_SPAN_MS) {
      // The start of the window is the mean of its oldest few snapshots, so one burst-dip or one noisy sample there
      // does not fake a rise.
      int k = n_ < REF_N ? n_ : REF_N;
      float ref = 0;
      for (int i = 0; i < k; i++) ref += v_[i];
      rising = smooth_ - ref / k >= RISE_V;
    }
    // One sample on the wrong side of the threshold (noise on top of a burst recovery) must not flip the state: the
    // verdict has to hold for DEBOUNCE_MS before it replaces the previous one.
    if (rising == rise_) {
      pending_ = false;
    } else if (!pending_) {
      pending_ = true;
      pending_ms_ = t_ms;
    } else if (t_ms - pending_ms_ >= DEBOUNCE_MS) {
      rise_ = rising;
      pending_ = false;
    }
    charging_ = smooth_ >= FULL_V || rise_;
  }

  bool charging() const { return charging_; }
  float smoothed() const { return smooth_; }  // 0 until the first sample

private:
  static constexpr int CAP = 32;  // WINDOW_MS / SNAP_MS = 24, with room
  float smooth_ = 0;
  int64_t last_ms_ = 0;
  int64_t t_[CAP] = {};
  float v_[CAP] = {};
  int n_ = 0;
  bool charging_ = false;
  bool rise_ = false;     // debounced result of the rise rule
  bool pending_ = false;  // the rise rule disagrees with rise_ since pending_ms_
  int64_t pending_ms_ = 0;
  int64_t settle_until_ = 0;

  void shift(int k) {
    for (int i = k; i < n_; i++) { t_[i - k] = t_[i]; v_[i - k] = v_[i]; }
    n_ -= k;
  }
};

#endif
