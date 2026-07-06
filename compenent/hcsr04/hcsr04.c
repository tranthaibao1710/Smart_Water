#include "hcsr04.h"

#include "esp_timer.h"

#if __has_include("esp_rom/esp_rom_sys.h")
#include "esp_rom/esp_rom_sys.h"
#define HCSR04_DELAY_US(us) esp_rom_delay_us(us)
#elif __has_include("esp_rom/ets_sys.h")
#include "esp_rom/ets_sys.h"
#define HCSR04_DELAY_US(us) ets_delay_us(us)
#elif __has_include("rom/ets_sys.h")
#include "rom/ets_sys.h"
#define HCSR04_DELAY_US(us) ets_delay_us(us)
#else
#error "No suitable ROM delay header found for this ESP-IDF version."
#endif

#define HCSR04_DEFAULT_ECHO_TIMEOUT_US 30000

esp_err_t hcsr04_init(hcsr04_t *dev, gpio_num_t trig_gpio, gpio_num_t echo_gpio)
{
    if (dev == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    dev->trig_gpio = trig_gpio;
    dev->echo_gpio = echo_gpio;
    dev->echo_timeout_us = HCSR04_DEFAULT_ECHO_TIMEOUT_US;

    gpio_reset_pin(dev->trig_gpio);
    gpio_set_direction(dev->trig_gpio, GPIO_MODE_OUTPUT);
    gpio_set_level(dev->trig_gpio, 0);

    gpio_reset_pin(dev->echo_gpio);
    gpio_set_direction(dev->echo_gpio, GPIO_MODE_INPUT);

    return ESP_OK;
}

esp_err_t hcsr04_read_distance_cm(const hcsr04_t *dev, float *distance_cm)
{
    int64_t start_wait = 0;
    int64_t pulse_start = 0;
    int64_t pulse_end = 0;

    if (dev == NULL || distance_cm == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    gpio_set_level(dev->trig_gpio, 0);
    HCSR04_DELAY_US(2);
    gpio_set_level(dev->trig_gpio, 1);
    HCSR04_DELAY_US(10);
    gpio_set_level(dev->trig_gpio, 0);

    start_wait = esp_timer_get_time();
    while (gpio_get_level(dev->echo_gpio) == 0) {
        if ((esp_timer_get_time() - start_wait) > dev->echo_timeout_us) {
            return ESP_ERR_TIMEOUT;
        }
    }

    pulse_start = esp_timer_get_time();
    while (gpio_get_level(dev->echo_gpio) == 1) {
        if ((esp_timer_get_time() - pulse_start) > dev->echo_timeout_us) {
            return ESP_ERR_TIMEOUT;
        }
    }
    pulse_end = esp_timer_get_time();

    *distance_cm = ((float)(pulse_end - pulse_start) * 0.0343f) / 2.0f;
    return ESP_OK;
}
