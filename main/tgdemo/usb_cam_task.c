/*
 * ESP32-P4 USB UVC camera task
 *
 * Why you're seeing:
 *   esp_video_init: Please validate camera config / ESP_ERR_INVALID_ARG
 *
 * Because esp_video_init() is for CSI/DVP camera sensor initialization and
 * REQUIRES a non-NULL esp_video_init_config_t. It is not the correct init path
 * for USB-UVC.
 *
 * This implementation uses the supported `usb_host_uvc` (uvc_host) driver to
 * obtain MJPEG or YUY2 (YUV422) frames and report FPS.
 */

#include "usb_cam_task.h"

#include <string.h>
#include <stdlib.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "freertos/queue.h"

#include "esp_err.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"

#include "bsp/esp-bsp.h"
#include "TgCloudApi.h"
#include "tg_h264_encoder.h"
#include "usb/usb_host.h"
#include "usb/usb_types_ch9.h"
#include "usb/uvc_host.h"

#define FPS_REPORT_PERIOD_S        5

// UVC driver task config (BSP's usb_lib task priority is 10)
#define UVC_DRIVER_TASK_STACK      (4 * 1024)
#define UVC_DRIVER_TASK_PRIO       (11)

// Frame buffers (prefer PSRAM)
// Note: Higher values improve tolerance to scheduling jitter and reduce dropped frames,
// at the cost of additional PSRAM usage.
#define UVC_FRAME_BUFFERS          3
#define UVC_URB_NUM                8
#define UVC_URB_SIZE               (32 * 1024)

// Upper bound for a single frame buffer allocation (safety clamp)
#define UVC_MAX_FRAME_SIZE         (4 * 1024 * 1024)

// How long we wait for camera presence before retry
#define UVC_OPEN_RETRY_MS          2000

// Core affinity (Plan A): put UVC driver on Core 0, app control task on Core 1.
// Fallback to no affinity on single-core builds.
#if (portNUM_PROCESSORS > 1)
#define UVC_DRIVER_CORE_ID         1
#define USB_CAM_TASK_CORE_ID       1
#else
#define UVC_DRIVER_CORE_ID         tskNO_AFFINITY
#define USB_CAM_TASK_CORE_ID       tskNO_AFFINITY
#endif

// Default target capture size (actual target may be set at runtime by MIPI probe)
#define TARGET_W                   640
#define TARGET_H                   480
#define TARGET_FPS                 30


static const char *TAG = "usb_cam";

static volatile float current_fps = 0.0f;
static volatile bool camera_running = false;

static SemaphoreHandle_t s_device_ready_sem;
static uint8_t s_dev_addr;
static uint8_t s_stream_index;
static uvc_host_frame_info_t *s_frame_info_list;
static size_t s_frame_info_list_size;

static uvc_host_stream_hdl_t s_stream;

static usb_host_client_handle_t s_diag_client_hdl;


static void usb_diag_client_event_cb(const usb_host_client_event_msg_t *event_msg, void *arg)
{
    (void)event_msg;
    (void)arg;
}

