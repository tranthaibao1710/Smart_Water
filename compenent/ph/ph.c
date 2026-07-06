#include "ph.h"

#include "esp_log.h"

static const char *TAG = "PH";

esp_err_t ph4502c_init(ph4502c_Typedef *dev, adc_unit_t unit, adc_channel_t channel)
{
    if (dev == NULL)
        return ESP_ERR_INVALID_ARG;

    dev->unit = unit;
    dev->channel = channel;
    dev->bitwidth = ADC_BITWIDTH_DEFAULT;
    dev->atten = ADC_ATTEN_DB_12;

    adc_oneshot_unit_init_cfg_t init_config = {
        .unit_id = dev->unit,
        .ulp_mode = ADC_ULP_MODE_DISABLE,
    };
    esp_err_t ret = adc_oneshot_new_unit(&init_config, &dev->adc_handle);
    if (ret != ESP_OK)
        return ret;

    adc_oneshot_chan_cfg_t chan_config = {
        .bitwidth = dev->bitwidth,
        .atten = dev->atten,
    };
    return adc_oneshot_config_channel(dev->adc_handle, dev->channel, &chan_config);
}

esp_err_t ph4502c_read_ph(const ph4502c_Typedef *dev, float *ph_value)
{
    if (dev == NULL || ph_value == NULL)
        return ESP_ERR_INVALID_ARG;

    // Average multiple samples to reduce ADC noise
    int32_t sum = 0;
    for (int i = 0; i < PH_SAMPLE_COUNT; i++)
    {
        int raw = 0;
        esp_err_t ret = adc_oneshot_read(dev->adc_handle, dev->channel, &raw);
        if (ret != ESP_OK)
            return ret;
        sum += raw;
    }

    float avg_raw = (float)sum / PH_SAMPLE_COUNT;
    float voltage = avg_raw * PH_VREF_V / PH_ADC_MAX;

    ESP_LOGI(TAG, "raw=%.1f voltage=%.3f V", avg_raw, voltage);

    // Convert voltage to pH using linear calibration formula:
    // pH = 7.0 + (V_at_pH7 - voltage) / slope
    *ph_value = 7.0f + (PH_VOLTAGE_AT_PH7 - voltage) / PH_SLOPE_V_PER_PH;

    return ESP_OK;
}
