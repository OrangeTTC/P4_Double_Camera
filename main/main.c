/*
 * ESP32-P4 Ethernet PoE + MIPI CSI Camera Example
 * - PoE Ethernet with IP101GRI PHY
 * - OV5647 MIPI CSI Camera
 * - USB UVC Camera Support
 * Author: Orange
 * Date: 2025-12-30
 */

#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "esp_system.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_eth.h"
#include "esp_netif.h"
#include "driver/gpio.h"
#include "camera_task.h"
#include "uvc_camera_task.h"
#include "web_server.h"
#include "esp_video_init.h"
#include "lwip/apps/netbiosns.h"

static const char *TAG = "main";

/* Camera selection - Choose which camera to use */
#define USE_MIPI_CSI_CAMERA         1  // Set to 1 to use MIPI CSI camera
#define USE_USB_UVC_CAMERA          1  // Set to 1 to use USB UVC camera

/* Ethernet Pin Configuration for IP101GRI */
#define ETH_PHY_ADDR        1
#define ETH_PHY_RST_GPIO    51
#define ETH_MDC_GPIO        31
#define ETH_MDIO_GPIO       52

/* RMII Pin Configuration */
#define ETH_RMII_TX_EN      49
#define ETH_RMII_TXD0       34
#define ETH_RMII_TXD1       35
#define ETH_RMII_RX_DV      28
#define ETH_RMII_RXD0       29
#define ETH_RMII_RXD1       30
#define ETH_RMII_CLK_IN     50

/* Camera Pin Configuration */
#define CAM_I2C_SDA         7
#define CAM_I2C_SCL         8
#define CAM_XCLK_FREQ_HZ    24000000
#define CAM_LANE_BPS_MBPS   200

/* Event group for network events */
static EventGroupHandle_t eth_event_group;
const int ETH_CONNECTED_BIT = BIT0;
const int ETH_GOT_IP_BIT = BIT1;

/* Global variables */
static esp_netif_t *eth_netif = NULL;
static char ip_address[16] = {0};
static char netmask[16] = {0};
static char gateway[16] = {0};

/** Event handler for Ethernet events */
static void eth_event_handler(void *arg, esp_event_base_t event_base,
                              int32_t event_id, void *event_data)
{
    uint8_t mac_addr[6] = {0};
    esp_eth_handle_t eth_handle = *(esp_eth_handle_t *)event_data;

    switch (event_id) {
    case ETHERNET_EVENT_CONNECTED:
        esp_eth_ioctl(eth_handle, ETH_CMD_G_MAC_ADDR, mac_addr);
        ESP_LOGI(TAG, "Ethernet Link Up");
        ESP_LOGI(TAG, "Ethernet HW Addr %02x:%02x:%02x:%02x:%02x:%02x",
                 mac_addr[0], mac_addr[1], mac_addr[2], mac_addr[3], mac_addr[4], mac_addr[5]);
        xEventGroupSetBits(eth_event_group, ETH_CONNECTED_BIT);
        break;
    case ETHERNET_EVENT_DISCONNECTED:
        ESP_LOGI(TAG, "Ethernet Link Down");
        xEventGroupClearBits(eth_event_group, ETH_CONNECTED_BIT | ETH_GOT_IP_BIT);
        break;
    case ETHERNET_EVENT_START:
        ESP_LOGI(TAG, "Ethernet Started");
        break;
    case ETHERNET_EVENT_STOP:
        ESP_LOGI(TAG, "Ethernet Stopped");
        break;
    default:
        break;
    }
}

