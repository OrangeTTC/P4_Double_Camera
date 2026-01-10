/*
 * ESP32-P4 Web Camera Server Header
 * Author: Orange
 * Date: 2025-12-31
 */

#ifndef WEB_SERVER_H
#define WEB_SERVER_H

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize mDNS service
 * 
 * @return esp_err_t ESP_OK on success
 */
esp_err_t init_mdns_service(void);

/**
 * @brief Start web camera server
 * 
 * This will start HTTP servers on multiple ports:
 * - Port 80: Main web interface and API
 * - Port 81+: Camera streaming endpoints
 * 
 * @return esp_err_t ESP_OK on success
 */
esp_err_t start_web_camera_server(void);

#ifdef __cplusplus
}
#endif

#endif /* WEB_SERVER_H */
