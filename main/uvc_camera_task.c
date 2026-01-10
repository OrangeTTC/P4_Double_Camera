/*
 * ESP32-P4 USB Camera Task Implementation
 * - USB UVC Camera Streaming with FPS monitoring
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
#include "uvc_camera_task.h"
#include "usb/usb_host.h"
#include "usb/usb_types_stack.h"

static const char *TAG = "uvc_camera";

/* USB Camera device path - UVC device 0 */
#define UVC_DEV_PATH                ESP_VIDEO_USB_UVC_DEVICE_NAME(0)

/* Buffer configuration - Increased for USB 3.0 camera */
#define BUFFER_COUNT                4
#define MEMORY_TYPE                 V4L2_MEMORY_MMAP
#define CAPTURE_TYPE                V4L2_BUF_TYPE_VIDEO_CAPTURE

/* Task configuration - Optimized for USB 3.0 camera */
#define UVC_TASK_STACK_SIZE         12288
#define UVC_TASK_PRIORITY           7

/* USB configuration - Not used anymore, configured in main.c */
#define USB_UVC_DEVICES_NUM         1

/* Global variables */
static TaskHandle_t uvc_camera_task_handle = NULL;
static int uvc_camera_fd = -1;
static volatile float current_uvc_fps = 0.0f;
static volatile bool uvc_camera_running = false;

/**
 * @brief USB device information callback
 */
static void usb_device_info_callback(usb_device_handle_t device_handle, void *arg)
{
    const usb_device_desc_t *device_desc;
    const usb_config_desc_t *config_desc;
    
    ESP_ERROR_CHECK(usb_host_get_device_descriptor(device_handle, &device_desc));
    ESP_ERROR_CHECK(usb_host_get_active_config_descriptor(device_handle, &config_desc));
    
    ESP_LOGI(TAG, "========== USB Device Information ==========");
    ESP_LOGI(TAG, "VID: 0x%04X, PID: 0x%04X", device_desc->idVendor, device_desc->idProduct);
    ESP_LOGI(TAG, "Class: 0x%02X, SubClass: 0x%02X, Protocol: 0x%02X", 
             device_desc->bDeviceClass, device_desc->bDeviceSubClass, device_desc->bDeviceProtocol);
    ESP_LOGI(TAG, "bcdUSB: 0x%04X (USB %d.%d)", device_desc->bcdUSB, 
             device_desc->bcdUSB >> 8, (device_desc->bcdUSB & 0xFF) >> 4);
    ESP_LOGI(TAG, "Configuration Descriptor:");
    ESP_LOGI(TAG, "  bNumInterfaces: %d", config_desc->bNumInterfaces);
    
    // Parse interfaces
    const usb_standard_desc_t *next_desc = (const usb_standard_desc_t *)config_desc;
    uint16_t offset = 0;
    int interface_count = 0;
    
    while (offset < config_desc->wTotalLength) {
        next_desc = (const usb_standard_desc_t *)(((uint8_t *)config_desc) + offset);
        
        if (next_desc->bDescriptorType == USB_B_DESCRIPTOR_TYPE_INTERFACE) {
            const usb_intf_desc_t *intf_desc = (const usb_intf_desc_t *)next_desc;
            ESP_LOGI(TAG, "  Interface %d:", interface_count++);
            ESP_LOGI(TAG, "    bInterfaceClass: 0x%02X", intf_desc->bInterfaceClass);
            ESP_LOGI(TAG, "    bInterfaceSubClass: 0x%02X", intf_desc->bInterfaceSubClass);
            ESP_LOGI(TAG, "    bInterfaceProtocol: 0x%02X", intf_desc->bInterfaceProtocol);
            ESP_LOGI(TAG, "    bNumEndpoints: %d", intf_desc->bNumEndpoints);
            
            // Check if this is UVC
            if (intf_desc->bInterfaceClass == 0x0E) {
                ESP_LOGI(TAG, "    -> Video Class Interface (UVC)");
                if (intf_desc->bInterfaceSubClass == 0x01) {
                    ESP_LOGI(TAG, "       SubClass: Video Control");
                } else if (intf_desc->bInterfaceSubClass == 0x02) {
                    ESP_LOGI(TAG, "       SubClass: Video Streaming");
                }
            } else if (intf_desc->bInterfaceClass == 0xFF) {
                ESP_LOGI(TAG, "    -> Vendor Specific Interface");
            } else if (intf_desc->bInterfaceClass == 0x01) {
                ESP_LOGI(TAG, "    -> Audio Class Interface");
            }
        }
        
        offset += next_desc->bLength;
    }
    ESP_LOGI(TAG, "===========================================");
}

/**
 * @brief Initialize USB camera video device
 * Note: esp_video_init() is now called in main.c before this task starts
 */
