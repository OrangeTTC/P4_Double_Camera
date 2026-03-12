#include "tg_h264_encoder.h"

#include "sdkconfig.h"

#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"

#include "esp_log.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"

#include "TgCloudApi.h"

#include "esp_h264_types.h"
#include "esp_h264_enc_single.h"
#include "esp_h264_enc_single_hw.h"
#include "esp_h264_alloc.h"

#define CACHE_LINE_ALIGN_BYTES 128

// HW H264 encoder parameters (match ov5647_h264_task.c)
#define H264_GOP       30
#define H264_FPS       30
#define H264_BITRATE   1500000
#define H264_MIN_QP    25
#define H264_MAX_QP    26

// Task config
#define ENC_TASK_STACK (8 * 1024)
#define ENC_TASK_PRIO  6

#if (portNUM_PROCESSORS > 1)
// Put encoder on core 0 (lower prio than UVC driver task) to keep OV capture on core 1.
#define ENC_TASK_CORE_ID 0
#else
#define ENC_TASK_CORE_ID tskNO_AFFINITY
#endif

// TgCloud mapping requested: channel=0, stream differs by source
#define TG_CH 0
#define TG_STREAM_UVC  0
#define TG_STREAM_MIPI 1

// IMPORTANT:
// - The HW encoder cannot be used concurrently.
// - Frequent re-create between different resolutions can fail (reference-frame OOM).
// We therefore force a single fixed *encode* resolution.
static inline uint16_t align16(uint16_t v)
{
    return (uint16_t)((v + 15u) & (uint16_t)~15u);
}

typedef struct {
    QueueHandle_t free_q;
    uint8_t *buf[2];
    uint32_t cap;
    uint32_t cap_aligned;
} buf_pool_t;

typedef struct {
    tg_video_src_t src;
    tg_h264_in_fmt_t fmt;
    uint8_t idx;
    uint16_t w;
    uint16_t h;
    uint32_t ts_ms;
} enc_msg_t;

static const char *TAG = "tg_h264_enc";

static QueueHandle_t s_enc_q;
static TaskHandle_t s_enc_task;
static SemaphoreHandle_t s_target_sem;

static uint16_t s_cap_w = 320;
static uint16_t s_cap_h = 240;
static uint16_t s_enc_w_fixed = 320;
static uint16_t s_enc_h_fixed = 240;
static bool s_target_set;
static bool s_target_locked;

static buf_pool_t s_pool_yuy2;      // for TG_IN_FMT_YUY2 (UVC)
static buf_pool_t s_pool_ouyy_evyy; // for TG_IN_FMT_O_UYY_E_VYY (MIPI)

static esp_h264_enc_handle_t s_enc;
static uint16_t s_enc_w;
static uint16_t s_enc_h;

static uint8_t *s_conv_buf;
static uint32_t s_conv_cap;
static uint32_t s_conv_cap_aligned;

static uint8_t *s_out_buf;
static uint32_t s_out_cap;
static uint32_t s_out_cap_aligned;

static uint8_t *s_repack_buf;
static uint32_t s_repack_cap;

static inline bool has_start_code_4b(const uint8_t *p, size_t len)
{
    return (p && len >= 4 && p[0] == 0x00 && p[1] == 0x00 && p[2] == 0x00 && p[3] == 0x01);
}

static inline bool has_start_code_3b(const uint8_t *p, size_t len)
{
    return (p && len >= 3 && p[0] == 0x00 && p[1] == 0x00 && p[2] == 0x01);
}

static void pool_free(buf_pool_t *p)
{
    if (!p) {
        return;
    }
    if (p->buf[0]) {
        esp_h264_free(p->buf[0]);
        p->buf[0] = NULL;
    }
    if (p->buf[1]) {
        esp_h264_free(p->buf[1]);
        p->buf[1] = NULL;
    }
    p->cap = 0;
    p->cap_aligned = 0;
    if (p->free_q) {
        vQueueDelete(p->free_q);
        p->free_q = NULL;
    }
}

