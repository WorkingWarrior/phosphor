#include "backlight.h"

#include "expander.h"
#include <algorithm>
#include <driver/ledc.h>
#include <esp_err.h>

namespace hal::backlight {

namespace {
constexpr int V1_PIN = 8;
constexpr int V2_PIN = 42;
bool v2_ = false;
bool fade_ok_ = false;  // LEDC fade driver installed

uint32_t dutyOf(int pct) { return (100 - std::clamp(pct, 0, 100)) * 256 / 100; }
}  // namespace

void begin(bool v2)
{
  v2_ = v2;
  ledc_timer_config_t timer = {};
  timer.speed_mode = LEDC_LOW_SPEED_MODE;
  timer.duty_resolution = LEDC_TIMER_8_BIT;
  timer.timer_num = LEDC_TIMER_3;
  timer.freq_hz = 50 * 1000;
  timer.clk_cfg = LEDC_USE_RC_FAST_CLK;
  ESP_ERROR_CHECK_WITHOUT_ABORT(ledc_timer_config(&timer));

  ledc_channel_config_t channel = {};
  channel.gpio_num = v2 ? V2_PIN : V1_PIN;
  channel.speed_mode = LEDC_LOW_SPEED_MODE;
  channel.channel = LEDC_CHANNEL_1;
  channel.timer_sel = LEDC_TIMER_3;
  channel.duty = 256;  // dark (active low) until the first picture comes in with the power-on transition
  channel.hpoint = 0;
  ESP_ERROR_CHECK_WITHOUT_ABORT(ledc_channel_config(&channel));
  // Fades run in the LEDC hardware: the loop does not wait for them (stage 2; they were 10 ms vTaskDelay steps).
  fade_ok_ = ledc_fade_func_install(0) == ESP_OK;
}

void set(int pct)
{
  if (fade_ok_) {
    ledc_fade_stop(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1);  // a fade still running would overwrite the duty
    ledc_set_duty_and_update(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, dutyOf(pct), 0);
    return;
  }
  ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, dutyOf(pct));
  ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1);
}

void fade(int to_pct, int ms, bool wait)
{
  if (!fade_ok_) {
    set(to_pct);
    return;
  }
  ledc_fade_stop(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1);
  ledc_set_fade_time_and_start(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, dutyOf(to_pct), std::max(ms, 1),
                               wait ? LEDC_FADE_WAIT_DONE : LEDC_FADE_NO_WAIT);
}

// BL_EN switches the AP3032 boost converter that feeds the LEDs. Off, nothing lights whatever GPIO42 does; GPIO42 is
// then left low (no current from it through R52/R49 into the converter's FB node, ~65 uA when high), and light sleep
// isolates it anyway. On: GPIO42 back to "dark" first, then BL_EN, and a fade brings the light up.
void power(bool on)
{
  if (!v2_) return;
  if (on) {
    set(0);  // dark (active low), output enabled again
    expander::setOutput(expander::EXIO_V2_BL_EN, true);
  } else {
    expander::setOutput(expander::EXIO_V2_BL_EN, false);
    ledc_stop(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, 0);
  }
}

}  // namespace hal::backlight
