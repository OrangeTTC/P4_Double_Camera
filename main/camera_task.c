/*
 * ESP32-P4 Camera Task Implementation
 * - MIPI CSI Camera Streaming with FPS monitoring
 * - Based on esp-video capture_stream example
 * Author: Orange
 * Date: 2025-12-30
 */

#include <string.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/param.h>
#include <sys/errno.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "linux/videodev2.h"
#include "esp_video_device.h"
#include "esp_video_init.h"
#include "esp_video_ioctl.h"
#include "camera_task.h"

static const char *TAG = "camera_task";

/* Camera device path - Choose one:
 * ESP_VIDEO_MIPI_CSI_DEVICE_NAME - Direct CSI without ISP (/dev/video/csi0)
 * ESP_VIDEO_ISP_DEVICE_NAME      - CSI with ISP processing (/dev/video/isp0)
 */
#define USE_ISP_PROCESSING          0  // Set to 1 to enable ISP

#if USE_ISP_PROCESSING
#define CAM_DEV_PATH                ESP_VIDEO_ISP_DEVICE_NAME
#else
#define CAM_DEV_PATH                ESP_VIDEO_MIPI_CSI_DEVICE_NAME
#endif

/* Buffer configuration */
#define BUFFER_COUNT                2
#define MEMORY_TYPE                 V4L2_MEMORY_MMAP

/* Capture configuration */
#define CAPTURE_WIDTH               1280
#define CAPTURE_HEIGHT              720
#define CAPTURE_PIXELFORMAT         V4L2_PIX_FMT_RGB565  // Will be determined by sensor
#define CAPTURE_TYPE                V4L2_BUF_TYPE_VIDEO_CAPTURE

/* Task configuration */
#define CAMERA_TASK_STACK_SIZE      4096
#define CAMERA_TASK_PRIORITY        5

/* Camera pins for ESP32-P4 */
#define CAM_I2C_SDA                 7
#define CAM_I2C_SCL                 8
#define MIPI_CSI_RESET_PIN          -1
#define MIPI_CSI_PWDN_PIN           -1

/* Global variables */
static TaskHandle_t camera_task_handle = NULL;
static int camera_fd = -1;
static volatile float current_fps = 0.0f;
static volatile bool camera_running = false;

/**
 * @brief Initialize camera video device
 * Note: esp_video_init() is now called in main.c before this task starts
 */
static esp_err_t camera_video_init(void)
{
    // Video subsystem is already initialized in main.c
    // Just log that we're ready to use it
    ESP_LOGI(TAG, "Camera video device ready (initialized in main)");
    return ESP_OK;
}

/**
 * @brief Deinitialize camera video device
 */
static esp_err_t camera_video_deinit(void)
{
    esp_err_t ret = esp_video_deinit();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to deinitialize camera video: %s", esp_err_to_name(ret));
    }
    return ret;
}

/**
 * @brief Camera capture and streaming task
 */