/** Event handler for IP events */
static void got_ip_event_handler(void *arg, esp_event_base_t event_base,
                                 int32_t event_id, void *event_data)
{
    ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
    const esp_netif_ip_info_t *ip_info = &event->ip_info;

    snprintf(ip_address, sizeof(ip_address), IPSTR, IP2STR(&ip_info->ip));
    snprintf(netmask, sizeof(netmask), IPSTR, IP2STR(&ip_info->netmask));
    snprintf(gateway, sizeof(gateway), IPSTR, IP2STR(&ip_info->gw));

    ESP_LOGI(TAG, "~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~");
    ESP_LOGI(TAG, "Ethernet Got IP Address");
    ESP_LOGI(TAG, "IP Address:  %s", ip_address);
    ESP_LOGI(TAG, "Netmask:     %s", netmask);
    ESP_LOGI(TAG, "Gateway:     %s", gateway);
    ESP_LOGI(TAG, "~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~");
    
    xEventGroupSetBits(eth_event_group, ETH_GOT_IP_BIT);
}

/**
 * @brief Get the current IP address
 */
const char* eth_get_ip_address(void)
{
    if (strlen(ip_address) > 0) {
        return ip_address;
    }
    return NULL;
}

/**
 * @brief Initialize Ethernet with IP101GRI PHY
 */
esp_err_t eth_init(void)
{
    esp_err_t ret = ESP_OK;

    // Create event group
    eth_event_group = xEventGroupCreate();

    // Initialize TCP/IP network interface
    ESP_ERROR_CHECK(esp_netif_init());
    
    // Create default event loop
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    // Create default network interface for Ethernet
    esp_netif_config_t cfg = ESP_NETIF_DEFAULT_ETH();
    eth_netif = esp_netif_new(&cfg);

    // Init MAC and PHY configs to default
    eth_mac_config_t mac_config = ETH_MAC_DEFAULT_CONFIG();
    eth_phy_config_t phy_config = ETH_PHY_DEFAULT_CONFIG();

    // Update PHY config
    phy_config.phy_addr = ETH_PHY_ADDR;
    phy_config.reset_gpio_num = ETH_PHY_RST_GPIO;

    // Configure RMII interface
    eth_esp32_emac_config_t esp32_emac_config = ETH_ESP32_EMAC_DEFAULT_CONFIG();
    esp32_emac_config.smi_gpio.mdc_num = ETH_MDC_GPIO;
    esp32_emac_config.smi_gpio.mdio_num = ETH_MDIO_GPIO;
    esp32_emac_config.interface = EMAC_DATA_INTERFACE_RMII;
    
    // Set RMII clock mode
    esp32_emac_config.clock_config.rmii.clock_mode = EMAC_CLK_EXT_IN;
    esp32_emac_config.clock_config.rmii.clock_gpio = ETH_RMII_CLK_IN;

    // Create MAC instance
    esp_eth_mac_t *mac = esp_eth_mac_new_esp32(&esp32_emac_config, &mac_config);

    // Create PHY instance for IP101
    esp_eth_phy_t *phy = esp_eth_phy_new_ip101(&phy_config);

    // Install Ethernet driver
    esp_eth_config_t config = ETH_DEFAULT_CONFIG(mac, phy);
    esp_eth_handle_t eth_handle = NULL;
    ret = esp_eth_driver_install(&config, &eth_handle);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Ethernet driver install failed: %s", esp_err_to_name(ret));
        return ret;
    }

    // Attach Ethernet driver to TCP/IP stack
    ret = esp_netif_attach(eth_netif, esp_eth_new_netif_glue(eth_handle));
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Ethernet netif attach failed: %s", esp_err_to_name(ret));
        return ret;
    }

    // Register event handlers
    ESP_ERROR_CHECK(esp_event_handler_register(ETH_EVENT, ESP_EVENT_ANY_ID, &eth_event_handler, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_GOT_IP, &got_ip_event_handler, NULL));

    // Start Ethernet driver
    ret = esp_eth_start(eth_handle);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Ethernet start failed: %s", esp_err_to_name(ret));
        return ret;
    }

    ESP_LOGI(TAG, "Ethernet initialization complete");
    return ESP_OK;
}

/**
 * @brief Wait for Ethernet connection and IP
 */
