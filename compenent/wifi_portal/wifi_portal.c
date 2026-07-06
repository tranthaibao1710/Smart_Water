#include "wifi_portal.h"

#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include "esp_event.h"
#include "esp_crt_bundle.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "mqtt_client.h"
#include "esp_netif.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"

#define WIFI_NAMESPACE      "wifi_cfg"
#define WIFI_SSID_KEY       "ssid"
#define WIFI_PASS_KEY       "pass"
#define WIFI_AP_SSID        "ESP32-WATER-SETUP"
#define WIFI_AP_PASS        "12345678"
#define WIFI_AP_CHANNEL     1
#define WIFI_AP_MAX_CONN    4
#define WIFI_AUTH_FAIL_LIMIT 3
#define WIFI_RESET_GPIO     GPIO_NUM_0
#define WIFI_RESET_HOLD_MS  5000
#define WIFI_RESET_POLL_MS  100

#define BLYNK_MQTT_URI      "mqtts://blynk.cloud:8883"
#define BLYNK_MQTT_USERNAME "device"

static const char *TAG = "WIFI_PORTAL";
static bool s_wifi_connected = false;
static bool s_blynk_connected = false;
static bool s_blynk_started = false;
static int s_auth_fail_count = 0;
static httpd_handle_t s_config_server = NULL;
static esp_mqtt_client_handle_t s_blynk_client = NULL;
static char s_blynk_token[128] = {0};
static wifi_portal_blynk_downlink_cb_t s_blynk_downlink_cb = NULL;

static char from_hex(char c)
{
    if (c >= '0' && c <= '9')
    {
        return c - '0';
    }
    if (c >= 'A' && c <= 'F')
    {
        return c - 'A' + 10;
    }
    if (c >= 'a' && c <= 'f')
    {
        return c - 'a' + 10;
    }
    return 0;
}

static void url_decode(char *value)
{
    char *src = value;
    char *dst = value;

    while (*src)
    {
        if (*src == '+')
        {
            *dst++ = ' ';
            src++;
        }
        else if (*src == '%' && src[1] && src[2])
        {
            *dst++ = (from_hex(src[1]) << 4) | from_hex(src[2]);
            src += 3;
        }
        else
        {
            *dst++ = *src++;
        }
    }
    *dst = '\0';
}

static bool get_form_value(const char *body, const char *key, char *out, size_t out_size)
{
    char pattern[16];
    snprintf(pattern, sizeof(pattern), "%s=", key);

    const char *start = strstr(body, pattern);
    if (start == NULL)
    {
        return false;
    }

    start += strlen(pattern);
    const char *end = strchr(start, '&');
    size_t len = end ? (size_t)(end - start) : strlen(start);
    if (len >= out_size)
    {
        len = out_size - 1;
    }

    memcpy(out, start, len);
    out[len] = '\0';
    url_decode(out);
    return true;
}

static esp_err_t save_wifi_credentials(const char *ssid, const char *password)
{
    nvs_handle_t nvs;
    esp_err_t ret = nvs_open(WIFI_NAMESPACE, NVS_READWRITE, &nvs);
    if (ret != ESP_OK)
    {
        return ret;
    }

    ret = nvs_set_str(nvs, WIFI_SSID_KEY, ssid);
    if (ret == ESP_OK)
    {
        ret = nvs_set_str(nvs, WIFI_PASS_KEY, password);
    }
    if (ret == ESP_OK)
    {
        ret = nvs_commit(nvs);
    }

    nvs_close(nvs);
    return ret;
}

static bool load_wifi_credentials(char *ssid, size_t ssid_size, char *password, size_t password_size)
{
    nvs_handle_t nvs;
    esp_err_t ret = nvs_open(WIFI_NAMESPACE, NVS_READONLY, &nvs);
    if (ret != ESP_OK)
    {
        return false;
    }

    ret = nvs_get_str(nvs, WIFI_SSID_KEY, ssid, &ssid_size);
    if (ret == ESP_OK)
    {
        ret = nvs_get_str(nvs, WIFI_PASS_KEY, password, &password_size);
    }

    nvs_close(nvs);
    return ret == ESP_OK && ssid[0] != '\0';
}

static esp_err_t clear_wifi_credentials(void)
{
    nvs_handle_t nvs;
    esp_err_t ret = nvs_open(WIFI_NAMESPACE, NVS_READWRITE, &nvs);
    if (ret != ESP_OK)
    {
        return ret;
    }

    ret = nvs_erase_all(nvs);
    if (ret == ESP_OK)
    {
        ret = nvs_commit(nvs);
    }

    nvs_close(nvs);
    return ret;
}

