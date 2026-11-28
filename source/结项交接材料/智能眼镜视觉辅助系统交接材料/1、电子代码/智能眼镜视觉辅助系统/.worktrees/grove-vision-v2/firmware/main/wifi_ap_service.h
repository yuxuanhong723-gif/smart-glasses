#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SMART_GLASSES_AP_SSID "SmartGlasses-CAM"
#define SMART_GLASSES_AP_PASSWORD "12345678"

esp_err_t wifi_ap_service_start(void);
const char *wifi_ap_service_ip(void);

#ifdef __cplusplus
}
#endif