static void camera_capture_task(void *pvParameters)
{
    uint8_t *buffer[BUFFER_COUNT];
    uint32_t frame_count = 0;
    uint32_t frame_size = 0;
    int64_t last_report_time = 0;
    struct v4l2_buffer buf;
    struct v4l2_requestbuffers req;
    struct v4l2_format format;
    struct v4l2_capability capability;
    esp_cam_sensor_id_t chip_id;
    struct v4l2_ext_controls controls;
    struct v4l2_ext_control control[1];
    const int type = CAPTURE_TYPE;

    ESP_LOGI(TAG, "Camera capture task started");

    /* Open camera device */
    camera_fd = open(CAM_DEV_PATH, O_RDONLY);
    if (camera_fd < 0) {
        ESP_LOGE(TAG, "Failed to open camera device: %s", CAM_DEV_PATH);
        goto task_exit;
    }

    /* Query camera capabilities */
    if (ioctl(camera_fd, VIDIOC_QUERYCAP, &capability) != 0) {
        ESP_LOGE(TAG, "Failed to query capabilities");
        goto task_cleanup;
    }

    ESP_LOGI(TAG, "Camera device info:");
    ESP_LOGI(TAG, "  Driver:  %s", capability.driver);
    ESP_LOGI(TAG, "  Card:    %s", capability.card);
    ESP_LOGI(TAG, "  Version: %d.%d.%d", 
             (uint16_t)(capability.version >> 16),
             (uint8_t)(capability.version >> 8),
             (uint8_t)capability.version);

    /* Get sensor chip ID */
    controls.ctrl_class = V4L2_CTRL_CLASS_ESP_CAM_IOCTL;
    controls.count      = 1;
    controls.controls   = control;
    control[0].id       = ESP_CAM_SENSOR_IOC_G_CHIP_ID;
    control[0].p_u8     = (uint8_t *)&chip_id;
    control[0].size     = sizeof(chip_id);
    if (ioctl(camera_fd, VIDIOC_G_EXT_CTRLS, &controls) == 0) {
        ESP_LOGI(TAG, "  Chip ID: 0x%04X", chip_id.pid);
    }

    /* Get current/default format first */
    memset(&format, 0, sizeof(format));
    format.type = type;
    
    if (ioctl(camera_fd, VIDIOC_G_FMT, &format) == 0) {
        ESP_LOGI(TAG, "Current default format:");
        ESP_LOGI(TAG, "  Width:        %d", format.fmt.pix.width);
        ESP_LOGI(TAG, "  Height:       %d", format.fmt.pix.height);
        ESP_LOGI(TAG, "  Pixel Format: 0x%08X", format.fmt.pix.pixelformat);
        ESP_LOGI(TAG, "  Bytes/Line:   %d", format.fmt.pix.bytesperline);
        ESP_LOGI(TAG, "  Image Size:   %d", format.fmt.pix.sizeimage);
    } else {
        ESP_LOGW(TAG, "Failed to get current format, will enumerate");
        
        /* Enumerate and select first available format */
        struct v4l2_fmtdesc fmtdesc;
        uint32_t selected_format = 0;
        uint32_t selected_width = 0;
        uint32_t selected_height = 0;
        bool format_found = false;

        ESP_LOGI(TAG, "Enumerating supported formats:");
        for (int fmt_index = 0; fmt_index < 10; fmt_index++) {
            memset(&fmtdesc, 0, sizeof(fmtdesc));
            fmtdesc.index = fmt_index;
            fmtdesc.type = type;

            if (ioctl(camera_fd, VIDIOC_ENUM_FMT, &fmtdesc) != 0) {
                ESP_LOGW(TAG, "  Format enumeration stopped at index %d", fmt_index);
                break;
            }

            ESP_LOGI(TAG, "  Format %d: %s (0x%08X)", fmt_index, fmtdesc.description, fmtdesc.pixelformat);

            /* Enumerate frame sizes for this format */
            struct v4l2_frmsizeenum frmsize;
            memset(&frmsize, 0, sizeof(frmsize));
            frmsize.index = 0;
            frmsize.pixel_format = fmtdesc.pixelformat;

            if (ioctl(camera_fd, VIDIOC_ENUM_FRAMESIZES, &frmsize) == 0) {
                ESP_LOGI(TAG, "    Resolution: %dx%d", frmsize.discrete.width, frmsize.discrete.height);
                
                /* Use first format and resolution found */
                if (!format_found) {
                    selected_format = fmtdesc.pixelformat;
                    selected_width = frmsize.discrete.width;
                    selected_height = frmsize.discrete.height;
                    format_found = true;
                    ESP_LOGI(TAG, "    --> Selected this format");
                }
            }
        }

        if (!format_found) {
            ESP_LOGE(TAG, "No supported format found!");
            goto task_cleanup;
        }

        /* Set the enumerated format */
        memset(&format, 0, sizeof(format));
        format.type = type;
        format.fmt.pix.width = selected_width;
        format.fmt.pix.height = selected_height;
        format.fmt.pix.pixelformat = selected_format;

        if (ioctl(camera_fd, VIDIOC_S_FMT, &format) != 0) {
            ESP_LOGE(TAG, "Failed to set enumerated format");
            goto task_cleanup;
        }
        
        ESP_LOGI(TAG, "Format set successfully:");
        ESP_LOGI(TAG, "  Width:        %d", format.fmt.pix.width);
        ESP_LOGI(TAG, "  Height:       %d", format.fmt.pix.height);
        ESP_LOGI(TAG, "  Pixel Format: 0x%08X", format.fmt.pix.pixelformat);
        ESP_LOGI(TAG, "  Bytes/Line:   %d", format.fmt.pix.bytesperline);
        ESP_LOGI(TAG, "  Image Size:   %d", format.fmt.pix.sizeimage);
    }

    /* Request buffers */
    memset(&req, 0, sizeof(req));
    req.count  = BUFFER_COUNT;
    req.type   = type;
    req.memory = MEMORY_TYPE;
    if (ioctl(camera_fd, VIDIOC_REQBUFS, &req) != 0) {
        ESP_LOGE(TAG, "Failed to request buffers");
        goto task_cleanup;
    }

    /* Map buffers */
    for (int i = 0; i < BUFFER_COUNT; i++) {
        struct v4l2_buffer buf_query;

        memset(&buf_query, 0, sizeof(buf_query));
        buf_query.type   = type;
        buf_query.memory = MEMORY_TYPE;
        buf_query.index  = i;

        if (ioctl(camera_fd, VIDIOC_QUERYBUF, &buf_query) != 0) {
            ESP_LOGE(TAG, "Failed to query buffer %d", i);
            goto task_cleanup;
        }

        buffer[i] = (uint8_t *)mmap(NULL, buf_query.length, PROT_READ | PROT_WRITE,
                                    MAP_SHARED, camera_fd, buf_query.m.offset);
        if (!buffer[i]) {
            ESP_LOGE(TAG, "Failed to map buffer %d", i);
            goto task_cleanup;
        }

        /* Queue buffer */
        if (ioctl(camera_fd, VIDIOC_QBUF, &buf_query) != 0) {
            ESP_LOGE(TAG, "Failed to queue buffer %d", i);
            goto task_cleanup;
        }
    }

    /* Start streaming */
    if (ioctl(camera_fd, VIDIOC_STREAMON, &type) != 0) {
        ESP_LOGE(TAG, "Failed to start stream");
        goto task_cleanup;
    }

    ESP_LOGI(TAG, "Camera streaming started");
    camera_running = true;
    last_report_time = esp_timer_get_time();

    /* Main capture loop */
    while (camera_running) {
        /* Dequeue buffer */
        memset(&buf, 0, sizeof(buf));
        buf.type   = type;
        buf.memory = MEMORY_TYPE;

        if (ioctl(camera_fd, VIDIOC_DQBUF, &buf) != 0) {
            ESP_LOGE(TAG, "Failed to dequeue buffer");
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }

        /* Process frame if valid */
        if (buf.flags & V4L2_BUF_FLAG_DONE) {
            frame_size += buf.bytesused;
            frame_count++;

            /* Calculate FPS every second */
            int64_t current_time = esp_timer_get_time();
            int64_t elapsed_us = current_time - last_report_time;

            if (elapsed_us >= 1000000) { // 1 second
                current_fps = (float)frame_count / (elapsed_us / 1000000.0f);
                uint32_t avg_size = frame_count > 0 ? frame_size / frame_count : 0;
                static uint32_t total_frames = 0;
                total_frames += frame_count;

                ESP_LOGI(TAG, "[Stream] FPS: %.1f | Frame Size: %d bytes | Total Frames: %lu",
                         current_fps, avg_size, total_frames);

                /* Reset counters for next period */
                last_report_time = current_time;
                frame_count = 0;
                frame_size = 0;
            }
        }

        /* Re-queue buffer */
        if (ioctl(camera_fd, VIDIOC_QBUF, &buf) != 0) {
            ESP_LOGE(TAG, "Failed to re-queue buffer");
            break;
        }
    }

    /* Stop streaming */
    if (ioctl(camera_fd, VIDIOC_STREAMOFF, &type) != 0) {
        ESP_LOGE(TAG, "Failed to stop stream");
    }

    ESP_LOGI(TAG, "Camera streaming stopped. Total frames captured: %d", frame_count);

task_cleanup:
    if (camera_fd >= 0) {
        close(camera_fd);
        camera_fd = -1;
    }

task_exit:
    camera_running = false;
    camera_task_handle = NULL;
    ESP_LOGI(TAG, "Camera capture task exited");
    vTaskDelete(NULL);
}

