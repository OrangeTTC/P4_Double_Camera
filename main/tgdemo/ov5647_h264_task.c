#include "ov5647_h264_task.h"

#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <sys/ioctl.h>
#include <sys/mman.h>

// ESP-IDF/newlib may not define MAP_FAILED
#ifndef MAP_FAILED
#define MAP_FAILED ((void *)-1)
#endif

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_log.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"

#include "tg_h264_encoder.h"

#include "linux/videodev2.h"
#include "esp_video_device.h"
#include "esp_video_init.h"


#define BUFFER_COUNT        2
#define FPS_REPORT_PERIOD_S 5


// Preferred capture size; will probe and fall back if unsupported.
#define TG_TARGET_W 640
#define TG_TARGET_H 480

static const char *TAG = "ov5647_h264";

#if CONFIG_EXAMPLE_ENABLE_MIPI_CSI_CAM_SENSOR
static const esp_video_init_csi_config_t s_csi_config[] = {
    {
        .sccb_config = {
            .init_sccb = true,
            .i2c_config = {
                .port    = CONFIG_EXAMPLE_MIPI_CSI_SCCB_I2C_PORT,
                .scl_pin = CONFIG_EXAMPLE_MIPI_CSI_SCCB_I2C_SCL_PIN,
                .sda_pin = CONFIG_EXAMPLE_MIPI_CSI_SCCB_I2C_SDA_PIN,
            },
            .freq = CONFIG_EXAMPLE_MIPI_CSI_SCCB_I2C_FREQ,
        },
        .reset_pin = CONFIG_EXAMPLE_MIPI_CSI_CAM_SENSOR_RESET_PIN,
        .pwdn_pin  = CONFIG_EXAMPLE_MIPI_CSI_CAM_SENSOR_PWDN_PIN,
    },
};
#endif

static const esp_video_init_config_t s_cam_config = {
#if CONFIG_EXAMPLE_ENABLE_MIPI_CSI_CAM_SENSOR
    .csi = s_csi_config,
#endif
};

static void *map_buffer(int fd, int type, int index, size_t *out_len)
{
    struct v4l2_buffer buf;
    memset(&buf, 0, sizeof(buf));
    buf.type = type;
    buf.memory = V4L2_MEMORY_MMAP;
    buf.index = index;

    if (ioctl(fd, VIDIOC_QUERYBUF, &buf) != 0) {
        return NULL;
    }

    void *ptr = mmap(NULL, buf.length, PROT_READ | PROT_WRITE, MAP_SHARED, fd, buf.m.offset);
    if (ptr == MAP_FAILED) {
        return NULL;
    }

    if (out_len) {
        *out_len = buf.length;
    }
    return ptr;
}

static esp_err_t set_capture_format_yuv420(int fd, uint32_t width, uint32_t height, struct v4l2_format *out_fmt)
{
    struct v4l2_format fmt;
    memset(&fmt, 0, sizeof(fmt));
    fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    fmt.fmt.pix.width = width;
    fmt.fmt.pix.height = height;
    fmt.fmt.pix.pixelformat = V4L2_PIX_FMT_YUV420;

    if (ioctl(fd, VIDIOC_S_FMT, &fmt) != 0) {
        return ESP_FAIL;
    }

    if (out_fmt) {
        *out_fmt = fmt;
    }
    return ESP_OK;
}

