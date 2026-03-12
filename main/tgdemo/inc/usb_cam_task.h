#pragma once

#include "esp_err.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Start a USB camera capture task.
 *
 * The task will:
 * - Initialize USB host and ESP video subsystem
 * - Scan for USB UVC camera devices (supports USB 3.0 and USB 2.0)
 * - Stream frames in YUYV or MJPEG format
 * - Print FPS and bandwidth statistics
 * - Automatically handle device reconnection
 *
 * @return ESP_OK on success, ESP_FAIL on failure
 */
esp_err_t usb_cam_task_start(void);

/**
 * @brief Get current USB camera FPS
 *
 * @return Current frames per second (0.0 if not streaming)
 */
float get_usb_camera_fps(void);

/**
 * @brief Check if USB camera is currently running
 *
 * @return true if camera is streaming, false otherwise
 */
bool is_usb_camera_running(void);

#ifdef __cplusplus
}
#endif
