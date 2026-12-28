// Host test for hal/charge_trend.h: the charge inference and the time-based smoothing, on synthetic profiles of a Li-ion
// cell (sample spacing 5 s by day, 30 s in the night sleep loop; +-10 mV uniform ADC noise on every raw sample).
//   g++ -std=c++17 -O1 -Wall -Wextra -fsanitize=address,undefined -I firmware/src -o /tmp/charge_trend firmware/test/charge_trend_host_test.cpp && /tmp/charge_trend
// `/tmp/charge_trend --old` runs the same profiles against OldRule, a copy of the rule that Adc_Update() had before
// ChargeTrend (kept here as the reference the new rule is measured against); it is expected to fail some profiles.

#include "hal/charge_trend.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <vector>

// The previous rule, as it was in adc_bsp.cpp: EMA alpha 0.1 per call, a 2 min window, +20 mV sets, -20 mV clears.
class OldRule {
public:
  void update(int64_t now, float v) {
    smooth_ = smooth_ <= 0 ? v : smooth_ + 0.1f * (v - smooth_);
    if (!ref_ms_) {
      ref_ms_ = now;
      ref_v_ = smooth_;
    } else if (now - ref_ms_ >= 120000) {
      float d = smooth_ - ref_v_;
      if (d >= 0.02f) charging_ = true;
      else if (d <= -0.02f) charging_ = false;
      ref_v_ = smooth_;
      ref_ms_ = now;
    }
    if (smooth_ >= 4.18f) charging_ = true;
  }
  bool charging() const { return charging_; }
private:
  float smooth_ = 0, ref_v_ = 0;
  int64_t ref_ms_ = 0;
  bool charging_ = false;
};

static bool useOld = false;
static int fails = 0, runs = 0;
static uint32_t rng = 12345;
static float noise() {  // uniform +-10 mV
  rng = rng * 1664525u + 1013904223u;
  return ((int)(rng >> 8) % 20001 - 10000) * 1e-6f;
}

struct Expect { double from_s, to_s; bool want; };

// Runs one profile: clean(t_s) is the cell voltage, sampled every step_s with noise, from t = 1 s (the clock does not
// start at 0, to catch code that treats 0 as "unset").
static void run(const char *name, double step_s, double dur_s, const std::function<double(double)> &clean,
                const std::vector<Expect> &ex, double load_step_s = -1) {
  ChargeTrend nu;
  OldRule old;
  runs++;
  int bad = 0;
  double firstBad = -1;
  for (double t = 0; t <= dur_s; t += step_s) {
    int64_t ms = (int64_t)((t + 1) * 1000);
    float raw = (float)clean(t) + noise();
    if (load_step_s >= 0 && t >= load_step_s && t < load_step_s + step_s) nu.loadStep(ms);  // the old rule has none
    bool c;
    if (useOld) { old.update(ms, raw); c = old.charging(); }
    else { nu.update(ms, raw); c = nu.charging(); }
    for (const Expect &e : ex)
      if (t >= e.from_s && t <= e.to_s && c != e.want) {
        if (!bad) firstBad = t;
        bad++;
      }
  }
  if (bad) {
    fails++;
    printf("FAIL %-44s step %2.0f s: %d samples wrong, first at t=%.1f min\n", name, step_s, bad, firstBad / 60);
  }
}

static const double MIN = 60;

// Charging at constant current from 3.6 V (rate mV/min) up to 4.15 V, then the CV hold at 4.18..4.20 V.
static double chargeProfile(double t, double start, double rate_mv_min) {
  double v = 3.60 + rate_mv_min * 1e-3 * (t - start) / MIN;
  if (t < start) return 3.60 - 0.0003 * (t / MIN);
  if (v < 4.15) return v;
  double tcv = start + (4.15 - 3.60) / (rate_mv_min * 1e-3) * MIN;  // CC ends here
  if (t < tcv + 5 * MIN) return 4.15 + 0.03 * (t - tcv) / (5 * MIN);  // reaches 4.18 in 5 min
  return 4.18 + 0.02 * (1 - std::exp(-(t - tcv - 5 * MIN) / (20 * MIN)));  // slow top-up to 4.20
}