static void usb_dump_device_desc(uint8_t dev_addr)
{
    if (!s_diag_client_hdl) {
        return;
    }

    usb_device_handle_t dev_hdl = NULL;
    esp_err_t err = usb_host_device_open(s_diag_client_hdl, dev_addr, &dev_hdl);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "usb_host_device_open(addr=%u) failed: %s", (unsigned)dev_addr, esp_err_to_name(err));
        return;
    }

    const usb_device_desc_t *dev_desc = NULL;
    err = usb_host_get_device_descriptor(dev_hdl, &dev_desc);
    if (err == ESP_OK && dev_desc) {
        ESP_LOGI(TAG, "USB dev_addr=%u VID:PID=%04x:%04x class=0x%02x subclass=0x%02x proto=0x%02x",
                 (unsigned)dev_addr,
                 (unsigned)dev_desc->idVendor,
                 (unsigned)dev_desc->idProduct,
                 (unsigned)dev_desc->bDeviceClass,
                 (unsigned)dev_desc->bDeviceSubClass,
                 (unsigned)dev_desc->bDeviceProtocol);

        if (dev_desc->bDeviceClass == 0x09) {
            ESP_LOGW(TAG, "dev_addr=%u is a USB HUB (class 0x09), not a camera.", (unsigned)dev_addr);
            ESP_LOGW(TAG, "If your camera is connected behind this hub/adapter, it may not enumerate (power / hub support). Try direct OTG cable or a self-powered hub.");
        }
    } else {
        ESP_LOGW(TAG, "usb_host_get_device_descriptor failed: %s", esp_err_to_name(err));
    }

    const usb_config_desc_t *cfg_desc = NULL;
    err = usb_host_get_active_config_descriptor(dev_hdl, &cfg_desc);
    if (err == ESP_OK && cfg_desc) {
        ESP_LOGI(TAG, "Active config: wTotalLength=%u bNumInterfaces=%u",
                 (unsigned)cfg_desc->wTotalLength, (unsigned)cfg_desc->bNumInterfaces);

        const uint8_t *p = (const uint8_t *)cfg_desc;
        int total = (int)cfg_desc->wTotalLength;
        int off = 0;
        int current_intf = -1;
        int current_alt = -1;
        while (off + 2 <= total) {
            uint8_t len = p[off + 0];
            uint8_t type = p[off + 1];
            if (len == 0 || (off + len) > total) {
                break;
            }
            if (type == USB_B_DESCRIPTOR_TYPE_INTERFACE && len >= sizeof(usb_intf_desc_t)) {
                const usb_intf_desc_t *intf = (const usb_intf_desc_t *)(p + off);
                current_intf = intf->bInterfaceNumber;
                current_alt = intf->bAlternateSetting;
                ESP_LOGI(TAG, "  IF num=%u alt=%u class=0x%02x sub=0x%02x proto=0x%02x eps=%u",
                         (unsigned)intf->bInterfaceNumber,
                         (unsigned)intf->bAlternateSetting,
                         (unsigned)intf->bInterfaceClass,
                         (unsigned)intf->bInterfaceSubClass,
                         (unsigned)intf->bInterfaceProtocol,
                         (unsigned)intf->bNumEndpoints);
            } else if (type == USB_B_DESCRIPTOR_TYPE_ENDPOINT && len >= sizeof(usb_ep_desc_t)) {
                const usb_ep_desc_t *ep = (const usb_ep_desc_t *)(p + off);
                uint8_t ep_type = (ep->bmAttributes & USB_BM_ATTRIBUTES_XFERTYPE_MASK);
                const char *type_str = (ep_type == USB_BM_ATTRIBUTES_XFER_ISOC) ? "ISOC" :
                                       (ep_type == USB_BM_ATTRIBUTES_XFER_BULK) ? "BULK" :
                                       (ep_type == USB_BM_ATTRIBUTES_XFER_INT)  ? "INT"  :
                                       (ep_type == USB_BM_ATTRIBUTES_XFER_CONTROL) ? "CTRL" : "?";
                ESP_LOGI(TAG, "    EP if=%d alt=%d addr=0x%02x attr=0x%02x(%s) mps=%u interval=%u",
                         current_intf, current_alt,
                         (unsigned)ep->bEndpointAddress,
                         (unsigned)ep->bmAttributes,
                         type_str,
                         (unsigned)ep->wMaxPacketSize,
                         (unsigned)ep->bInterval);
            }
            off += len;
        }
    } else {
        ESP_LOGW(TAG, "usb_host_get_active_config_descriptor failed: %s", esp_err_to_name(err));
    }

    (void)usb_host_device_close(s_diag_client_hdl, dev_hdl);
}

static const char *UVC_FMT_STR[] = {
    "DEFAULT",
    "MJPEG",
    "YUY2",
    "H264",
    "H265",
};

static inline bool has_start_code_4b(const uint8_t *p, size_t len)
{
    return (p && len >= 4 && p[0] == 0x00 && p[1] == 0x00 && p[2] == 0x00 && p[3] == 0x01);
}

static inline bool has_start_code_3b(const uint8_t *p, size_t len)
{
    return (p && len >= 3 && p[0] == 0x00 && p[1] == 0x00 && p[2] == 0x01);
}

static float dwinterval_to_fps(uint32_t dwFrameInterval)
{
    return (dwFrameInterval != 0) ? (10000000.0f / (float)dwFrameInterval) : 0.0f;
}


