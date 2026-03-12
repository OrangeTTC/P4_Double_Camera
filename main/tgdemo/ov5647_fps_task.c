#include "ov5647_fps_task.h"

#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <errno.h>

// ESP-IDF/newlib may not define MAP_FAILED
#ifndef MAP_FAILED
#define MAP_FAILED ((void *)-1)
#endif

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_err.h"
#include "esp_log.h"
#include "esp_timer.h"

#include "linux/videodev2.h"
#include "esp_video_device.h"
#include "esp_video_init.h"

#define BUFFER_COUNT        2
#define FPS_REPORT_PERIOD_S 5

static const char *TAG = "ov5647_fps";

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
    buf.type   = type;
    buf.memory = V4L2_MEMORY_MMAP;
    buf.index  = index;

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

static void ov5647_fps_task(void *arg)
{
    (void)arg;

    // 1) Init esp_video (MIPI-CSI + sensor detect)
    esp_err_t err = esp_video_init(&s_cam_config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_video_init failed: %s", esp_err_to_name(err));
        vTaskDelete(NULL);
        return;
    }

    // 2) Open video device
    const char *dev = ESP_VIDEO_MIPI_CSI_DEVICE_NAME;
    int fd = open(dev, O_RDWR);
    if (fd < 0) {
        ESP_LOGE(TAG, "open(%s) failed: errno=%d", dev, errno);
        vTaskDelete(NULL);
        return;
    }

    const int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;

    // 3) Query default format (width/height) then request RAW10 BGGR (sensor-raw)
    struct v4l2_format default_fmt;
    memset(&default_fmt, 0, sizeof(default_fmt));
    default_fmt.type = type;
    if (ioctl(fd, VIDIOC_G_FMT, &default_fmt) != 0) {
        ESP_LOGE(TAG, "VIDIOC_G_FMT failed: errno=%d", errno);
        close(fd);
        vTaskDelete(NULL);
        return;
    }

    struct v4l2_format fmt;
    memset(&fmt, 0, sizeof(fmt));
    fmt.type = type;
    fmt.fmt.pix.width  = default_fmt.fmt.pix.width;
    fmt.fmt.pix.height = default_fmt.fmt.pix.height;
    fmt.fmt.pix.pixelformat = V4L2_PIX_FMT_SBGGR10;

    if (ioctl(fd, VIDIOC_S_FMT, &fmt) != 0) {
        // If RAW10 isn't supported in current pipeline, keep current format.
        ESP_LOGW(TAG, "VIDIOC_S_FMT RAW10 failed (errno=%d), keep default format", errno);
        fmt = default_fmt;
    }

    ESP_LOGI(TAG, "capture start: %ux%u fourcc=0x%08x", (unsigned)fmt.fmt.pix.width, (unsigned)fmt.fmt.pix.height, (unsigned)fmt.fmt.pix.pixelformat);

    // 4) Request MMAP buffers
    struct v4l2_requestbuffers req;
    memset(&req, 0, sizeof(req));
    req.count  = BUFFER_COUNT;
    req.type   = type;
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
        q.type   = type;
        q.memory = V4L2_MEMORY_MMAP;
        q.index  = i;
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

    // 5) Stream on
    int stream_type = type;
    if (ioctl(fd, VIDIOC_STREAMON, &stream_type) != 0) {
        ESP_LOGE(TAG, "VIDIOC_STREAMON failed: errno=%d", errno);
        for (int j = 0; j < BUFFER_COUNT; j++) {
            if (buffers[j]) {
                munmap(buffers[j], buf_lens[j]);
            }
        }
        close(fd);
        vTaskDelete(NULL);
        return;
    }

    // 6) DQBUF/QBUF loop and report FPS every 5 seconds
    uint32_t frames = 0;
    int64_t window_start_us = esp_timer_get_time();

    while (1) {
        struct v4l2_buffer dq;
        memset(&dq, 0, sizeof(dq));
        dq.type   = type;
        dq.memory = V4L2_MEMORY_MMAP;

        if (ioctl(fd, VIDIOC_DQBUF, &dq) != 0) {
            ESP_LOGE(TAG, "VIDIOC_DQBUF failed: errno=%d", errno);
            // small delay to avoid busy loop on persistent errors
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }

        frames++;

        if (ioctl(fd, VIDIOC_QBUF, &dq) != 0) {
            ESP_LOGE(TAG, "VIDIOC_QBUF (requeue) failed: errno=%d", errno);
        }

        int64_t now_us = esp_timer_get_time();
        int64_t elapsed_us = now_us - window_start_us;
        if (elapsed_us >= (int64_t)FPS_REPORT_PERIOD_S * 1000 * 1000) {
            float fps = (elapsed_us > 0) ? ((float)frames * 1000000.0f / (float)elapsed_us) : 0.0f;
            ESP_LOGI(TAG, "fps(%.0fs)=%.2f (%u frames)", (double)((float)elapsed_us / 1000000.0f), (double)fps, (unsigned)frames);
            frames = 0;
            window_start_us = now_us;
        }
    }
}

esp_err_t ov5647_fps_task_start(void)
{
#if !CONFIG_EXAMPLE_ENABLE_MIPI_CSI_CAM_SENSOR
    ESP_LOGE(TAG, "CONFIG_EXAMPLE_ENABLE_MIPI_CSI_CAM_SENSOR is not enabled");
    return ESP_ERR_NOT_SUPPORTED;
#else
    BaseType_t ok = xTaskCreatePinnedToCore(
        ov5647_fps_task,
        "ov5647_fps",
        6 * 1024,
        NULL,
        3,
        NULL,
        0
    );

    return ok == pdPASS ? ESP_OK : ESP_FAIL;
#endif
}