static void wifi_reset_button_task(void *arg)
{
    int held_ms = 0;
    bool reset_started = false;

    gpio_reset_pin(WIFI_RESET_GPIO);
    gpio_set_direction(WIFI_RESET_GPIO, GPIO_MODE_INPUT);
    gpio_set_pull_mode(WIFI_RESET_GPIO, GPIO_PULLUP_ONLY);

    while (1)
    {
        bool pressed = gpio_get_level(WIFI_RESET_GPIO) == 0;

        if (pressed)
        {
            held_ms += WIFI_RESET_POLL_MS;
            if (!reset_started && held_ms >= WIFI_RESET_HOLD_MS)
            {
                reset_started = true;
                ESP_LOGW(TAG, "Giu nut BOOT %d ms, xoa WiFi credentials va restart", WIFI_RESET_HOLD_MS);

                esp_err_t ret = clear_wifi_credentials();
                if (ret != ESP_OK)
                {
                    ESP_LOGE(TAG, "Khong xoa duoc WiFi credentials: %s", esp_err_to_name(ret));
                }

                vTaskDelay(pdMS_TO_TICKS(500));
                esp_restart();
            }
        }
        else
        {
            held_ms = 0;
            reset_started = false;
        }

        vTaskDelay(pdMS_TO_TICKS(WIFI_RESET_POLL_MS));
    }
}

static esp_err_t wifi_page_handler(httpd_req_t *req)
{
    const char *html =
        "<!doctype html><html><head><meta name='viewport' content='width=device-width,initial-scale=1'>"
        "<title>ESP32 WiFi</title><style>"
        "body{font-family:Arial,sans-serif;margin:24px;background:#f5f7f8;color:#1d252c}"
        "form{max-width:360px;background:white;padding:20px;border:1px solid #d8dee4;border-radius:8px}"
        "label{display:block;margin-top:12px;font-weight:600}input{width:100%;box-sizing:border-box;padding:10px;margin-top:6px}"
        "button{margin-top:16px;width:100%;padding:11px;background:#0f766e;color:white;border:0;border-radius:6px;font-weight:700}"
        "</style></head><body><h2>Water Controller WiFi</h2>"
        "<form method='post' action='/save'>"
        "<label>WiFi SSID</label><input name='ssid' maxlength='31' required>"
        "<label>Password</label><input name='pass' type='password' maxlength='63'>"
        "<button type='submit'>Save and connect</button></form></body></html>";

    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, html, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t wifi_save_handler(httpd_req_t *req)
{
    char body[160] = {0};
    char ssid[32] = {0};
    char password[64] = {0};
    int received = 0;

    while (received < req->content_len && received < (int)sizeof(body) - 1)
    {
        int ret = httpd_req_recv(req, body + received, sizeof(body) - 1 - received);
        if (ret <= 0)
        {
            return ESP_FAIL;
        }
        received += ret;
    }
    body[received] = '\0';

    if (!get_form_value(body, "ssid", ssid, sizeof(ssid)) ||
        !get_form_value(body, "pass", password, sizeof(password)) ||
        ssid[0] == '\0')
    {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing SSID");
        return ESP_OK;
    }

    esp_err_t ret = save_wifi_credentials(ssid, password);
    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "Khong luu duoc WiFi credentials: %s", esp_err_to_name(ret));
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Cannot save WiFi");
        return ESP_OK;
    }

    httpd_resp_sendstr(req, "Saved. ESP32 will restart and connect to your WiFi.");
    ESP_LOGI(TAG, "Da luu WiFi SSID: %s", ssid);
    vTaskDelay(pdMS_TO_TICKS(1000));
    esp_restart();
    return ESP_OK;
}

static void start_config_web_server(void)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();

    if (s_config_server != NULL)
    {
        return;
    }

    if (httpd_start(&s_config_server, &config) != ESP_OK)
    {
        ESP_LOGE(TAG, "Khong start duoc web server cau hinh WiFi");
        return;
    }

    httpd_uri_t root_uri = {
        .uri = "/",
        .method = HTTP_GET,
        .handler = wifi_page_handler,
    };
    httpd_uri_t save_uri = {
        .uri = "/save",
        .method = HTTP_POST,
        .handler = wifi_save_handler,
    };

    httpd_register_uri_handler(s_config_server, &root_uri);
    httpd_register_uri_handler(s_config_server, &save_uri);
}