static esp_err_t uvc_camera_video_init(void)
{
    // Video subsystem is already initialized in main.c
    // Wait longer for USB 3.0 camera enumeration (降速协商需要更多时间)
    ESP_LOGI(TAG, "Waiting for USB 3.0 camera enumeration...");
    vTaskDelay(pdMS_TO_TICKS(3000));
    
    // Try to get device address list and print info
    ESP_LOGI(TAG, "Attempting to read USB device information...");
    uint8_t dev_addr_list[10];
    int num_devices = 0;
    
    if (usb_host_device_addr_list_fill(sizeof(dev_addr_list), dev_addr_list, &num_devices) == ESP_OK) {
        ESP_LOGI(TAG, "Found %d USB device(s)", num_devices);
        
        for (int i = 0; i < num_devices && i < 10; i++) {
            ESP_LOGI(TAG, "Device %d address: %d", i, dev_addr_list[i]);
        }
    } else {
        ESP_LOGW(TAG, "Failed to get USB device list");
    }
    
    ESP_LOGI(TAG, "USB camera video device ready (initialized in main)");
    return ESP_OK;
}

/**
 * @brief Deinitialize USB camera video device
 */
static esp_err_t uvc_camera_video_deinit(void)
{
    esp_err_t ret = esp_video_deinit();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to deinitialize USB camera video: %s", esp_err_to_name(ret));
    }
    return ret;
}

/**
 * @brief USB camera capture and streaming task
 */
static void uvc_camera_capture_task(void *pvParameters)
{
    uint8_t *buffer[BUFFER_COUNT];
    uint32_t frame_count = 0;
    uint32_t frame_size = 0;
    int64_t last_report_time = 0;
    struct v4l2_buffer buf;
    struct v4l2_requestbuffers req;
    struct v4l2_format format;
    struct v4l2_capability capability;
    const int type = CAPTURE_TYPE;

    ESP_LOGI(TAG, "USB camera capture task started");
    ESP_LOGI(TAG, "Waiting for USB camera to be connected...");

    /* Wait a bit for USB enumeration */
    vTaskDelay(pdMS_TO_TICKS(2000));

    /* Open USB camera device */
    uvc_camera_fd = open(UVC_DEV_PATH, O_RDONLY);
    if (uvc_camera_fd < 0) {
        ESP_LOGE(TAG, "Failed to open USB camera device: %s (fd=%d, errno=%d)", 
                 UVC_DEV_PATH, uvc_camera_fd, errno);
        ESP_LOGE(TAG, "Please connect a USB camera and restart");
        goto task_exit;
    }

    ESP_LOGI(TAG, "USB camera device opened successfully");

    /* Query camera capabilities */
    if (ioctl(uvc_camera_fd, VIDIOC_QUERYCAP, &capability) != 0) {
        ESP_LOGE(TAG, "Failed to query capabilities");
        goto task_cleanup;
    }

    ESP_LOGI(TAG, "USB Camera device info:");
    ESP_LOGI(TAG, "  Driver:  %s", capability.driver);
    ESP_LOGI(TAG, "  Card:    %s", capability.card);
    ESP_LOGI(TAG, "  Version: %d.%d.%d", 
             (uint16_t)(capability.version >> 16),
             (uint8_t)(capability.version >> 8),
             (uint8_t)capability.version);

    /* Get current/default format */
    memset(&format, 0, sizeof(format));
    format.type = type;
    
    if (ioctl(uvc_camera_fd, VIDIOC_G_FMT, &format) == 0) {
        ESP_LOGI(TAG, "Current USB camera format:");
        ESP_LOGI(TAG, "  Width:        %d", format.fmt.pix.width);
        ESP_LOGI(TAG, "  Height:       %d", format.fmt.pix.height);
        ESP_LOGI(TAG, "  Pixel Format: 0x%08X", format.fmt.pix.pixelformat);
        ESP_LOGI(TAG, "  Bytes/Line:   %d", format.fmt.pix.bytesperline);
        ESP_LOGI(TAG, "  Image Size:   %d", format.fmt.pix.sizeimage);
    } else {
        ESP_LOGE(TAG, "Failed to get USB camera format");
        goto task_cleanup;
    }

    /* Request buffers */
    memset(&req, 0, sizeof(req));
    req.count  = BUFFER_COUNT;
    req.type   = type;
    req.memory = MEMORY_TYPE;
    if (ioctl(uvc_camera_fd, VIDIOC_REQBUFS, &req) != 0) {
        ESP_LOGE(TAG, "Failed to request buffers");
        goto task_cleanup;
    }

    ESP_LOGI(TAG, "Requested %d buffers", BUFFER_COUNT);

    /* Map buffers */
    for (int i = 0; i < BUFFER_COUNT; i++) {
        struct v4l2_buffer buf_query;

        memset(&buf_query, 0, sizeof(buf_query));
        buf_query.type   = type;
        buf_query.memory = MEMORY_TYPE;
        buf_query.index  = i;

        if (ioctl(uvc_camera_fd, VIDIOC_QUERYBUF, &buf_query) != 0) {
            ESP_LOGE(TAG, "Failed to query buffer %d", i);
            goto task_cleanup;
        }

        buffer[i] = (uint8_t *)mmap(NULL, buf_query.length, PROT_READ | PROT_WRITE,
                                    MAP_SHARED, uvc_camera_fd, buf_query.m.offset);
        if (!buffer[i]) {
            ESP_LOGE(TAG, "Failed to map buffer %d", i);
            goto task_cleanup;
        }

        /* Queue buffer */
        if (ioctl(uvc_camera_fd, VIDIOC_QBUF, &buf_query) != 0) {
            ESP_LOGE(TAG, "Failed to queue buffer %d", i);
            goto task_cleanup;
        }
    }

    /* Start streaming */
    if (ioctl(uvc_camera_fd, VIDIOC_STREAMON, &type) != 0) {
        ESP_LOGE(TAG, "Failed to start stream");
        goto task_cleanup;
    }

    ESP_LOGI(TAG, "USB camera streaming started");
    uvc_camera_running = true;
    last_report_time = esp_timer_get_time();

    /* Main capture loop */
    while (uvc_camera_running) {
        /* Dequeue buffer */
        memset(&buf, 0, sizeof(buf));
        buf.type   = type;
        buf.memory = MEMORY_TYPE;

        if (ioctl(uvc_camera_fd, VIDIOC_DQBUF, &buf) != 0) {
            ESP_LOGE(TAG, "Failed to dequeue buffer (errno=%d)", errno);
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
                current_uvc_fps = (float)frame_count / (elapsed_us / 1000000.0f);
                uint32_t avg_size = frame_count > 0 ? frame_size / frame_count : 0;
                static uint32_t total_frames = 0;
                total_frames += frame_count;

                ESP_LOGI(TAG, "[USB Stream] FPS: %.1f | Frame Size: %d bytes | Total Frames: %lu",
                         current_uvc_fps, avg_size, total_frames);

                /* Reset counters for next period */
                last_report_time = current_time;
                frame_count = 0;
                frame_size = 0;
            }
        }

        /* Re-queue buffer */
        if (ioctl(uvc_camera_fd, VIDIOC_QBUF, &buf) != 0) {
            ESP_LOGE(TAG, "Failed to re-queue buffer");
            break;
        }
    }

    /* Stop streaming */
    if (ioctl(uvc_camera_fd, VIDIOC_STREAMOFF, &type) != 0) {
        ESP_LOGE(TAG, "Failed to stop stream");
    }

    ESP_LOGI(TAG, "USB camera streaming stopped. Total frames captured: %d", frame_count);