static void log_supported_formats_and_sizes(int fd)
{
    // Enumerate pixel formats
    ESP_LOGI(TAG, "Enumerating V4L2 formats/sizes...");
    for (uint32_t i = 0;; i++) {
        struct v4l2_fmtdesc f = { 0 };
        f.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        f.index = i;
        if (ioctl(fd, VIDIOC_ENUM_FMT, &f) != 0) {
            break;
        }

        ESP_LOGI(TAG, "  fmt[%u] fourcc=0x%08x (%c%c%c%c)",
                 (unsigned)i,
                 (unsigned)f.pixelformat,
                 (char)(f.pixelformat & 0xFF),
                 (char)((f.pixelformat >> 8) & 0xFF),
                 (char)((f.pixelformat >> 16) & 0xFF),
                 (char)((f.pixelformat >> 24) & 0xFF));

        // Enumerate frame sizes for this format (best-effort)
        for (uint32_t j = 0; j < 32; j++) {
            struct v4l2_frmsizeenum s = { 0 };
            s.index = j;
            s.pixel_format = f.pixelformat;
            if (ioctl(fd, VIDIOC_ENUM_FRAMESIZES, &s) != 0) {
                break;
            }
            if (s.type == V4L2_FRMSIZE_TYPE_DISCRETE) {
                ESP_LOGI(TAG, "    size %ux%u", (unsigned)s.discrete.width, (unsigned)s.discrete.height);
            } else if (s.type == V4L2_FRMSIZE_TYPE_STEPWISE || s.type == V4L2_FRMSIZE_TYPE_CONTINUOUS) {
                ESP_LOGI(TAG, "    size range %ux%u..%ux%u step %ux%u",
                         (unsigned)s.stepwise.min_width, (unsigned)s.stepwise.min_height,
                         (unsigned)s.stepwise.max_width, (unsigned)s.stepwise.max_height,
                         (unsigned)s.stepwise.step_width, (unsigned)s.stepwise.step_height);
                break;
            }
        }
    }
}

static bool probe_and_set_format(int fd, struct v4l2_format *out_fmt)
{
    // Candidate list: try common 4:3 and 16:9 modes. Driver may only accept a subset.
    static const struct {
        uint16_t w;
        uint16_t h;
    } candidates[] = {
        {320, 240},
        {640, 480},
        {800, 600},
        {1024, 768},
        {1280, 720},
        {1280, 960},
        {1600, 1200},
        {1920, 1080},
        {1920, 1440},
        {2592, 1944},
    };

    for (size_t i = 0; i < sizeof(candidates) / sizeof(candidates[0]); i++) {
        struct v4l2_format fmt;
        if (set_capture_format_yuv420(fd, candidates[i].w, candidates[i].h, &fmt) == ESP_OK) {
            ESP_LOGI(TAG, "VIDIOC_S_FMT accepted: %ux%u (negotiated %ux%u)",
                     (unsigned)candidates[i].w, (unsigned)candidates[i].h,
                     (unsigned)fmt.fmt.pix.width, (unsigned)fmt.fmt.pix.height);
            if (out_fmt) {
                *out_fmt = fmt;
            }
            // Tell shared encoder + UVC what resolution to expect
            tg_h264_encoder_set_target((uint16_t)fmt.fmt.pix.width, (uint16_t)fmt.fmt.pix.height);
            return true;
        }
    }

    return false;
}