static size_t calc_frame_buffer_size(const uvc_host_stream_format_t *fmt)
{
    if (!fmt || fmt->h_res == 0 || fmt->v_res == 0) {
        return 0;
    }

    uint64_t pixels = (uint64_t)fmt->h_res * (uint64_t)fmt->v_res;
    uint64_t size;

    switch (fmt->format) {
    case UVC_VS_FORMAT_YUY2:
        // YUY2 (YUV422) is 16bpp
        size = pixels * 2ULL;
        break;
    case UVC_VS_FORMAT_MJPEG:
        // MJPEG is compressed; allocate a conservative upper bound (~1 byte/pixel)
        size = pixels;
        break;
    default:
        // Fallback: assume 16bpp
        size = pixels * 2ULL;
        break;
    }

    if (size == 0) {
        return 0;
    }
    if (size > (uint64_t)UVC_MAX_FRAME_SIZE) {
        size = (uint64_t)UVC_MAX_FRAME_SIZE;
    }
    return (size_t)size;
}

static bool frame_callback(const uvc_host_frame_t *frame, void *user_ctx)
{
    (void)user_ctx;
    if (!frame || !frame->data) {
        return true;
    }

    // Best path for 800x600: if camera outputs H264 natively, forward it.
    if (frame->vs_format.format == UVC_VS_FORMAT_H264 && frame->data_len > 0) {
        const uint8_t *send_ptr = frame->data;
        uint32_t send_len = (uint32_t)frame->data_len;

        static uint8_t *s_repack = NULL;
        static uint32_t s_repack_cap = 0;

        if (!has_start_code_4b(send_ptr, send_len)) {
            const uint8_t sc4[4] = {0x00, 0x00, 0x00, 0x01};
            uint32_t payload_off = has_start_code_3b(send_ptr, send_len) ? 3 : 0;
            const uint32_t need = 4 + (send_len - payload_off);

            if (!s_repack || s_repack_cap < need) {
                if (s_repack) {
                    heap_caps_free(s_repack);
                    s_repack = NULL;
                    s_repack_cap = 0;
                }
                s_repack = (uint8_t *)heap_caps_malloc(need, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
                if (s_repack) {
                    s_repack_cap = need;
                }
            }

            if (s_repack) {
                memcpy(s_repack, sc4, sizeof(sc4));
                memcpy(s_repack + 4, send_ptr + payload_off, send_len - payload_off);
                send_ptr = s_repack;
                send_len = need;
            }
        }

        uint32_t ts_ms = (uint32_t)(esp_timer_get_time() / 1000ULL);
        int sret = TciSendFrameEx(0, 0, TCMEDIA_VIDEO_H264, send_ptr, (int)send_len, ts_ms, 0);
        if (sret < 0) {
            ESP_LOGW(TAG, "TciSendFrameEx(UVC H264) failed: %d", sret);
        }
        return true;
    }

    // For YUY2: copy into a small double buffer and let the encoder task do HW H264.
    if (frame->vs_format.format == UVC_VS_FORMAT_YUY2) {
        uint16_t target_w = 0;
        uint16_t target_h = 0;
        tg_h264_encoder_get_target(&target_w, &target_h, NULL, NULL);
        if (target_w == 0 || target_h == 0) {
            target_w = TARGET_W;
            target_h = TARGET_H;
        }

        const uint16_t w = frame->vs_format.h_res;
        const uint16_t h = frame->vs_format.v_res;
        const size_t need = (size_t)w * (size_t)h * 2U;

        if (w == target_w && h == target_h && frame->data_len >= need) {
            const uint32_t ts_ms = (uint32_t)(esp_timer_get_time() / 1000ULL);
            (void)tg_h264_encoder_submit(TG_SRC_UVC, TG_IN_FMT_YUY2, frame->data, frame->data_len, w, h, ts_ms);
        }
    }

    // For MJPEG: treat as JPEG bitstream; trim potential padding bytes and send to TgCloud as JPEG (fallback)
    if (frame->vs_format.format == UVC_VS_FORMAT_MJPEG && frame->data_len > 0) {
        int send_len = (int)frame->data_len;
        if (send_len > 80) {
            for (; send_len > 80; send_len--) {
                if (frame->data[send_len - 2] == 0xFF && frame->data[send_len - 1] == 0xD9) {
                    break;
                }
            }
        }

        uint32_t ts_ms = (uint32_t)(esp_timer_get_time() / 1000ULL);
        // channel=0 stream=0 for USB fallback JPEG
        int sret = TciSendFrameEx(0, 0, TCMEDIA_VIDEO_JPEG, frame->data, send_len, ts_ms, 1);
        if (sret < 0) {
            ESP_LOGW(TAG, "TciSendFrameEx(JPEG) failed: %d", sret);
        }
    }

    static int64_t window_start_us;
    static uint32_t frames;
    static uint64_t bytes;

    int64_t now_us = esp_timer_get_time();
    if (window_start_us == 0) {
        window_start_us = now_us;
    }

    frames++;
    bytes += frame->data_len;

    // Quick validation: MJPEG should start with FF D8
    if (frame->vs_format.format == UVC_VS_FORMAT_MJPEG && frame->data_len >= 2) {
        if (!(frame->data[0] == 0xFF && frame->data[1] == 0xD8)) {
            ESP_LOGW(TAG, "MJPEG frame header invalid: %02X %02X (len=%u)", frame->data[0], frame->data[1], (unsigned)frame->data_len);
        }
    }

    int64_t elapsed_us = now_us - window_start_us;
    if (elapsed_us >= (int64_t)FPS_REPORT_PERIOD_S * 1000000LL) {
        float elapsed_s = (float)elapsed_us / 1000000.0f;
        float fps = (elapsed_s > 0.0f) ? ((float)frames / elapsed_s) : 0.0f;
        float kbps = (elapsed_s > 0.0f) ? ((float)bytes * 8.0f / elapsed_s / 1000.0f) : 0.0f;
        float avg_kb = (frames > 0) ? ((float)bytes / (float)frames / 1024.0f) : 0.0f;

        current_fps = fps;

        const int fmt = (int)frame->vs_format.format;
        const char *fmt_str = (fmt >= 0 && fmt < (int)(sizeof(UVC_FMT_STR) / sizeof(UVC_FMT_STR[0]))) ? UVC_FMT_STR[fmt] : "?";
        ESP_LOGI(TAG, "UVC %s %ux%u @%.1f fps | now=%.2f fps | in=%.1f kbps | avg=%.1f KB",
                 fmt_str,
                 (unsigned)frame->vs_format.h_res,
                 (unsigned)frame->vs_format.v_res,
                 (double)frame->vs_format.fps,
                 (double)fps,
                 (double)kbps,
                 (double)avg_kb);

        frames = 0;
        bytes = 0;
        window_start_us = now_us;
    }

    // Return true => we processed it, driver can recycle frame internally
    return true;
}

static void stream_event_callback(const uvc_host_stream_event_data_t *event, void *user_ctx)
{
    (void)user_ctx;
    if (!event) {
        return;
    }

    switch (event->type) {
    case UVC_HOST_TRANSFER_ERROR:
        ESP_LOGE(TAG, "UVC transfer error: %s", esp_err_to_name(event->transfer_error.error));
        break;
    case UVC_HOST_DEVICE_DISCONNECTED:
        ESP_LOGW(TAG, "UVC device disconnected");
        camera_running = false;
        if (event->device_disconnected.stream_hdl) {
            (void)uvc_host_stream_close(event->device_disconnected.stream_hdl);
        }
        s_stream = NULL;
        break;
    case UVC_HOST_FRAME_BUFFER_OVERFLOW:
        ESP_LOGW(TAG, "UVC frame buffer overflow (increase frame_size/buffers)");
        break;
    case UVC_HOST_FRAME_BUFFER_UNDERFLOW:
        ESP_LOGW(TAG, "UVC frame buffer underflow (processing too slow)");
        break;
#ifdef UVC_HOST_SUSPEND_RESUME_API_SUPPORTED
    case UVC_HOST_DEVICE_SUSPENDED:
        ESP_LOGW(TAG, "UVC device suspended");
        break;
    case UVC_HOST_DEVICE_RESUMED:
        ESP_LOGI(TAG, "UVC device resumed");
        break;
#endif
    default:
        break;
    }
}

static void uvc_driver_event_cb(const uvc_host_driver_event_data_t *event, void *user_ctx)
{
    (void)user_ctx;
    if (!event) {
        return;
    }

    if (event->type != UVC_HOST_DRIVER_EVENT_DEVICE_CONNECTED) {
        return;
    }

    // Only keep the first camera
    if (s_frame_info_list != NULL) {
        ESP_LOGW(TAG, "Another UVC device connected (ignored)");
        return;
    }

    s_dev_addr = event->device_connected.dev_addr;
    s_stream_index = event->device_connected.uvc_stream_index;
    s_frame_info_list_size = event->device_connected.frame_info_num;

    ESP_LOGI(TAG, "UVC device connected: addr=%u stream_index=%u formats=%u",
             (unsigned)s_dev_addr, (unsigned)s_stream_index, (unsigned)s_frame_info_list_size);

    if (s_frame_info_list_size > 0) {
        s_frame_info_list = calloc(s_frame_info_list_size, sizeof(uvc_host_frame_info_t));
        if (s_frame_info_list) {
            (void)uvc_host_get_frame_list(s_dev_addr, s_stream_index, (uvc_host_frame_info_t (*)[])s_frame_info_list, &s_frame_info_list_size);
            for (size_t i = 0; i < s_frame_info_list_size; i++) {
                int fmt = (int)s_frame_info_list[i].format;
                const char *fmt_str = (fmt >= 0 && fmt < (int)(sizeof(UVC_FMT_STR) / sizeof(UVC_FMT_STR[0]))) ? UVC_FMT_STR[fmt] : "?";
                ESP_LOGI(TAG, "  [%u] %s %ux%u @%.1f", (unsigned)i, fmt_str,
                         (unsigned)s_frame_info_list[i].h_res,
                         (unsigned)s_frame_info_list[i].v_res,
                         (double)dwinterval_to_fps(s_frame_info_list[i].default_interval));
            }
        }
    }

    if (s_device_ready_sem) {
        xSemaphoreGive(s_device_ready_sem);
    }
}

static bool select_preferred_format(uvc_host_stream_format_t *out)
{
    if (!out) {
        return false;
    }

    // For large resolutions, prefer compressed formats first to avoid USB2 isoch bandwidth limits.
    uint16_t target_w = 0;
    uint16_t target_h = 0;
    tg_h264_encoder_get_target(&target_w, &target_h, NULL, NULL);
    if (target_w == 0 || target_h == 0) {
        target_w = TARGET_W;
        target_h = TARGET_H;
    }

    // 1) Native H264 at target size
    bool found_target = false;
    float best_target_fps = 0.0f;
    for (size_t i = 0; i < s_frame_info_list_size; i++) {
        if (!s_frame_info_list) {
            break;
        }
        if (s_frame_info_list[i].format != UVC_VS_FORMAT_H264) {
            continue;
        }
        if (s_frame_info_list[i].h_res != target_w || s_frame_info_list[i].v_res != target_h) {
            continue;
        }
        float fps = dwinterval_to_fps(s_frame_info_list[i].default_interval);
        if (!found_target || fps > best_target_fps) {
            found_target = true;
            best_target_fps = fps;
            out->format = UVC_VS_FORMAT_H264;
            out->h_res = s_frame_info_list[i].h_res;
            out->v_res = s_frame_info_list[i].v_res;
            out->fps = fps;
        }
    }
    if (found_target) {
        return true;
    }

    // 2) MJPEG at target size
    found_target = false;
    best_target_fps = 0.0f;
    for (size_t i = 0; i < s_frame_info_list_size; i++) {
        if (!s_frame_info_list) {
            break;
        }
        if (s_frame_info_list[i].format != UVC_VS_FORMAT_MJPEG) {
            continue;
        }
        if (s_frame_info_list[i].h_res != target_w || s_frame_info_list[i].v_res != target_h) {
            continue;
        }
        float fps = dwinterval_to_fps(s_frame_info_list[i].default_interval);
        if (!found_target || fps > best_target_fps) {
            found_target = true;
            best_target_fps = fps;
            out->format = UVC_VS_FORMAT_MJPEG;
            out->h_res = s_frame_info_list[i].h_res;
            out->v_res = s_frame_info_list[i].v_res;
            out->fps = fps;
        }
    }
    if (found_target) {
        return true;
    }

    // 3) YUY2 at target size (may still fail at 800x600 if fps is high)
    found_target = false;
    best_target_fps = 0.0f;
    for (size_t i = 0; i < s_frame_info_list_size; i++) {
        if (!s_frame_info_list) {
            break;
        }
        if (s_frame_info_list[i].format != UVC_VS_FORMAT_YUY2) {
            continue;
        }
        if (s_frame_info_list[i].h_res != target_w || s_frame_info_list[i].v_res != target_h) {
            continue;
        }
        float fps = dwinterval_to_fps(s_frame_info_list[i].default_interval);
        if (!found_target || fps > best_target_fps) {
            found_target = true;
            best_target_fps = fps;
            out->format = UVC_VS_FORMAT_YUY2;
            out->h_res = s_frame_info_list[i].h_res;
            out->v_res = s_frame_info_list[i].v_res;
            out->fps = fps;
        }
    }
    if (found_target) {
        return true;
    }

    // Fallback preference: MJPEG first (easy to forward as JPEG), then YUY2
    const enum uvc_host_stream_format preferred[] = { UVC_VS_FORMAT_MJPEG, UVC_VS_FORMAT_YUY2 };
    for (size_t p = 0; p < sizeof(preferred) / sizeof(preferred[0]); p++) {
        for (size_t i = 0; i < s_frame_info_list_size; i++) {
            if (s_frame_info_list && s_frame_info_list[i].format == preferred[p]) {
                out->format = preferred[p];
                out->h_res = s_frame_info_list[i].h_res;
                out->v_res = s_frame_info_list[i].v_res;
                out->fps = dwinterval_to_fps(s_frame_info_list[i].default_interval);
                return true;
            }
        }
    }

    // Fallback: first advertised mode
    if (s_frame_info_list && s_frame_info_list_size > 0) {
        out->format = s_frame_info_list[0].format;
        out->h_res = s_frame_info_list[0].h_res;
        out->v_res = s_frame_info_list[0].v_res;
        out->fps = dwinterval_to_fps(s_frame_info_list[0].default_interval);
        return true;
    }

    return false;
}

static void log_uvc_mode_list(void)
{
    if (!s_frame_info_list || s_frame_info_list_size == 0) {
        return;
    }
    for (size_t i = 0; i < s_frame_info_list_size; i++) {
        int fmt = (int)s_frame_info_list[i].format;
        const char *fmt_str = (fmt >= 0 && fmt < (int)(sizeof(UVC_FMT_STR) / sizeof(UVC_FMT_STR[0]))) ? UVC_FMT_STR[fmt] : "?";
        ESP_LOGI(TAG, "  [%u] %s %ux%u @%.1f", (unsigned)i, fmt_str,
                 (unsigned)s_frame_info_list[i].h_res,
                 (unsigned)s_frame_info_list[i].v_res,
                 (double)dwinterval_to_fps(s_frame_info_list[i].default_interval));
    }
}

static bool try_detect_uvc_by_polling(void)
{
    // Enumerate USB devices at host level, then probe each for UVC descriptors
    uint8_t dev_addr_list[16] = {0};
    int num_devices = 0;
    esp_err_t err = usb_host_device_addr_list_fill(sizeof(dev_addr_list), dev_addr_list, &num_devices);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "usb_host_device_addr_list_fill failed: %s", esp_err_to_name(err));
        return false;
    }
    if (num_devices <= 0) {
        return false;
    }

    ESP_LOGI(TAG, "USB enumerated devices: %d", num_devices);
    for (int i = 0; i < num_devices && i < (int)sizeof(dev_addr_list); i++) {
        uint8_t addr = dev_addr_list[i];
        if (addr == 0) {
            continue;
        }
        size_t frame_num = 0;
        err = uvc_host_get_frame_list(addr, 0, NULL, &frame_num);
        if (err == ESP_OK && frame_num > 0) {
            ESP_LOGI(TAG, "UVC device detected by polling: dev_addr=%u, modes=%u", (unsigned)addr, (unsigned)frame_num);

            s_dev_addr = addr;
            s_stream_index = 0;
            s_frame_info_list_size = frame_num;
            s_frame_info_list = calloc(s_frame_info_list_size, sizeof(uvc_host_frame_info_t));
            if (!s_frame_info_list) {
                ESP_LOGE(TAG, "No memory for frame info list (%u)", (unsigned)s_frame_info_list_size);
                s_frame_info_list_size = 0;
                return false;
            }

            size_t copy_sz = s_frame_info_list_size;
            err = uvc_host_get_frame_list(s_dev_addr, s_stream_index, (uvc_host_frame_info_t (*)[])s_frame_info_list, &copy_sz);
            if (err != ESP_OK) {
                ESP_LOGW(TAG, "uvc_host_get_frame_list (copy) failed: %s", esp_err_to_name(err));
                free(s_frame_info_list);
                s_frame_info_list = NULL;
                s_frame_info_list_size = 0;
                return false;
            }
            s_frame_info_list_size = copy_sz;
            log_uvc_mode_list();
            return true;
        }
        ESP_LOGI(TAG, "  dev_addr=%u not UVC (%s)", (unsigned)addr, esp_err_to_name(err));
        // Dump USB descriptors once per address to help identify what this device actually is
        static uint32_t dumped_mask;
        if (addr < 32 && ((dumped_mask & (1u << addr)) == 0)) {
            dumped_mask |= (1u << addr);
            usb_dump_device_desc(addr);
        }
    }
    return false;
}

