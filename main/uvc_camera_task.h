/*
 * ESP32-P4 USB Camera Task Header
 * - USB UVC Camera Streaming with FPS monitoring
 * Author: Orange
 * Date: 2025-12-30
 */

#ifndef UVC_CAMERA_TASK_H
#define UVC_CAMERA_TASK_H

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Start USB camera capture task
 * 
 * @return esp_err_t ESP_OK on success
 */
esp_err_t start_uvc_camera_task(void);

/**
 * @brief Stop USB camera capture task
 * 
 * @return esp_err_t ESP_OK on success
 */
esp_err_t stop_uvc_camera_task(void);

/**
 * @brief Get current USB camera FPS
 * 
 * @return float Current frames per second
 */
float get_uvc_camera_fps(void);

#ifdef __cplusplus
}
#endif

#endif /* UVC_CAMERA_TASK_H */
