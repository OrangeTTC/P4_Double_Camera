# The following five lines of boilerplate have to be in your project's
# CMakeLists in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.16)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# "Trim" the build. Include the minimal set of components, main, and anything it depends on.
# Add esp_psram for PSRAM support and esp-video components
set(EXTRA_COMPONENT_DIRS "$ENV{IDF_PATH}/components/esp_psram"
                         "${CMAKE_CURRENT_LIST_DIR}/esp-video-components-master/esp_video"
                         "${CMAKE_CURRENT_LIST_DIR}/esp-h264-component-master/esp_h264")
idf_build_set_property(MINIMAL_BUILD OFF)

# Ensure required components are included
set(COMPONENTS main esp_eth esp_netif esp_event esp_video mdns esp_driver_jpeg)

project(Camera_P4_Orange)