static void start_blynk_client_if_ready(void)
{
    if (s_wifi_connected && s_blynk_client != NULL && !s_blynk_started)
    {
        esp_err_t ret = esp_mqtt_client_start(s_blynk_client);
        if (ret == ESP_OK)
        {
            s_blynk_started = true;
        }
        else
        {
            ESP_LOGE(TAG, "Khong start duoc Blynk MQTT: %s", esp_err_to_name(ret));
        }
    }
}

static const char *wifi_disconnect_reason_to_str(uint8_t reason)
{
    switch (reason)
    {
    case WIFI_REASON_ASSOC_LEAVE:
        return "station left AP";
    case WIFI_REASON_BEACON_TIMEOUT:
        return "beacon timeout";
    case WIFI_REASON_NO_AP_FOUND:
        return "AP not found";
    case WIFI_REASON_AUTH_FAIL:
        return "auth failed";
    case WIFI_REASON_ASSOC_FAIL:
        return "association failed";
    case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
        return "no AP with compatible security";
    case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD:
        return "AP auth mode not accepted";
    case WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD:
        return "AP RSSI too weak";
    default:
        return "unknown";
    }
}

static void wifi_event_handler(void *arg, esp_event_base_t event_base, int32_t event_id, void *event_data)
{
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START)
    {
        esp_wifi_connect();
    }
    else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED)
    {
        wifi_event_sta_disconnected_t *event = (wifi_event_sta_disconnected_t *)event_data;
        s_wifi_connected = false;
        s_blynk_connected = false;
        ESP_LOGW(TAG, "WiFi mat ket noi, reason=%u (%s), dang thu ket noi lai",
                 event->reason, wifi_disconnect_reason_to_str(event->reason));

        if (event->reason == WIFI_REASON_AUTH_FAIL)
        {
            s_auth_fail_count++;
            if (s_auth_fail_count >= WIFI_AUTH_FAIL_LIMIT)
            {
                ESP_LOGW(TAG, "Sai mat khau WiFi %d lan, xoa cau hinh va mo lai portal", s_auth_fail_count);
                esp_err_t ret = clear_wifi_credentials();
                if (ret != ESP_OK)
                {
                    ESP_LOGE(TAG, "Khong xoa duoc WiFi credentials: %s", esp_err_to_name(ret));
                }
                vTaskDelay(pdMS_TO_TICKS(1000));
                esp_restart();
            }
        }
        else
        {
            s_auth_fail_count = 0;
        }

        esp_wifi_connect();
    }
    else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP)
    {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
        s_wifi_connected = true;
        s_auth_fail_count = 0;
        ESP_LOGI(TAG, "Da ket noi WiFi, IP: " IPSTR, IP2STR(&event->ip_info.ip));
        start_blynk_client_if_ready();
    }
}

static void blynk_mqtt_event_handler(void *handler_args, esp_event_base_t base, int32_t event_id, void *event_data)
{
    esp_mqtt_event_handle_t event = event_data;

    switch ((esp_mqtt_event_id_t)event_id)
    {
    case MQTT_EVENT_CONNECTED:
        s_blynk_connected = true;
        ESP_LOGI(TAG, "Blynk MQTT connected");
        esp_mqtt_client_subscribe(s_blynk_client, "downlink/#", 1);
        break;
    case MQTT_EVENT_DISCONNECTED:
        s_blynk_connected = false;
        ESP_LOGW(TAG, "Blynk MQTT disconnected");
        break;
    case MQTT_EVENT_DATA:
        ESP_LOGI(TAG, "Blynk downlink topic=%.*s data=%.*s",
                 event->topic_len, event->topic, event->data_len, event->data);
        if (s_blynk_downlink_cb != NULL)
        {
            char topic[96] = {0};
            char value[32] = {0};
            const char *datastream = NULL;

            size_t topic_len = event->topic_len < (int)sizeof(topic) - 1 ? event->topic_len : sizeof(topic) - 1;
            size_t value_len = event->data_len < (int)sizeof(value) - 1 ? event->data_len : sizeof(value) - 1;

            memcpy(topic, event->topic, topic_len);
            memcpy(value, event->data, value_len);

            if (strncmp(topic, "downlink/ds/", strlen("downlink/ds/")) == 0)
            {
                datastream = topic + strlen("downlink/ds/");
            }
            else if (strncmp(topic, "downlink/", strlen("downlink/")) == 0)
            {
                datastream = topic + strlen("downlink/");
            }

            if (datastream != NULL && datastream[0] != '\0')
            {
                s_blynk_downlink_cb(datastream, value);
            }
        }
        break;
    case MQTT_EVENT_ERROR:
        s_blynk_connected = false;
        ESP_LOGE(TAG, "Blynk MQTT error");
        break;
    default:
        break;
    }
}