static void usb_cam_task(void *arg)
{
    (void)arg;
    ESP_LOGI(TAG, "USB UVC task start (core=%d)", (int)xPortGetCoreID());

    if (!s_device_ready_sem) {
        s_device_ready_sem = xSemaphoreCreateBinary();
    }

    // 1) Start USB host (installs usb_host and creates usb_lib task)
    esp_err_t err = bsp_usb_host_start(BSP_USB_HOST_POWER_MODE_USB_DEV, false);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "bsp_usb_host_start failed: %s", esp_err_to_name(err));
        vTaskDelete(NULL);
        return;
    }

    // Create a tiny USB host client for diagnostics (descriptor dump)
    if (!s_diag_client_hdl) {
        const usb_host_client_config_t client_cfg = {
            .is_synchronous = false,
            .max_num_event_msg = 3,
            .async = {
                .client_event_callback = usb_diag_client_event_cb,
                .callback_arg = NULL,
            },
        };
        err = usb_host_client_register(&client_cfg, &s_diag_client_hdl);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "usb_host_client_register(diag) failed: %s", esp_err_to_name(err));
            s_diag_client_hdl = NULL;
        }
    }

    // 2) Install UVC driver
    ESP_LOGI(TAG, "Installing UVC host driver...");
    const uvc_host_driver_config_t uvc_cfg = {
        .driver_task_stack_size = UVC_DRIVER_TASK_STACK,
        .driver_task_priority = UVC_DRIVER_TASK_PRIO,
        .xCoreID = UVC_DRIVER_CORE_ID,
        .create_background_task = true,
        .event_cb = uvc_driver_event_cb,
        .user_ctx = NULL,
    };
    err = uvc_host_install(&uvc_cfg);
    if (err == ESP_ERR_INVALID_STATE) {
        // Can mean either: already installed OR USB Host not installed
        ESP_LOGW(TAG, "uvc_host_install returned ESP_ERR_INVALID_STATE (already installed OR USB Host not installed)");
    } else if (err != ESP_OK) {
        ESP_LOGE(TAG, "uvc_host_install failed: %s", esp_err_to_name(err));
        vTaskDelete(NULL);
        return;
    }

    while (1) {
        // Wait for UVC device connection callback, but also poll USB device list as fallback.
        ESP_LOGI(TAG, "Waiting for UVC camera connection...");
        for (;;) {
            if (s_frame_info_list && s_frame_info_list_size > 0) {
                break;
            }
            // Try polling-based detection first (also tells us if USB enumeration is happening)
            if (try_detect_uvc_by_polling()) {
                break;
            }
            // If still nothing, wait a bit for async connect event
            if (s_device_ready_sem) {
                (void)xSemaphoreTake(s_device_ready_sem, pdMS_TO_TICKS(2000));
            } else {
                vTaskDelay(pdMS_TO_TICKS(2000));
            }
        }

        if (!s_frame_info_list || s_frame_info_list_size == 0) {
            ESP_LOGW(TAG, "No frame info available yet; retrying");
            vTaskDelay(pdMS_TO_TICKS(UVC_OPEN_RETRY_MS));
            continue;
        }

        uvc_host_stream_format_t fmt = {0};
        if (!select_preferred_format(&fmt)) {
            ESP_LOGW(TAG, "Failed to select a preferred format; retrying");
            vTaskDelay(pdMS_TO_TICKS(UVC_OPEN_RETRY_MS));
            continue;
        }


        ESP_LOGI(TAG, "Opening stream: %s %ux%u @%.1f (dev_addr=%u stream_index=%u)",
                 UVC_FMT_STR[(int)fmt.format], (unsigned)fmt.h_res, (unsigned)fmt.v_res, (double)fmt.fps,
                 (unsigned)s_dev_addr, (unsigned)s_stream_index);

        uvc_host_stream_config_t stream_cfg = {
            .event_cb = stream_event_callback,
            .frame_cb = frame_callback,
            .user_ctx = NULL,
            .usb = {
                .dev_addr = s_dev_addr,
                .vid = UVC_HOST_ANY_VID,
                .pid = UVC_HOST_ANY_PID,
                .uvc_stream_index = s_stream_index,
            },
            .vs_format = fmt,
            .advanced = {
                .number_of_frame_buffers = UVC_FRAME_BUFFERS,
                .frame_size = calc_frame_buffer_size(&fmt),
                .frame_heap_caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT,
                .number_of_urbs = UVC_URB_NUM,
                .urb_size = UVC_URB_SIZE,
                .user_frame_buffers = NULL,
            },
        };

        s_stream = NULL;
        err = uvc_host_stream_open(&stream_cfg, pdMS_TO_TICKS(5000), &s_stream);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "uvc_host_stream_open failed: %s", esp_err_to_name(err));
            vTaskDelay(pdMS_TO_TICKS(UVC_OPEN_RETRY_MS));
            continue;
        }

        err = uvc_host_stream_start(s_stream);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "uvc_host_stream_start failed: %s", esp_err_to_name(err));
            (void)uvc_host_stream_close(s_stream);
            s_stream = NULL;
            vTaskDelay(pdMS_TO_TICKS(UVC_OPEN_RETRY_MS));
            continue;
        }

        camera_running = true;
        ESP_LOGI(TAG, "UVC streaming started");

        // Let callbacks run; we just monitor connection state.
        while (camera_running) {
            vTaskDelay(pdMS_TO_TICKS(200));
        }

        // Cleanup after disconnect/stop
        if (s_stream) {
            (void)uvc_host_stream_stop(s_stream);
            (void)uvc_host_stream_close(s_stream);
            s_stream = NULL;
        }

        // no extra pipeline resources

        if (s_frame_info_list) {
            free(s_frame_info_list);
            s_frame_info_list = NULL;
            s_frame_info_list_size = 0;
        }

        current_fps = 0.0f;
        ESP_LOGI(TAG, "Stream stopped; waiting for reconnect...");
        vTaskDelay(pdMS_TO_TICKS(UVC_OPEN_RETRY_MS));
    }
}

esp_err_t usb_cam_task_start(void)
{
    ESP_LOGI(TAG, "Starting USB UVC camera task");

    BaseType_t ok;
#if (portNUM_PROCESSORS > 1)
    ok = xTaskCreatePinnedToCore(
        usb_cam_task,
        "usb_cam",
        8 * 1024,
        NULL,
        5,
        NULL,
        USB_CAM_TASK_CORE_ID);
#else
    ok = xTaskCreate(
        usb_cam_task,
        "usb_cam",
        8 * 1024,
        NULL,
        5,
        NULL);
#endif

    if (ok != pdPASS) {
        ESP_LOGE(TAG, "Failed to create USB camera task");
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "USB camera task created successfully");
    return ESP_OK;
}

/**
 * @brief Get current USB camera FPS
 */
float get_usb_camera_fps(void)
{
    return current_fps;
}

/**
 * @brief Check if USB camera is running
 */
bool is_usb_camera_running(void)
{
    return camera_running;
}