static void ov5647_h264_task(void *arg)
{
    (void)arg;

    ESP_LOGI(TAG, "task start (core=%d)", (int)xPortGetCoreID());
    ESP_LOGI(TAG, "stack high water mark=%u words", (unsigned)uxTaskGetStackHighWaterMark(NULL));

    bool stream_on = false;

    esp_err_t err = esp_video_init(&s_cam_config);
    ESP_LOGI(TAG, "esp_video_init returned (stack HWM=%u words)", (unsigned)uxTaskGetStackHighWaterMark(NULL));
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_video_init failed: %s", esp_err_to_name(err));
        vTaskDelete(NULL);
        return;
    }

    // NOTE: ESP_VIDEO_ISP1_DEVICE_NAME (/dev/video20) is a META_CAPTURE (ISP statistics) device.
    // For video frames, capture from MIPI-CSI video node. ISP pipeline controller (enabled in sdkconfig)
    // runs in background and configures ISP/camera automatically.
    const char *dev = ESP_VIDEO_MIPI_CSI_DEVICE_NAME;
    int fd = open(dev, O_RDWR);
    if (fd < 0) {
        ESP_LOGE(TAG, "open(%s) failed: errno=%d", dev, errno);
        vTaskDelete(NULL);
        return;
    }

    const int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    struct v4l2_format fmt;
    memset(&fmt, 0, sizeof(fmt));
    fmt.type = type;

    if (ioctl(fd, VIDIOC_G_FMT, &fmt) != 0) {
        ESP_LOGE(TAG, "VIDIOC_G_FMT failed: errno=%d", errno);
        close(fd);
        vTaskDelete(NULL);
        return;
    }

    ESP_LOGI(TAG, "VIDIOC_G_FMT ok (stack HWM=%u words)", (unsigned)uxTaskGetStackHighWaterMark(NULL));

    const uint32_t width = fmt.fmt.pix.width;
    const uint32_t height = fmt.fmt.pix.height;

    // In Espressif video stack, V4L2_PIX_FMT_YUV420 maps to O_UYY_E_VYY.
    // Many CSI pipelines don't support arbitrary sizes; probe a list.
    if (!probe_and_set_format(fd, &fmt)) {
        ESP_LOGW(TAG, "No candidate resolution accepted by VIDIOC_S_FMT (YU12). errno=%d", errno);
        log_supported_formats_and_sizes(fd);
        ESP_LOGE(TAG, "Could not find a supported resolution. If ENUM_FRAMESIZES is unsupported on this node, we must keep trying candidates until one works.");
        close(fd);
        vTaskDelete(NULL);
        return;
    }

    // HW encoder is fixed-size; keep both cameras aligned in tg_h264_encoder.

    ESP_LOGI(TAG, "capture dev=%s", dev);
    ESP_LOGI(TAG, "capture fmt: %ux%u fourcc=0x%08x bytesperline=%u sizeimage=%u",
             (unsigned)fmt.fmt.pix.width, (unsigned)fmt.fmt.pix.height, (unsigned)fmt.fmt.pix.pixelformat,
             (unsigned)fmt.fmt.pix.bytesperline, (unsigned)fmt.fmt.pix.sizeimage);

    struct v4l2_requestbuffers req;
    memset(&req, 0, sizeof(req));
    req.count = BUFFER_COUNT;
    req.type = type;
    req.memory = V4L2_MEMORY_MMAP;
    if (ioctl(fd, VIDIOC_REQBUFS, &req) != 0) {
        ESP_LOGE(TAG, "VIDIOC_REQBUFS failed: errno=%d", errno);
        close(fd);
        vTaskDelete(NULL);
        return;
    }

    void *buffers[BUFFER_COUNT] = {0};
    size_t buf_lens[BUFFER_COUNT] = {0};
    for (int i = 0; i < BUFFER_COUNT; i++) {
        buffers[i] = map_buffer(fd, type, i, &buf_lens[i]);
        if (!buffers[i]) {
            ESP_LOGE(TAG, "mmap buffer[%d] failed", i);
            for (int j = 0; j < BUFFER_COUNT; j++) {
                if (buffers[j]) {
                    munmap(buffers[j], buf_lens[j]);
                }
            }
            close(fd);
            vTaskDelete(NULL);
            return;
        }

        struct v4l2_buffer q;
        memset(&q, 0, sizeof(q));
        q.type = type;
        q.memory = V4L2_MEMORY_MMAP;
        q.index = i;
        if (ioctl(fd, VIDIOC_QBUF, &q) != 0) {
            ESP_LOGE(TAG, "VIDIOC_QBUF[%d] failed: errno=%d", i, errno);
            for (int j = 0; j < BUFFER_COUNT; j++) {
                if (buffers[j]) {
                    munmap(buffers[j], buf_lens[j]);
                }
            }
            close(fd);
            vTaskDelete(NULL);
            return;
        }
    }

    const uint32_t expected_size = (uint32_t)((uint64_t)fmt.fmt.pix.width * (uint64_t)fmt.fmt.pix.height * 3ULL / 2ULL);
    const uint32_t frame_need = (fmt.fmt.pix.sizeimage > 0) ? fmt.fmt.pix.sizeimage : expected_size;
    if (fmt.fmt.pix.sizeimage > 0 && fmt.fmt.pix.sizeimage != expected_size) {
        ESP_LOGW(TAG, "sizeimage(%u) != expected(%u), will use sizeimage", (unsigned)fmt.fmt.pix.sizeimage, (unsigned)expected_size);
    }

    int stream_type = type;
    if (ioctl(fd, VIDIOC_STREAMON, &stream_type) != 0) {
        ESP_LOGE(TAG, "VIDIOC_STREAMON failed: errno=%d", errno);
        goto cleanup;
    }
    stream_on = true;

    uint32_t frames = 0;
    int64_t window_start_us = esp_timer_get_time();

    while (1) {
        struct v4l2_buffer dq;
        memset(&dq, 0, sizeof(dq));
        dq.type = type;
        dq.memory = V4L2_MEMORY_MMAP;

        if (ioctl(fd, VIDIOC_DQBUF, &dq) != 0) {
            ESP_LOGE(TAG, "VIDIOC_DQBUF failed: errno=%d", errno);
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }

        frames++;

        const uint32_t ts_ms = (uint32_t)(esp_timer_get_time() / 1000ULL);
        size_t copy_len = frame_need;
        if (dq.index < BUFFER_COUNT && copy_len > buf_lens[dq.index]) {
            copy_len = buf_lens[dq.index];
        }
        (void)tg_h264_encoder_submit(TG_SRC_MIPI,
                                    TG_IN_FMT_O_UYY_E_VYY,
                                    (const uint8_t *)buffers[dq.index],
                                    copy_len,
                                    (uint16_t)fmt.fmt.pix.width,
                                    (uint16_t)fmt.fmt.pix.height,
                                    ts_ms);

        if (ioctl(fd, VIDIOC_QBUF, &dq) != 0) {
            ESP_LOGE(TAG, "VIDIOC_QBUF (requeue) failed: errno=%d", errno);
        }

        int64_t now_us = esp_timer_get_time();
        int64_t elapsed_us = now_us - window_start_us;
        if (elapsed_us >= (int64_t)FPS_REPORT_PERIOD_S * 1000 * 1000) {
            float fps = (elapsed_us > 0) ? ((float)frames * 1000000.0f / (float)elapsed_us) : 0.0f;
            ESP_LOGI(TAG, "capture fps(%.0fs)=%.2f", (double)((float)elapsed_us / 1000000.0f), (double)fps);
            frames = 0;
            window_start_us = now_us;
        }
    }

cleanup:
    if (stream_on) {
        int stream_type = type;
        (void)ioctl(fd, VIDIOC_STREAMOFF, &stream_type);
    }

    for (int j = 0; j < BUFFER_COUNT; j++) {
        if (buffers[j]) {
            munmap(buffers[j], buf_lens[j]);
        }
    }
    close(fd);
    vTaskDelete(NULL);
}

esp_err_t ov5647_h264_task_start(void)
{
#if !CONFIG_EXAMPLE_ENABLE_MIPI_CSI_CAM_SENSOR
    ESP_LOGE(TAG, "CONFIG_EXAMPLE_ENABLE_MIPI_CSI_CAM_SENSOR is not enabled");
    return ESP_ERR_NOT_SUPPORTED;
#else
    ESP_LOGI(TAG, "starting task");
    BaseType_t ok = xTaskCreatePinnedToCore(
        ov5647_h264_task,
        "ov5647_h264",
        16 * 1024,
        NULL,
        3,
        NULL,
        1
    );

    return ok == pdPASS ? ESP_OK : ESP_FAIL;
#endif
}