esp_err_t eth_wait_for_ip(uint32_t timeout_ms)
{
    EventBits_t bits;
    TickType_t ticks_to_wait = (timeout_ms == 0) ? portMAX_DELAY : pdMS_TO_TICKS(timeout_ms);
    
    bits = xEventGroupWaitBits(eth_event_group, 
                               ETH_CONNECTED_BIT | ETH_GOT_IP_BIT,
                               pdFALSE, 
                               pdTRUE, 
                               ticks_to_wait);
    
    if ((bits & (ETH_CONNECTED_BIT | ETH_GOT_IP_BIT)) == (ETH_CONNECTED_BIT | ETH_GOT_IP_BIT)) {
        return ESP_OK;
    } else {
        ESP_LOGW(TAG, "Timeout waiting for IP address");
        return ESP_ERR_TIMEOUT;
    }
}

void app_main(void)
{
    esp_err_t ret;
    
    ESP_LOGI(TAG, "========================================");
    ESP_LOGI(TAG, "  ESP32-P4 PoE + Camera System");
    ESP_LOGI(TAG, "  Ethernet: IP101GRI");
    ESP_LOGI(TAG, "  Camera: OV5647 MIPI CSI");
    ESP_LOGI(TAG, "========================================");
    
    // Print memory info
    ESP_LOGI(TAG, "Free heap: %lu bytes", esp_get_free_heap_size());
    ESP_LOGI(TAG, "Free PSRAM: %lu bytes", heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    
    // ========== Task 0: Initialize Video Subsystem ==========
    ESP_LOGI(TAG, "\n>>> Task 0: Initializing Video Subsystem <<<");
    
#if USE_MIPI_CSI_CAMERA || USE_USB_UVC_CAMERA
    // Configure video devices based on enabled cameras
    esp_video_init_config_t video_config = {0};
    
#if USE_MIPI_CSI_CAMERA
    // MIPI CSI camera configuration
    esp_video_init_csi_config_t csi_config = {
        .sccb_config = {
            .init_sccb = true,
            .i2c_config = {
                .port    = 0,
                .scl_pin = CAM_I2C_SCL,
                .sda_pin = CAM_I2C_SDA,
            },
            .freq = 100000,
        },
        .reset_pin = -1,
        .pwdn_pin  = -1,
    };
    video_config.csi = &csi_config;
#endif

#if USE_USB_UVC_CAMERA
    // USB UVC camera configuration (optimized for USB 3.0 camera on USB 2.0 HS port)
    // Note: USB 3.0 cameras will auto-negotiate to USB 2.0 HS (480Mbps) mode
    esp_video_init_usb_uvc_config_t usb_config = {
        .uvc = {
            .uvc_dev_num = 1,
            .task_stack = 8192,         // Increased stack for USB 3.0 camera
            .task_priority = 7,          // Higher priority for better performance
            .task_affinity = 0,
        },
        .usb = {
            .init_usb_host_lib = true,
            .peripheral_map = 0,
            .task_stack = 8192,         // Increased stack for USB host
            .task_priority = 7,          // Higher priority
            .task_affinity = 0,
        },
    };
    video_config.usb_uvc = &usb_config;
#endif

    // Initialize video subsystem once for all cameras
    ret = esp_video_init(&video_config);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Video subsystem initialization failed: %s", esp_err_to_name(ret));
        return;
    }
    ESP_LOGI(TAG, "Video subsystem initialized successfully");
#endif
    
    // ========== Task 1: Initialize Ethernet ==========
    ESP_LOGI(TAG, "\n>>> Task 1: Initializing Ethernet PoE <<<");
    ret = eth_init();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Ethernet initialization failed!");
        return;
    }
    
    // Wait for IP address
    ESP_LOGI(TAG, "Waiting for Ethernet connection and IP address...");
    ret = eth_wait_for_ip(30000);
    
    if (ret == ESP_OK) {
        const char *ip = eth_get_ip_address();
        ESP_LOGI(TAG, "========================================");
        ESP_LOGI(TAG, "  Ethernet Connected!");
        ESP_LOGI(TAG, "  IP Address: %s", ip);
        ESP_LOGI(TAG, "========================================");
    } else {
        ESP_LOGW(TAG, "Failed to get IP within timeout, continuing anyway...");
    }
    
    
    // ========== Task 3: Initialize Cameras ==========
    // NOTE: Camera initialization is now handled by web_server
    // The camera tasks below are disabled to avoid conflicts
    // The web server will manage camera streaming directly
    
