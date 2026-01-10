set(html_files "frontend_gzipped/index.html.gz"
               "frontend_gzipped/loading.jpg.gz"
               "frontend_gzipped/favicon.ico.gz"
               "frontend_gzipped/assets/index.js.gz"
               "frontend_gzipped/assets/index.css.gz")

idf_component_register(SRCS "camera_task.c" "uvc_camera_task.c" "web_server.c" "main.c"
                       INCLUDE_DIRS "."
                       EMBED_TXTFILES ${html_files}
                       REQUIRES esp_psram 
                                esp_timer 
                                esp_driver_i2c
                                esp_driver_cam
                                esp_driver_isp
                                esp_eth
                                esp_netif
                                esp_event
                                driver
                                esp_video
                                usb
                                espressif__usb_host_uvc
                                espressif__esp_cam_sensor
                                espressif__esp_sccb_intf
                                esp_h264
                                esp_http_server
                                json
                                mdns
                                lwip
                                example_video_common)
