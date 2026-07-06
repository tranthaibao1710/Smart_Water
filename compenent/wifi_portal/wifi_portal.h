#ifndef WIFI_PORTAL_H
#define WIFI_PORTAL_H

#include <stdbool.h>

typedef void (*wifi_portal_blynk_downlink_cb_t)(const char *datastream, const char *value);

void wifi_portal_start(void);
bool wifi_portal_is_connected(void);
void wifi_portal_blynk_start(const char *device_token);
bool wifi_portal_blynk_is_connected(void);
void wifi_portal_blynk_publish(const char *datastream, const char *value);
void wifi_portal_blynk_set_downlink_handler(wifi_portal_blynk_downlink_cb_t callback);

#endif // WIFI_PORTAL_H