task_cleanup:
    if (uvc_camera_fd >= 0) {
        close(uvc_camera_fd);
        uvc_camera_fd = -1;
    }

task_exit:
    uvc_camera_running = false;
    uvc_camera_task_handle = NULL;
    ESP_LOGI(TAG, "USB camera capture task exited");
    vTaskDelete(NULL);
}

/**
 * @brief Start USB camera capture task
 */
esp_err_t start_uvc_camera_task(void)
{
    esp_err_t ret;

    if (uvc_camera_task_handle != NULL) {
        ESP_LOGW(TAG, "USB camera task already running");
        return ESP_OK;
    }

    /* Initialize USB camera video device */
    ret = uvc_camera_video_init();
    if (ret != ESP_OK) {
        return ret;
    }

    /* Create USB camera capture task */
    BaseType_t task_ret = xTaskCreate(
        uvc_camera_capture_task,
        "uvc_camera_task",
        UVC_TASK_STACK_SIZE,
        NULL,
        UVC_TASK_PRIORITY,
        &uvc_camera_task_handle
    );

    if (task_ret != pdPASS) {
        ESP_LOGE(TAG, "Failed to create USB camera task");
        uvc_camera_video_deinit();
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "USB camera task created successfully");
    return ESP_OK;
}

/**
 * @brief Stop USB camera capture task
 */
esp_err_t stop_uvc_camera_task(void)
{
    if (uvc_camera_task_handle == NULL) {
        ESP_LOGW(TAG, "USB camera task not running");
        return ESP_OK;
    }

    /* Signal task to stop */
    uvc_camera_running = false;

    /* Wait for task to finish */
    while (uvc_camera_task_handle != NULL) {
        vTaskDelay(pdMS_TO_TICKS(100));
    }

    /* Deinitialize camera */
    uvc_camera_video_deinit();

    ESP_LOGI(TAG, "USB camera task stopped");
    return ESP_OK;
}

/**
 * @brief Get current USB camera FPS
 */
float get_uvc_camera_fps(void)
{
    return current_uvc_fps;
}