static esp_err_t pool_ensure(buf_pool_t *p, uint32_t need)
{
    if (!p || need == 0) {
        return ESP_ERR_INVALID_ARG;
    }
    if (p->cap >= need && p->buf[0] && p->buf[1] && p->free_q) {
        return ESP_OK;
    }

    pool_free(p);

    uint32_t aligned0 = 0;
    uint32_t aligned1 = 0;
    p->buf[0] = (uint8_t *)esp_h264_aligned_calloc(CACHE_LINE_ALIGN_BYTES, 1, need, &aligned0, ESP_H264_MEM_SPIRAM);
    p->buf[1] = (uint8_t *)esp_h264_aligned_calloc(CACHE_LINE_ALIGN_BYTES, 1, need, &aligned1, ESP_H264_MEM_SPIRAM);
    if (!p->buf[0] || !p->buf[1]) {
        pool_free(p);
        return ESP_ERR_NO_MEM;
    }

    p->cap = need;
    p->cap_aligned = (aligned0 > aligned1) ? aligned0 : aligned1;

    p->free_q = xQueueCreate(2, sizeof(uint8_t));
    if (!p->free_q) {
        pool_free(p);
        return ESP_ERR_NO_MEM;
    }

    uint8_t idx0 = 0;
    uint8_t idx1 = 1;
    (void)xQueueSend(p->free_q, &idx0, 0);
    (void)xQueueSend(p->free_q, &idx1, 0);
    return ESP_OK;
}

static void encoder_free_all(void)
{
    if (s_enc) {
        (void)esp_h264_enc_close(s_enc);
        (void)esp_h264_enc_del(s_enc);
        s_enc = NULL;
    }
    s_enc_w = 0;
    s_enc_h = 0;

    if (s_conv_buf) {
        esp_h264_free(s_conv_buf);
        s_conv_buf = NULL;
    }
    s_conv_cap = 0;
    s_conv_cap_aligned = 0;

    if (s_out_buf) {
        esp_h264_free(s_out_buf);
        s_out_buf = NULL;
    }
    s_out_cap = 0;
    s_out_cap_aligned = 0;

    if (s_repack_buf) {
        heap_caps_free(s_repack_buf);
        s_repack_buf = NULL;
    }
    s_repack_cap = 0;
}

void tg_h264_encoder_set_target(uint16_t cap_w, uint16_t cap_h)
{
    if (cap_w == 0 || cap_h == 0) {
        return;
    }

    // Once we started encoding, do not allow changing target to avoid encoder re-create churn.
    if (s_target_locked) {
        return;
    }

    s_cap_w = cap_w;
    s_cap_h = cap_h;
    s_enc_w_fixed = align16(cap_w);
    s_enc_h_fixed = align16(cap_h);
    s_target_set = true;

    if (!s_target_sem) {
        s_target_sem = xSemaphoreCreateBinary();
    }
    if (s_target_sem) {
        (void)xSemaphoreGive(s_target_sem);
    }

    ESP_LOGI(TAG, "target set: cap=%ux%u enc=%ux%u", (unsigned)s_cap_w, (unsigned)s_cap_h, (unsigned)s_enc_w_fixed, (unsigned)s_enc_h_fixed);
}

void tg_h264_encoder_get_target(uint16_t *cap_w, uint16_t *cap_h, uint16_t *enc_w, uint16_t *enc_h)
{
    if (cap_w) {
        *cap_w = s_cap_w;
    }
    if (cap_h) {
        *cap_h = s_cap_h;
    }
    if (enc_w) {
        *enc_w = s_enc_w_fixed;
    }
    if (enc_h) {
        *enc_h = s_enc_h_fixed;
    }
}

bool tg_h264_encoder_wait_target(uint32_t timeout_ms)
{
    if (s_target_set) {
        return true;
    }
    if (!s_target_sem) {
        s_target_sem = xSemaphoreCreateBinary();
        if (!s_target_sem) {
            return false;
        }
    }
    return xSemaphoreTake(s_target_sem, pdMS_TO_TICKS(timeout_ms)) == pdTRUE;
}

