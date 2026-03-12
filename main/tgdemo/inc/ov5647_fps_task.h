#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Start a FreeRTOS task that captures OV5647 frames and logs FPS every 5 seconds.
 *
 * Notes:
 * - Uses esp_video + V4L2 device (MIPI-CSI) to DQBUF/QBUF frames continuously.
 * - Intended for bring-up/debug; do not run concurrently with other camera streaming code.
 */
esp_err_t ov5647_fps_task_start(void);

#ifdef __cplusplus
}
#endif