static void start_wifi_sta(const char *ssid, const char *password)
{
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event_handler, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event_handler, NULL));

    wifi_config_t wifi_config = {0};
    strlcpy((char *)wifi_config.sta.ssid, ssid, sizeof(wifi_config.sta.ssid));
    strlcpy((char *)wifi_config.sta.password, password, sizeof(wifi_config.sta.password));

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config));
    ESP_ERROR_CHECK(esp_wifi_start());
    start_config_web_server();
}

static void start_wifi_config_portal(void)
{
    esp_netif_create_default_wifi_ap();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    wifi_config_t ap_config = {
        .ap = {
            .ssid = WIFI_AP_SSID,
            .ssid_len = strlen(WIFI_AP_SSID),
            .channel = WIFI_AP_CHANNEL,
            .password = WIFI_AP_PASS,
            .max_connection = WIFI_AP_MAX_CONN,
            .authmode = WIFI_AUTH_WPA_WPA2_PSK,
        },
    };

    if (strlen(WIFI_AP_PASS) == 0)
    {
        ap_config.ap.authmode = WIFI_AUTH_OPEN;
    }

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap_config));
    ESP_ERROR_CHECK(esp_wifi_start());

    ESP_LOGI(TAG, "Chua co WiFi. Ket noi AP '%s' mat khau '%s', mo http://192.168.4.1",
             WIFI_AP_SSID, WIFI_AP_PASS);
    start_config_web_server();
}

static void init_nvs(void)
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND)
    {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);
}

void wifi_portal_start(void)
{
    char ssid[32] = {0};
    char password[64] = {0};

    init_nvs();
    xTaskCreate(wifi_reset_button_task, "wifi_reset_btn", 2048, NULL, 5, NULL);

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    if (load_wifi_credentials(ssid, sizeof(ssid), password, sizeof(password)))
    {
        ESP_LOGI(TAG, "Dang ket noi WiFi SSID: %s", ssid);
        start_wifi_sta(ssid, password);
    }
    else
    {
        start_wifi_config_portal();
    }
}

bool wifi_portal_is_connected(void)
{
    return s_wifi_connected;
}

void wifi_portal_blynk_start(const char *device_token)
{
    if (device_token == NULL || device_token[0] == '\0')
    {
        ESP_LOGW(TAG, "Blynk token rong, bo qua MQTT");
        return;
    }

    strlcpy(s_blynk_token, device_token, sizeof(s_blynk_token));

    esp_mqtt_client_config_t mqtt_cfg = {
        .broker = {
            .address.uri = BLYNK_MQTT_URI,
            .verification.crt_bundle_attach = esp_crt_bundle_attach,
        },
        .credentials = {
            .username = BLYNK_MQTT_USERNAME,
            .authentication.password = s_blynk_token,
        },
        .session = {
            .keepalive = 45,
        },
    };

    s_blynk_client = esp_mqtt_client_init(&mqtt_cfg);
    if (s_blynk_client == NULL)
    {
        ESP_LOGE(TAG, "Khong tao duoc Blynk MQTT client");
        return;
    }

    esp_mqtt_client_register_event(s_blynk_client, ESP_EVENT_ANY_ID, blynk_mqtt_event_handler, NULL);

    start_blynk_client_if_ready();
}

bool wifi_portal_blynk_is_connected(void)
{
    return s_blynk_connected;
}

void wifi_portal_blynk_publish(const char *datastream, const char *value)
{
    char topic[96];

    if (!s_blynk_connected || s_blynk_client == NULL || datastream == NULL || value == NULL)
    {
        return;
    }

    snprintf(topic, sizeof(topic), "ds/%s", datastream);
    esp_mqtt_client_publish(s_blynk_client, topic, value, 0, 1, 0);
}

void wifi_portal_blynk_set_downlink_handler(wifi_portal_blynk_downlink_cb_t callback)
{
    s_blynk_downlink_cb = callback;
}