static esp_err_t encoder_ensure(uint16_t w, uint16_t h)
{
    if (w == 0 || h == 0) {
        return ESP_ERR_INVALID_ARG;
    }
    if ((w % 16) || (h % 16)) {
        ESP_LOGE(TAG, "HW encoder requires w/h multiple of 16 (got %ux%u)", (unsigned)w, (unsigned)h);
        return ESP_ERR_INVALID_ARG;
    }
    if (s_enc && s_enc_w == w && s_enc_h == h && s_out_buf) {
        return ESP_OK;
    }

    encoder_free_all();

    // Input size for O_UYY_E_VYY is 1.5 bpp
    const uint32_t in_need = (uint32_t)((uint64_t)w * (uint64_t)h * 3ULL / 2ULL);

    // Conversion buffer (for YUY2 input)
    s_conv_buf = (uint8_t *)esp_h264_aligned_calloc(CACHE_LINE_ALIGN_BYTES, 1, in_need, &s_conv_cap_aligned, ESP_H264_MEM_SPIRAM);
    if (!s_conv_buf) {
        ESP_LOGE(TAG, "no memory for conv buf (%u)", (unsigned)in_need);
        encoder_free_all();
        return ESP_ERR_NO_MEM;
    }
    s_conv_cap = in_need;

    // Output buffer (compressed bitstream) - start with in_need (enough for small res)
    s_out_buf = (uint8_t *)esp_h264_aligned_calloc(CACHE_LINE_ALIGN_BYTES, 1, in_need, &s_out_cap_aligned, ESP_H264_MEM_SPIRAM);
    if (!s_out_buf) {
        ESP_LOGE(TAG, "no memory for out buf (%u)", (unsigned)in_need);
        encoder_free_all();
        return ESP_ERR_NO_MEM;
    }
    s_out_cap = in_need;

    const esp_h264_enc_cfg_hw_t enc_cfg = {
        .pic_type = ESP_H264_RAW_FMT_O_UYY_E_VYY,
        .gop = H264_GOP,
        .fps = H264_FPS,
        .res = {
            .width = w,
            .height = h,
        },
        .rc = {
            .bitrate = H264_BITRATE,
            .qp_min = H264_MIN_QP,
            .qp_max = H264_MAX_QP,
        },
    };

    esp_h264_err_t hret = esp_h264_enc_hw_new(&enc_cfg, &s_enc);
    if (hret != ESP_H264_ERR_OK || !s_enc) {
        ESP_LOGE(TAG, "esp_h264_enc_hw_new failed: %d", (int)hret);
        encoder_free_all();
        return ESP_FAIL;
    }

    hret = esp_h264_enc_open(s_enc);
    if (hret != ESP_H264_ERR_OK) {
        ESP_LOGE(TAG, "esp_h264_enc_open failed: %d", (int)hret);
        encoder_free_all();
        return ESP_FAIL;
    }

    s_enc_w = w;
    s_enc_h = h;
    ESP_LOGI(TAG, "HW H264 encoder ready: %ux%u", (unsigned)w, (unsigned)h);
    return ESP_OK;
}

// Convert YUY2 (Y0 U0 Y1 V0 ...) to ESP_H264_RAW_FMT_O_UYY_E_VYY and optionally pad
static void yuy2_to_ouyy_evyy_pad(const uint8_t *src, uint8_t *dst, uint16_t w, uint16_t src_h, uint16_t dst_h)
{
    const uint32_t src_stride = (uint32_t)w * 2U;
    const uint32_t dst_stride = (uint32_t)w * 3U / 2U;

    const uint16_t conv_h = (src_h < dst_h) ? src_h : dst_h;

    for (uint16_t y = 0; y + 1 < conv_h; y = (uint16_t)(y + 2)) {
        const uint8_t *s0 = src + (uint32_t)y * src_stride;
        const uint8_t *s1 = src + (uint32_t)(y + 1) * src_stride;
        uint8_t *d0 = dst + (uint32_t)y * dst_stride;
        uint8_t *d1 = dst + (uint32_t)(y + 1) * dst_stride;

        for (uint16_t x = 0; x + 1 < w; x = (uint16_t)(x + 2)) {
            const uint32_t i = (uint32_t)x * 2U;
            uint8_t y00 = s0[i + 0];
            uint8_t u0  = s0[i + 1];
            uint8_t y01 = s0[i + 2];
            uint8_t v0  = s0[i + 3];

            uint8_t y10 = s1[i + 0];
            uint8_t u1  = s1[i + 1];
            uint8_t y11 = s1[i + 2];
            uint8_t v1  = s1[i + 3];

            uint8_t u = (uint8_t)(((uint16_t)u0 + (uint16_t)u1 + 1U) >> 1);
            uint8_t v = (uint8_t)(((uint16_t)v0 + (uint16_t)v1 + 1U) >> 1);

            *d0++ = u;
            *d0++ = y00;
            *d0++ = y01;

            *d1++ = v;
            *d1++ = y10;
            *d1++ = y11;
        }
    }

    if (dst_h > conv_h) {
        uint8_t *pad = dst + (uint32_t)conv_h * dst_stride;
        memset(pad, 0, (uint32_t)(dst_h - conv_h) * dst_stride);
    }
}

