#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hcsr04.h"
#include "ph.h"
#include "lcd.h"
#include "wifi_portal.h"
// HC-SR04
#define HCSR04_TRIG_GPIO GPIO_NUM_32
#define HCSR04_ECHO_GPIO GPIO_NUM_33

// 2 relay / 2 pump
#define PUMP_DRAIN_GPIO GPIO_NUM_16
#define PUMP_FILL_GPIO GPIO_NUM_17

#define PUMP_ACTIVE_LEVEL 1
#define PUMP_INACTIVE_LEVEL 0

// Sensor to tank-bottom distance (cm)
#define TANK_HEIGHT_CM 6.0f
// Distance measured by HC-SR04 when the tank is empty.
#define EMPTY_DISTANCE_CM 5.8f
// Turn ON drain pump when water >= HIGH_LEVEL_CM
#define HIGH_LEVEL_CM 3.5f
// Turn ON fill pump when water <= LOW_LEVEL_CM
#define LOW_LEVEL_CM 2.5f
// Hysteresis to avoid relay toggling
#define HYSTERESIS_CM 0.4f
// Drain water in AUTO mode when pH is outside this safe range.
#define PH_LOW_LIMIT 6.0f
#define PH_HIGH_LIMIT 8.5f

#define MEASURE_INTERVAL_MS 1000

// LCD I2C
#define LCD_SDA_GPIO GPIO_NUM_21
#define LCD_SCL_GPIO GPIO_NUM_22
#define LCD_I2C_PORT I2C_NUM_0
#define LCD_I2C_FREQ_HZ 100000
#define LCD_I2C_ADDR 0x27

// Blynk MQTT. MQTT API uses Datastream Names, not virtual pin numbers.
#define BLYNK_DEVICE_TOKEN "Q4pCMkRiC-U_Z_Hai7uS5GzJ37VC804x"
#define BLYNK_DS_LEVEL "WaterLevel"
#define BLYNK_DS_PH "pH"
#define BLYNK_DS_DRAIN_PUMP "PumpDrain"
#define BLYNK_DS_FILL_PUMP "PumpFill"
#define BLYNK_DS_MODE "Mode"
#define BLYNK_DS_STATUS "Status"
#define BLYNK_DS_ALARM "Alarm"
#define BLYNK_DS_UPTIME "UptimeSec"
#define BLYNK_DS_AUTO_MANUAL "AutoManual"
#define BLYNK_DS_MANUAL_DRAIN "ManualDrain"
#define BLYNK_DS_MANUAL_FILL "ManualFill"

static const char *TAG = "WATER_CTRL";
static const char *ALARM_OK = "OK";
static hcsr04_t water_sensor;
static ph4502c_Typedef ph_sensor;
static LCD_Typedef lcd;
static volatile bool manual_mode = false;
static volatile bool manual_drain_on = false;
static volatile bool manual_fill_on = false;

typedef enum
{
    MODE_IDLE = 0,
    MODE_FILLING,
    MODE_DRAINING
} control_mode_t;

typedef enum
{
    SYSTEM_STATUS_BOOTING = 0,
    SYSTEM_STATUS_OK,
    SYSTEM_STATUS_SENSOR_WARN,
    SYSTEM_STATUS_FAILSAFE,
    SYSTEM_STATUS_MANUAL
} system_status_t;

static const char *mode_to_string(control_mode_t mode)
{
    switch (mode)
    {
    case MODE_IDLE:
        return "IDLE";
    case MODE_FILLING:
        return "FILLING";
    case MODE_DRAINING:
        return "DRAINING";
    default:
        return "UNKNOWN";
    }
}

static const char *mode_to_lcd_string(control_mode_t mode)
{
    switch (mode)
    {
    case MODE_IDLE:
        return "IDLE";
    case MODE_FILLING:
        return "FILL";
    case MODE_DRAINING:
        return "DRAIN";
    default:
        return "ERR";
    }
}

static const char *status_to_string(system_status_t status)
{
    switch (status)
    {
    case SYSTEM_STATUS_BOOTING:
        return "BOOTING";
    case SYSTEM_STATUS_OK:
        return "OK";
    case SYSTEM_STATUS_SENSOR_WARN:
        return "SENSOR_WARN";
    case SYSTEM_STATUS_FAILSAFE:
        return "FAILSAFE";
    case SYSTEM_STATUS_MANUAL:
        return "MANUAL";
    default:
        return "UNKNOWN";
    }
}

static const char *on_off_string(bool is_on)
{
    return is_on ? "ON" : "OFF";
}

static bool blynk_value_is_on(const char *value)
{
    return strcmp(value, "1") == 0 || strcmp(value, "on") == 0 ||
           strcmp(value, "ON") == 0 || strcmp(value, "true") == 0 ||
           strcmp(value, "TRUE") == 0;
}

static void blynk_downlink_handler(const char *datastream, const char *value)
{
    bool is_on = blynk_value_is_on(value);

    if (strcmp(datastream, BLYNK_DS_AUTO_MANUAL) == 0)
    {
        manual_mode = is_on;
        ESP_LOGI(TAG, "Blynk AutoManual=%s", manual_mode ? "MANUAL" : "AUTO");
    }
    else if (strcmp(datastream, BLYNK_DS_MANUAL_DRAIN) == 0)
    {
        manual_drain_on = is_on;
        ESP_LOGI(TAG, "Blynk ManualDrain=%s", manual_drain_on ? "ON" : "OFF");
    }
    else if (strcmp(datastream, BLYNK_DS_MANUAL_FILL) == 0)
    {
        manual_fill_on = is_on;
        ESP_LOGI(TAG, "Blynk ManualFill=%s", manual_fill_on ? "ON" : "OFF");
    }
}

static void set_pumps(bool drain_on, bool fill_on)
{
    if (drain_on && fill_on)
    {
        ESP_LOGW(TAG, "Pump interlock: drain and fill requested together, keeping drain only");
        fill_on = false;
    }

    gpio_set_level(PUMP_DRAIN_GPIO, drain_on ? PUMP_ACTIVE_LEVEL : PUMP_INACTIVE_LEVEL);
    gpio_set_level(PUMP_FILL_GPIO, fill_on ? PUMP_ACTIVE_LEVEL : PUMP_INACTIVE_LEVEL);
}

static void init_pumps(void)
{
    gpio_reset_pin(PUMP_DRAIN_GPIO);
    gpio_set_direction(PUMP_DRAIN_GPIO, GPIO_MODE_OUTPUT);

    gpio_reset_pin(PUMP_FILL_GPIO);
    gpio_set_direction(PUMP_FILL_GPIO, GPIO_MODE_OUTPUT);

    set_pumps(false, false);
}

static esp_err_t read_filtered_distance_cm(float *distance_cm)
{
    float samples[5];
    int sample_count = 0;

    for (int i = 0; i < 5; i++)
    {
        float sample = 0.0f;
        if (hcsr04_read_distance_cm(&water_sensor, &sample) == ESP_OK)
        {
            samples[sample_count++] = sample;
        }
        vTaskDelay(pdMS_TO_TICKS(40));
    }

    if (sample_count == 0)
    {
        return ESP_ERR_TIMEOUT;
    }

    for (int i = 1; i < sample_count; i++)
    {
        float key = samples[i];
        int j = i - 1;
        while (j >= 0 && samples[j] > key)
        {
            samples[j + 1] = samples[j];
            j--;
        }
        samples[j + 1] = key;
    }

    *distance_cm = samples[sample_count / 2];
    return ESP_OK;
}


static bool ph_value_is_valid(float ph_value)
{
    return ph_value >= 0.0f && ph_value <= 14.0f;
}

static float calculate_water_level_cm(float distance_cm)
{
    float water_level_cm = EMPTY_DISTANCE_CM - distance_cm;

    if (water_level_cm < 0.0f)
    {
        water_level_cm = 0.0f;
    }
    if (water_level_cm > TANK_HEIGHT_CM)
    {
        water_level_cm = TANK_HEIGHT_CM;
    }

    return water_level_cm;
}

static void publish_telemetry(float water_level_cm,
                              float ph_value,
                              bool drain_on,
                              bool fill_on,
                              const char *mode_name,
                              system_status_t status,
                              const char *alarm)
{
    char buf[50];

    snprintf(buf, sizeof(buf), "%.1f", water_level_cm);
    wifi_portal_blynk_publish(BLYNK_DS_LEVEL, buf);

    snprintf(buf, sizeof(buf), "%.2f", ph_value);
    wifi_portal_blynk_publish(BLYNK_DS_PH, buf);

    wifi_portal_blynk_publish(BLYNK_DS_DRAIN_PUMP, drain_on ? "1" : "0");
    wifi_portal_blynk_publish(BLYNK_DS_FILL_PUMP, fill_on ? "1" : "0");
    wifi_portal_blynk_publish(BLYNK_DS_MODE, mode_name);
    wifi_portal_blynk_publish(BLYNK_DS_STATUS, status_to_string(status));
    wifi_portal_blynk_publish(BLYNK_DS_ALARM, alarm);

    snprintf(buf, sizeof(buf), "%lu", (unsigned long)((xTaskGetTickCount() * portTICK_PERIOD_MS) / 1000));
    wifi_portal_blynk_publish(BLYNK_DS_UPTIME, buf);
}

