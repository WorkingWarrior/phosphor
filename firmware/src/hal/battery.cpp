#include <stdio.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <esp_adc/adc_oneshot.h>
#include <esp_log.h>

#include "battery.h"
#include "charge_trend.h"

static adc_cali_handle_t cali_handle;
static adc_oneshot_unit_handle_t adc1_handle;
static float battery_divider = 3.0f;

void Adc_PortInit(float divider) {
  battery_divider = divider;
  adc_cali_curve_fitting_config_t cali_config = {};
  cali_config.unit_id = ADC_UNIT_1;
  cali_config.atten = ADC_ATTEN_DB_12;
  cali_config.bitwidth = ADC_BITWIDTH_12;
  ESP_ERROR_CHECK(adc_cali_create_scheme_curve_fitting(&cali_config, &cali_handle));

  adc_oneshot_unit_init_cfg_t init_config1 = {};
  init_config1.unit_id = ADC_UNIT_1;
  ESP_ERROR_CHECK(adc_oneshot_new_unit(&init_config1, &adc1_handle));
  adc_oneshot_chan_cfg_t config = {};
  config.bitwidth = ADC_BITWIDTH_12;
  config.atten = ADC_ATTEN_DB_12;
  ESP_ERROR_CHECK(adc_oneshot_config_channel(adc1_handle, ADC_CHANNEL_3, &config));
}

float Adc_GetBatteryVoltage(int *data) {
  int value = 0;
  int tage = 0;
  float vol = 0;
  esp_err_t err;
  err = adc_oneshot_read(adc1_handle, ADC_CHANNEL_3, &value);
  if (err == ESP_OK) {
    adc_cali_raw_to_voltage(cali_handle, value, &tage);
    vol = 0.001 * tage * battery_divider;
  }
  if (data) {
    *data = value;
  }
  return vol;
}

// Li-ion discharge curve (open-circuit volts -> percent); the straight 3.0-4.12 V line read 50 % at 3.56 V, which is
// already nearly empty for a real cell.
static const struct { float v; uint8_t pct; } CURVE[] = {
  { 4.15f, 100 }, { 4.05f, 90 }, { 3.97f, 80 }, { 3.90f, 70 }, { 3.84f, 60 }, { 3.80f, 50 },
  { 3.77f, 40 }, { 3.74f, 30 }, { 3.70f, 20 }, { 3.64f, 10 }, { 3.30f, 0 },
};

static float curvePercent(float v) {
  const int n = sizeof(CURVE) / sizeof(CURVE[0]);
  if (v >= CURVE[0].v) return 100;
  if (v <= CURVE[n - 1].v) return 0;
  for (int i = 1; i < n; i++) {
    if (v >= CURVE[i].v) {
      float t = (v - CURVE[i].v) / (CURVE[i - 1].v - CURVE[i].v);
      return CURVE[i].pct + t * (CURVE[i - 1].pct - CURVE[i].pct);
    }
  }
  return 0;
}

// Smoothed state, advanced by Adc_Update() (every 5 s by day, about every 30 s in the night sleep loop). The filter and the
// charge inference are time-based and live in ChargeTrend.h, so they do not depend on the call interval.
static ChargeTrend trend;
static float last_sample_v = 0;

void Adc_Update(void) {
  // Average a few raw reads: one sample jumps by tens of mV while the radio draws current.
  float sum = 0;
  int ok = 0;
  for (int i = 0; i < 8; i++) {
    float v = Adc_GetBatteryVoltage(NULL);
    if (v > 0) { sum += v; ok++; }
  }
  if (!ok) return;
  last_sample_v = sum / ok;
  trend.update(esp_timer_get_time() / 1000, last_sample_v);
}

float Adc_LastSampleV(void) {
  return last_sample_v;
}

float Adc_GetSmoothedVoltage(void) {
  if (trend.smoothed() <= 0) Adc_Update();
  return trend.smoothed();
}

uint8_t Adc_GetBatteryLevel(void) {
  return (uint8_t)(curvePercent(Adc_GetSmoothedVoltage()) + 0.5f);
}

bool Adc_IsCharging(void) {
  return trend.charging();
}

void Adc_LoadStep(void) {
  trend.loadStep(esp_timer_get_time() / 1000);
}
