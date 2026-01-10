/*
 * ESP32-P4 Camera Task Header
 * - MIPI CSI Camera Streaming with FPS monitoring
 * - Based on esp-video capture_stream example
 * Author: Orange
 * Date: 2025-12-30
 */

#ifndef CAMERA_TASK_H
#define CAMERA_TASK_H

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Start camera capture task
 * 
 * @return esp_err_t ESP_OK on success
 */
esp_err_t start_camera_task(void);

/**
 * @brief Stop camera capture task
 * 
 * @return esp_err_t ESP_OK on success
 */
esp_err_t stop_camera_task(void);

/**
 * @brief Get current camera FPS
 * 
 * @return float Current frames per second
 */
float get_camera_fps(void);

#ifdef __cplusplus
}
#endif

#endif /* CAMERA_TASK_H */
