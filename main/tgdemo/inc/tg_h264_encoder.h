#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    TG_SRC_UVC  = 0,
    TG_SRC_MIPI = 1,
} tg_video_src_t;

typedef enum {
    TG_IN_FMT_YUY2 = 0,
    TG_IN_FMT_O_UYY_E_VYY = 1,
} tg_h264_in_fmt_t;

/**
 * @brief Submit one raw frame for HW H264 encoding.
 *
 * This function copies input into an internal aligned buffer and enqueues it.
 * If internal buffers are busy, the frame is dropped (returns ESP_ERR_TIMEOUT).
 */
esp_err_t tg_h264_encoder_submit(tg_video_src_t src,
                                tg_h264_in_fmt_t in_fmt,
                                const uint8_t *data,
                                size_t data_len,
                                uint16_t w,
                                uint16_t h,
                                uint32_t ts_ms);

/**
 * @brief Set the shared encoder target capture resolution.
 *
 * Should be called once during startup (e.g. after probing MIPI capture format).
 * The encoder will use 16-aligned encode dimensions internally; if capture height
 * is not 16-aligned, it will be padded.
 */
void tg_h264_encoder_set_target(uint16_t cap_w, uint16_t cap_h);

/**
 * @brief Get the current shared target sizes.
 *
 * cap_w/cap_h: expected capture frame size.
 * enc_w/enc_h: internal encode size (16-aligned).
 */
void tg_h264_encoder_get_target(uint16_t *cap_w, uint16_t *cap_h, uint16_t *enc_w, uint16_t *enc_h);

/**
 * @brief Wait until tg_h264_encoder_set_target() is called.
 *
 * Returns true if target is ready, false on timeout.
 */
bool tg_h264_encoder_wait_target(uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif
