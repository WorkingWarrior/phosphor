#ifndef ADC_BSP_H
#define ADC_BSP_H

#include <stdint.h>

// divider: battery voltage per volt at the ADC pin (Touch LCD 3.49: 3).
void Adc_PortInit(float divider = 3.0f);
float Adc_GetBatteryVoltage(int *data);
// Adc_Update() samples and advances the filters (call every few seconds; the filters are time-based, so the interval may
// vary); the getters below read the filtered result.
void Adc_Update(void);
float Adc_LastSampleV(void);        // unfiltered average of the 8 reads of the latest Adc_Update(); 0 if none yet
float Adc_GetSmoothedVoltage(void);
uint8_t Adc_GetBatteryLevel(void);  // discharge-curve percent of the smoothed voltage
bool Adc_IsCharging(void);          // inferred from the voltage (no charge pin on the Touch LCD 3.49)
void Adc_LoadStep(void);            // the caller just cut the load: the voltage rise that follows is no charger


#endif