static void ouyy_evyy_pad_copy(const uint8_t *src, uint8_t *dst, uint16_t w, uint16_t src_h, uint16_t dst_h)
{
    const uint32_t stride = (uint32_t)w * 3U / 2U;
    const uint16_t copy_h = (src_h < dst_h) ? src_h : dst_h;
    memcpy(dst, src, (uint32_t)copy_h * stride);
    if (dst_h > copy_h) {
        memset(dst + (uint32_t)copy_h * stride, 0, (uint32_t)(dst_h - copy_h) * stride);
    }
}

static int src_to_stream(tg_video_src_t src)
{
    return (src == TG_SRC_MIPI) ? TG_STREAM_MIPI : TG_STREAM_UVC;
}

static void encoder_task(void *arg)
{
    (void)arg;
    ESP_LOGI(TAG, "task start (core=%d)", (int)xPortGetCoreID());

    enc_msg_t msg;
    while (1) {
        if (!s_enc_q) {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        if (xQueueReceive(s_enc_q, &msg, portMAX_DELAY) != pdTRUE) {
            continue;
        }

        buf_pool_t *pool = NULL;
        if (msg.fmt == TG_IN_FMT_YUY2) {
            pool = &s_pool_yuy2;
        } else {
            pool = &s_pool_ouyy_evyy;
        }

        if (!pool->buf[msg.idx]) {
            continue;
        }

        // Always keep encoder at fixed resolution to avoid re-create churn.
        if (encoder_ensure(s_enc_w_fixed, s_enc_h_fixed) != ESP_OK) {
            // return buffer index
            if (pool->free_q) {
                (void)xQueueSend(pool->free_q, &msg.idx, 0);
            }
            continue;
        }

        s_target_locked = true;

        const uint8_t *in_ptr = pool->buf[msg.idx];
        uint32_t in_len_aligned = pool->cap_aligned;

        if (msg.fmt == TG_IN_FMT_YUY2) {
            // Convert into s_conv_buf
            if (s_conv_buf && s_conv_cap > 0) {
                yuy2_to_ouyy_evyy_pad(in_ptr, s_conv_buf, s_enc_w_fixed, msg.h, s_enc_h_fixed);
                in_ptr = s_conv_buf;
                in_len_aligned = s_conv_cap_aligned;
            }
        } else {
            // If capture is 800x600, pad to 800x608 before encode.
            if (msg.h != s_enc_h_fixed && s_conv_buf && s_conv_cap > 0) {
                ouyy_evyy_pad_copy(in_ptr, s_conv_buf, s_enc_w_fixed, msg.h, s_enc_h_fixed);
                in_ptr = s_conv_buf;
                in_len_aligned = s_conv_cap_aligned;
            }
        }

        esp_h264_enc_in_frame_t in_frame = {
            .raw_data = {
                .buffer = (uint8_t *)in_ptr,
                .len = in_len_aligned,
            },
            .pts = msg.ts_ms,
        };

        esp_h264_enc_out_frame_t out_frame = {
            .raw_data = {
                .buffer = s_out_buf,
                .len = s_out_cap_aligned,
            },
        };

        esp_h264_err_t hret = esp_h264_enc_process(s_enc, &in_frame, &out_frame);

        // return buffer index ASAP
        if (pool->free_q) {
            (void)xQueueSend(pool->free_q, &msg.idx, 0);
        }

        if (hret != ESP_H264_ERR_OK || out_frame.length == 0) {
            continue;
        }

        const uint8_t *send_ptr = s_out_buf;
        uint32_t send_len = out_frame.length;

        if (!has_start_code_4b(send_ptr, send_len)) {
            const uint8_t sc4[4] = {0x00, 0x00, 0x00, 0x01};
            uint32_t payload_off = has_start_code_3b(send_ptr, send_len) ? 3 : 0;
            const uint32_t need = 4 + (send_len - payload_off);

            if (!s_repack_buf || s_repack_cap < need) {
                if (s_repack_buf) {
                    heap_caps_free(s_repack_buf);
                    s_repack_buf = NULL;
                    s_repack_cap = 0;
                }
                s_repack_buf = (uint8_t *)heap_caps_malloc(need, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
                if (s_repack_buf) {
                    s_repack_cap = need;
                }
            }

            if (s_repack_buf) {
                memcpy(s_repack_buf, sc4, sizeof(sc4));
                memcpy(s_repack_buf + 4, send_ptr + payload_off, send_len - payload_off);
                send_ptr = s_repack_buf;
                send_len = need;
            }
        }

        int sret = TciSendFrameEx(TG_CH, src_to_stream(msg.src), TCMEDIA_VIDEO_H264, send_ptr, (int)send_len, msg.ts_ms, 0);
        if (sret < 0) {
            ESP_LOGW(TAG, "TciSendFrameEx(H264) failed: %d", sret);
        }
    }
}

static void start_task_if_needed(void)
{
    if (!s_enc_q) {
        s_enc_q = xQueueCreate(4, sizeof(enc_msg_t));
        if (!s_enc_q) {
            ESP_LOGE(TAG, "failed to create enc queue");
            return;
        }
    }

    if (!s_enc_task) {
#if (portNUM_PROCESSORS > 1)
        BaseType_t ok = xTaskCreatePinnedToCore(encoder_task, "tg_h264", ENC_TASK_STACK, NULL, ENC_TASK_PRIO, &s_enc_task, ENC_TASK_CORE_ID);
#else
        BaseType_t ok = xTaskCreate(encoder_task, "tg_h264", ENC_TASK_STACK, NULL, ENC_TASK_PRIO, &s_enc_task);
#endif
        if (ok != pdPASS) {
            ESP_LOGE(TAG, "failed to create encoder task");
            s_enc_task = NULL;
        }
    }
}

esp_err_t tg_h264_encoder_submit(tg_video_src_t src,
                                tg_h264_in_fmt_t in_fmt,
                                const uint8_t *data,
                                size_t data_len,
                                uint16_t w,
                                uint16_t h,
                                uint32_t ts_ms)
{
    if (!data || data_len == 0 || w == 0 || h == 0) {
        return ESP_ERR_INVALID_ARG;
    }

    if (w != s_cap_w) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!(h == s_cap_h || h == s_enc_h_fixed)) {
        return ESP_ERR_INVALID_ARG;
    }

    start_task_if_needed();
    if (!s_enc_q) {
        return ESP_FAIL;
    }

    uint32_t need = 0;
    buf_pool_t *pool = NULL;

    if (in_fmt == TG_IN_FMT_YUY2) {
        // UVC YUY2 is packed, no stride expected
        need = (uint32_t)((uint32_t)w * (uint32_t)h * 2U);
        pool = &s_pool_yuy2;
    } else {
        // For esp_video/V4L2 YUV420 (maps to O_UYY_E_VYY), the driver may report sizeimage/bytesused
        // larger than w*h*3/2 due to padding/stride. Allocate/copy at least data_len for safety.
        const uint32_t expected = (uint32_t)((uint32_t)w * (uint32_t)h * 3U / 2U);
        const uint32_t dl = (data_len > 0xFFFFFFFFu) ? 0xFFFFFFFFu : (uint32_t)data_len;
        need = (dl > expected) ? dl : expected;
        pool = &s_pool_ouyy_evyy;
    }

    esp_err_t err = pool_ensure(pool, need);
    if (err != ESP_OK) {
        return err;
    }

    uint8_t idx = 0;
    if (xQueueReceive(pool->free_q, &idx, 0) != pdTRUE) {
        // drop when busy
        return ESP_ERR_TIMEOUT;
    }

    const uint32_t copy_len = (data_len >= need) ? need : (uint32_t)data_len;
    memcpy(pool->buf[idx], data, copy_len);
    if (copy_len < need) {
        memset(pool->buf[idx] + copy_len, 0, need - copy_len);
    }

    enc_msg_t msg = {
        .src = src,
        .fmt = in_fmt,
        .idx = idx,
        .w = w,
        .h = h,
        .ts_ms = ts_ms,
    };

    if (xQueueSend(s_enc_q, &msg, 0) != pdTRUE) {
        (void)xQueueSend(pool->free_q, &idx, 0);
        return ESP_ERR_TIMEOUT;
    }

    return ESP_OK;
}
