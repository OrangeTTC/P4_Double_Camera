#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Start a FreeRTOS task that captures OV5647 frames and encodes them with ESP32-P4 HW H.264 encoder.
 */
esp_err_t ov5647_h264_task_start(void);

#ifdef __cplusplus
}
#endif