/**
 * @brief Start camera capture task
 */
esp_err_t start_camera_task(void)
{
    esp_err_t ret;

    if (camera_task_handle != NULL) {
        ESP_LOGW(TAG, "Camera task already running");
        return ESP_OK;
    }

    /* Initialize camera video device */
    ret = camera_video_init();
    if (ret != ESP_OK) {
        return ret;
    }

    /* Create camera capture task */
    BaseType_t task_ret = xTaskCreate(
        camera_capture_task,
        "camera_task",
        CAMERA_TASK_STACK_SIZE,
        NULL,
        CAMERA_TASK_PRIORITY,
        &camera_task_handle
    );

    if (task_ret != pdPASS) {
        ESP_LOGE(TAG, "Failed to create camera task");
        camera_video_deinit();
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "Camera task created successfully");
    return ESP_OK;
}

/**
 * @brief Stop camera capture task
 */
esp_err_t stop_camera_task(void)
{
    if (camera_task_handle == NULL) {
        ESP_LOGW(TAG, "Camera task not running");
        return ESP_OK;
    }

    /* Signal task to stop */
    camera_running = false;

    /* Wait for task to finish */
    while (camera_task_handle != NULL) {
        vTaskDelay(pdMS_TO_TICKS(100));
    }

    /* Deinitialize camera */
    camera_video_deinit();

    ESP_LOGI(TAG, "Camera task stopped");
    return ESP_OK;
}

/**
 * @brief Get current camera FPS
 */
float get_camera_fps(void)
{
    return current_fps;
}