#if 0  // Disabled - web_server manages cameras
#if USE_MIPI_CSI_CAMERA
    ESP_LOGI(TAG, "\n>>> Task 3a: Initializing MIPI CSI Camera <<<");
    ret = start_camera_task();
    if (ret == ESP_OK) {
        ESP_LOGI(TAG, "MIPI CSI camera task started");
    } else {
        ESP_LOGE(TAG, "Failed to start MIPI CSI camera task");
    }
#endif

#if USE_USB_UVC_CAMERA
    ESP_LOGI(TAG, "\n>>> Task 3b: Initializing USB UVC Camera <<<");
    ret = start_uvc_camera_task();
    if (ret == ESP_OK) {
        ESP_LOGI(TAG, "USB UVC camera task started");
    } else {
        ESP_LOGE(TAG, "Failed to start USB UVC camera task");
    }
#endif
#endif  // End of disabled camera tasks

    // ========== Task 4: Initialize mDNS and Web Server ==========
    ESP_LOGI(TAG, "\n>>> Task 4: Initializing Web Server <<<");
    
    // Initialize NetBIOS
    netbiosns_init();
    netbiosns_set_name("esp-camera");
    
    // Initialize mDNS
    ret = init_mdns_service();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to initialize mDNS service");
    }
    
    // Start web camera server
    ret = start_web_camera_server();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start web camera server");
    }
    
    ESP_LOGI(TAG, "\n========================================");
    ESP_LOGI(TAG, "  System Ready!");
    ESP_LOGI(TAG, "  - Ethernet: %s", ip_address);
    ESP_LOGI(TAG, "  - Web Interface: http://%s or http://esp-camera.local", ip_address);
    ESP_LOGI(TAG, "  - Main Page: Port 80");
    ESP_LOGI(TAG, "  - Camera Streams: Port 81, 82");
#if USE_MIPI_CSI_CAMERA
    ESP_LOGI(TAG, "  - MIPI CSI Camera: OV5647");
#endif
#if USE_USB_UVC_CAMERA
    ESP_LOGI(TAG, "  - USB UVC Camera: Enabled");
#endif
    ESP_LOGI(TAG, "========================================\n");
    
    // Main monitoring loop
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(5000));
        
        // Print system status
        EventBits_t bits = xEventGroupGetBits(eth_event_group);
        bool eth_connected = (bits & ETH_GOT_IP_BIT) != 0;
        
#if USE_MIPI_CSI_CAMERA && USE_USB_UVC_CAMERA
        ESP_LOGI(TAG, "[Status] Ethernet: %s | CSI FPS: %.1f | USB FPS: %.1f",
                 eth_connected ? ip_address : "Disconnected",
                 get_camera_fps(),
                 get_uvc_camera_fps());
#elif USE_MIPI_CSI_CAMERA
        ESP_LOGI(TAG, "[Status] Ethernet: %s | CSI FPS: %.1f",
                 eth_connected ? ip_address : "Disconnected",
                 get_camera_fps());
#elif USE_USB_UVC_CAMERA
        ESP_LOGI(TAG, "[Status] Ethernet: %s | USB FPS: %.1f",
                 eth_connected ? ip_address : "Disconnected",
                 get_uvc_camera_fps());
#else
        ESP_LOGI(TAG, "[Status] Ethernet: %s",
                 eth_connected ? ip_address : "Disconnected");
#endif
    }
}
