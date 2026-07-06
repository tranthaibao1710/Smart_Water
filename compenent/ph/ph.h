#ifndef PH_H
#define PH_H

#include "esp_adc/adc_oneshot.h"
#include "esp_err.h"
#include <stdint.h>
#include <stdio.h>

// --- Calibration constants (adjust after physical calibration) ---
#define PH_VREF_V           3.3f    // ESP32 ADC reference voltage (V)
#define PH_ADC_MAX          4095.0f // 12-bit ADC
#define PH_VOLTAGE_AT_PH7   2.7f    // Sensor output voltage at pH 7.0
#define PH_SLOPE_V_PER_PH   0.18f   // Voltage change per pH unit (V/pH)
#define PH_SAMPLE_COUNT     50      // Number of samples to average

typedef struct
{
    adc_oneshot_unit_handle_t adc_handle;
    adc_channel_t channel;
    adc_unit_t unit;
    adc_bitwidth_t bitwidth;
    adc_atten_t atten;
} ph4502c_Typedef;

esp_err_t ph4502c_init(ph4502c_Typedef *dev, adc_unit_t unit, adc_channel_t channel);
esp_err_t ph4502c_read_ph(const ph4502c_Typedef *dev, float *ph_value);

#endif // PH_H
