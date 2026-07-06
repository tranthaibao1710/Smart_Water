#pragma once

#include <stdint.h>

#include "driver/gpio.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    gpio_num_t trig_gpio;
    gpio_num_t echo_gpio;
    int64_t echo_timeout_us;
} hcsr04_t;

esp_err_t hcsr04_init(hcsr04_t *dev, gpio_num_t trig_gpio, gpio_num_t echo_gpio);
esp_err_t hcsr04_read_distance_cm(const hcsr04_t *dev, float *distance_cm);

#ifdef __cplusplus
}
#endif