void app_main(void)
{
    wifi_portal_start();
    wifi_portal_blynk_set_downlink_handler(blynk_downlink_handler);
    wifi_portal_blynk_start(BLYNK_DEVICE_TOKEN);
    init_pumps();

    // Init LCD
    ESP_LOGI(TAG, "Dang khoi tao LCD I2C addr=0x%02X SDA=%d SCL=%d", LCD_I2C_ADDR, LCD_SDA_GPIO, LCD_SCL_GPIO);
    i2c_master_init(&lcd, LCD_SDA_GPIO, LCD_SCL_GPIO, LCD_I2C_PORT, LCD_I2C_FREQ_HZ, LCD_I2C_ADDR);
    lcd_init(&lcd);
    lcd_clear(&lcd);
    lcd_set_cursor(0, 0, &lcd);
    lcd_send_string("Water Ctrl Init", &lcd);
    ESP_LOGI(TAG, "Da gui chuoi khoi dong len LCD: Water Ctrl Init");
    if (hcsr04_init(&water_sensor, HCSR04_TRIG_GPIO, HCSR04_ECHO_GPIO) != ESP_OK)
    {
        ESP_LOGE(TAG, "Khoi tao HC-SR04 that bai");
        lcd_clear(&lcd);
        lcd_set_cursor(0, 0, &lcd);
        lcd_send_string("Loi HC-SR04     ", &lcd);
        return;
    }
    if (ph4502c_init(&ph_sensor, ADC_UNIT_1, ADC_CHANNEL_0) != ESP_OK)
    {
        ESP_LOGE(TAG, "Khoi tao cam bien pH that bai");
        lcd_clear(&lcd);
        lcd_set_cursor(0, 0, &lcd);
        lcd_send_string("Loi cam bien pH ", &lcd);
        return;
    }

    control_mode_t mode = MODE_IDLE;
    int distance_fail_count = 0;
    int ph_fail_count = 0;
    float last_valid_ph = 7.0f;

    while (1)
    {
        float distance_cm = 0.0f;
        float ph_value = last_valid_ph;
        system_status_t status = SYSTEM_STATUS_OK;
        const char *alarm = ALARM_OK;

        if (ph4502c_read_ph(&ph_sensor, &ph_value) != ESP_OK)
        {
            ESP_LOGW(TAG, "Khong doc duoc cam bien pH");
            ph_fail_count++;
            ph_value = last_valid_ph;
            status = SYSTEM_STATUS_SENSOR_WARN;
            alarm = "PH_READ_FAIL";
        }
        else if (!ph_value_is_valid(ph_value))
        {
            ESP_LOGW(TAG, "Gia tri pH ngoai mien hop le: %.2f", ph_value);
            ph_fail_count++;
            ph_value = last_valid_ph;
            status = SYSTEM_STATUS_SENSOR_WARN;
            alarm = "PH_OUT_OF_RANGE";
        }
        else
        {
            ph_fail_count = 0;
            last_valid_ph = ph_value;
        }

        if (read_filtered_distance_cm(&distance_cm) != ESP_OK)
        {
            distance_fail_count++;
            ESP_LOGW(TAG, "Khong doc duoc HC-SR04");
            lcd_set_cursor(0, 0, &lcd);
            lcd_send_string("Loi HC-SR04     ", &lcd);
            lcd_set_cursor(1, 0, &lcd);
            lcd_send_string("Kiem tra day    ", &lcd);
            set_pumps(false, false);
            publish_telemetry(0.0f, ph_value, false, false, "SENSOR_FAIL",
                              SYSTEM_STATUS_FAILSAFE, "LEVEL_READ_FAIL");
            vTaskDelay(pdMS_TO_TICKS(MEASURE_INTERVAL_MS));
            continue;
        }
        distance_fail_count = 0;

        float water_level_cm = calculate_water_level_cm(distance_cm);

        bool is_manual = manual_mode;
        bool drain_on = false;
        bool fill_on = false;
        const char *mode_name = NULL;
        const char *lcd_mode_name = NULL;

        if (is_manual)
        {
            mode = MODE_IDLE;
            drain_on = manual_drain_on;
            fill_on = manual_fill_on;
            mode_name = "MANUAL";
            lcd_mode_name = "MAN";
            status = SYSTEM_STATUS_MANUAL;
            if (manual_drain_on && manual_fill_on)
            {
                alarm = "MANUAL_INTERLOCK";
            }
        }
        else
        {
            bool ph_sensor_unstable = ph_fail_count >= 3;
            bool ph_out_of_range = !ph_sensor_unstable &&
                                   (ph_value <= PH_LOW_LIMIT || ph_value > PH_HIGH_LIMIT);

            if (ph_sensor_unstable)
            {
                status = SYSTEM_STATUS_SENSOR_WARN;
                alarm = "PH_SENSOR_UNSTABLE";
            }
            else if (ph_out_of_range)
            {
                status = SYSTEM_STATUS_SENSOR_WARN;
                alarm = "PH_UNSAFE";
            }

            switch (mode)
            {
            case MODE_IDLE:
                if (ph_out_of_range)
                {
                    mode = MODE_DRAINING;
                }
                else if (water_level_cm >= HIGH_LEVEL_CM)
                {
                    mode = MODE_DRAINING;
                }
                else if (water_level_cm <= LOW_LEVEL_CM)
                {
                    mode = MODE_FILLING;
                }
                break;
            case MODE_DRAINING:
                if (!ph_out_of_range && water_level_cm <= LOW_LEVEL_CM)
                {
                    mode = MODE_IDLE;
                }
                else if (!ph_out_of_range && water_level_cm <= (HIGH_LEVEL_CM - HYSTERESIS_CM))
                {
                    mode = MODE_IDLE;
                }
                break;
            case MODE_FILLING:
                if (water_level_cm >= (LOW_LEVEL_CM + HYSTERESIS_CM))
                {
                    mode = MODE_IDLE;
                }
                break;
            default:
                mode = MODE_IDLE;
                break;
            }

            drain_on = mode == MODE_DRAINING;
            fill_on = mode == MODE_FILLING;
            if (ph_out_of_range && water_level_cm <= LOW_LEVEL_CM)
            {
                ESP_LOGW(TAG, "pH unsafe at low water level, drain has priority over fill");
                drain_on = true;
                fill_on = false;
            }
            mode_name = mode_to_string(mode);
            lcd_mode_name = mode_to_lcd_string(mode);
        }

        if (distance_fail_count >= 3 || ph_fail_count >= 5)
        {
            status = SYSTEM_STATUS_FAILSAFE;
            alarm = distance_fail_count >= 3 ? "LEVEL_SENSOR_UNSTABLE" : "PH_FAILSAFE";
            mode_name = "FAILSAFE";
            lcd_mode_name = "SAFE";
            drain_on = false;
            fill_on = false;
        }

        set_pumps(drain_on, fill_on);

        ESP_LOGI(TAG, "Bom xa: %s, Bom cap: %s", drain_on ? "BAT" : "TAT", fill_on ? "BAT" : "TAT");
        ESP_LOGI(TAG, "dist=%.1f cm, level=%.1f cm, pH=%.2f, mode=%s, status=%s, alarm=%s",
                 distance_cm, water_level_cm, ph_value, mode_name, status_to_string(status), alarm);

        char buf[50];
        lcd_set_cursor(0, 0, &lcd);
        snprintf(buf, sizeof(buf), "Level :%4.1fcm     ", water_level_cm);
        lcd_send_string(buf, &lcd);

        lcd_set_cursor(1, 0, &lcd);
        if (is_manual)
        {
            snprintf(buf, sizeof(buf), "MAN D:%s F:%s ",
                     on_off_string(drain_on), on_off_string(fill_on));
        }
        else
        {
            snprintf(buf, sizeof(buf), "pH:%5.2f M:%-5s", ph_value, lcd_mode_name);
        }
        lcd_send_string(buf, &lcd);

        publish_telemetry(water_level_cm, ph_value, drain_on, fill_on,
                          mode_name, status, alarm);

        vTaskDelay(pdMS_TO_TICKS(MEASURE_INTERVAL_MS));
    }
}