int main(int argc, char **argv)
{
  useOld = argc > 1 && !strcmp(argv[1], "--old");

  for (double step : {5.0, 30.0}) {
    // Relaxation: the load (radio) stops at t0 and the cell recovers +45 mV (exponential, tau 100 s: mostly done in
    // 5 min), then slowly falls. "Charging" while it rises is tolerated; it must be gone 15 min after the rise ended.
    const double t0 = 10 * MIN;
    run("relaxation false positive clears", step, 120 * MIN, [=](double t) {
      if (t < t0) return 3.755 - 0.0003 * t / MIN;
      return 3.80 - 0.0003 * t / MIN - 0.045 * std::exp(-(t - t0) / 100.0) - 0.0002 * (t - t0) / MIN;
    }, {{t0 + 5 * MIN + 15 * MIN, 120 * MIN, false}});

    // The same relaxation, but the firmware made the load step itself (night sleep: Wi-Fi and screen off) and says so:
    // never charging. The old rule has no such call, so only the new one runs it.
    if (!useOld)
      run("relaxation after a known load step", step, 120 * MIN, [=](double t) {
        if (t < t0) return 3.755 - 0.0003 * t / MIN;
        return 3.80 - 0.0003 * t / MIN - 0.045 * std::exp(-(t - t0) / 100.0) - 0.0002 * (t - t0) / MIN;
      }, {{0, 120 * MIN, false}}, t0);
    // A charger plugged in 1 min after such a load step: seen within SETTLE + the slowest-charge window.
    if (!useOld)
      run("charging right after a known load step", step, 60 * MIN, [=](double t) {
        double v = chargeProfile(t, t0 + MIN, 3.0);
        if (t >= t0) v += 0.045 * (1 - std::exp(-(t - t0) / 100.0));  // relaxation on top
        return v;
      }, {{t0 + 8 * MIN + 10 * MIN, 60 * MIN, true}}, t0);

    // Constant-current charging at 3, 6 and 10 mV/min, then the CV hold: true within 10 min, true to the end.
    for (double rate : {3.0, 6.0, 10.0}) {
      char name[64];
      snprintf(name, sizeof name, "charging %.0f mV/min then CV hold", rate);
      const double start = 10 * MIN;
      double dur = start + (4.15 - 3.60) / (rate * 1e-3) * MIN + 40 * MIN;
      run(name, step, dur, [=](double t) { return chargeProfile(t, start, rate); },
          {{0, start - 1, false}, {start + 10 * MIN, dur, true}});
    }

    // Already at the top when sampling starts: true at once (>= 4.18 V rule).
    run("sits at 4.19 V", step, 30 * MIN, [](double) { return 4.19; }, {{0, 30 * MIN, true}});

    // Unplug at the top: CV hold at 4.19 V, then the cell falls to ~4.10 V within 3 min and slowly on: false within 10 min.
    const double tu = 30 * MIN;
    run("unplug at the top", step, 90 * MIN, [=](double t) {
      if (t < tu) return 4.19;
      return 4.10 + 0.09 * std::exp(-(t - tu) / 60.0) - 0.0002 * (t - tu) / MIN;
    }, {{0, tu - 1, true}, {tu + 10 * MIN, 90 * MIN, false}});

    // Slow overnight discharge, -3 mV per 10 min, for 8 h: never true.
    run("overnight discharge", step, 8 * 60 * MIN, [](double t) { return 3.85 - 0.0003 * t / (10 * MIN); },
        {{0, 8 * 60 * MIN, false}});

    // Radio bursts: -40 mV for 30 s every 5 min on a resting cell: never true.
    run("radio bursts", step, 120 * MIN, [](double t) {
      double v = 3.85 - 0.0002 * t / MIN;
      double ph = std::fmod(t, 5 * MIN);  // first burst at 100 s: the filter starts on a resting cell
      return (ph >= 100 && ph < 130) ? v - 0.040 : v;
    }, {{0, 120 * MIN, false}});

    // Radio bursts hit right after the cell has relaxed (dip, then recovery to the old level).
    run("burst after relaxation", step, 60 * MIN, [](double t) {
      double v = 3.80;
      return (t >= 20 * MIN && t < 20 * MIN + 30) ? v - 0.040 : v;
    }, {{0, 60 * MIN, false}});
  }

  printf("%s: %d profiles, %d failed\n", useOld ? "OLD rule" : "ChargeTrend", runs, fails);
  return fails;
}
