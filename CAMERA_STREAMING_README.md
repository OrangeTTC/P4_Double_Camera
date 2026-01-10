# ESP32-P4 Camera Streaming with FPS Monitoring

This project implements MIPI CSI camera streaming with real-time FPS monitoring based on the esp-video capture_stream example.

## Features

- **MIPI CSI Camera Support**: OV5647 camera sensor via MIPI CSI interface
- **Real-time Streaming**: Continuous video frame capture with V4L2 interface
- **FPS Monitoring**: Real-time frames-per-second calculation and reporting
- **Stream Statistics**: Frame size and total frame count tracking
- **Ethernet PoE**: Network connectivity via IP101GRI PHY

## Camera Configuration

### Video Device Settings
- **Device**: MIPI CSI (`/dev/video/csi0`)
- **Resolution**: 640x480
- **Pixel Format**: RGB565
- **Buffer Count**: 2 (double buffering)
- **Memory Type**: MMAP (Memory-mapped buffers)

### Pin Configuration
- **I2C SDA**: GPIO 7
- **I2C SCL**: GPIO 8
- **I2C Frequency**: 100 kHz

## Implementation Details

### Camera Task (`camera_task.c`)

The camera task implements a streaming loop that:

1. **Initializes** the video device using `esp_video_init()`
2. **Opens** the camera device file descriptor
3. **Configures** capture format and buffers using V4L2 ioctls
4. **Starts** streaming with `VIDIOC_STREAMON`
5. **Captures** frames continuously in a loop:
   - Dequeues buffers with `VIDIOC_DQBUF`
   - Processes frame data
   - Calculates FPS every second
   - Re-queues buffers with `VIDIOC_QBUF`
6. **Stops** streaming gracefully with `VIDIOC_STREAMOFF`

### FPS Calculation

FPS is calculated using ESP32 high-resolution timer:
```c
float fps = frame_count / (elapsed_time_us / 1000000.0f);
```

Statistics are logged every second:
```
[Stream] FPS: 30.0 | Frame Size: 614400 bytes | Total Frames: 150
```

## API Functions

### `start_camera_task()`
Initializes the video device and starts the camera capture task.

**Returns**: `ESP_OK` on success, error code otherwise

### `stop_camera_task()`
Stops the camera capture task and deinitializes the video device.

**Returns**: `ESP_OK` on success, error code otherwise

### `get_camera_fps()`
Returns the current FPS value.

**Returns**: `float` - Current frames per second

## Usage Example

```c
#include "camera_task.h"

void app_main(void)
{
    // Initialize Ethernet (optional)
    eth_init();
    
    // Start camera streaming
    esp_err_t ret = start_camera_task();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start camera");
        return;
    }
    
    // Main loop - monitor FPS
    while (1) {
        float fps = get_camera_fps();
        ESP_LOGI(TAG, "Current FPS: %.1f", fps);
        vTaskDelay(pdMS_TO_TICKS(5000));
    }
}
```

## Building the Project

1. **Set ESP-IDF target**:
   ```bash
   idf.py set-target esp32p4
   ```

2. **Configure the project** (optional):
   ```bash
   idf.py menuconfig
   ```

3. **Build**:
   ```bash
   idf.py build
   ```

4. **Flash and monitor**:
   ```bash
   idf.py flash monitor
   ```

## Expected Output

```
I (1234) camera_task: Camera video device initialized
I (1240) camera_task: Camera capture task started
I (1245) camera_task: Camera device info:
I (1250) camera_task:   Driver:  esp_video_csi
I (1255) camera_task:   Card:    ESP Video CSI
I (1260) camera_task:   Version: 0.1.0
I (1265) camera_task:   Chip ID: 0x5647
I (1270) camera_task: Capture format set:
I (1275) camera_task:   Width:       640
I (1280) camera_task:   Height:      480
I (1285) camera_task:   Pixel Format: 0x50424752
I (1290) camera_task: Camera streaming started
I (2290) camera_task: [Stream] FPS: 30.0 | Frame Size: 614400 bytes | Total Frames: 30
I (3290) camera_task: [Stream] FPS: 30.1 | Frame Size: 614400 bytes | Total Frames: 60
I (4290) camera_task: [Stream] FPS: 29.9 | Frame Size: 614400 bytes | Total Frames: 90
```

## Dependencies

- **ESP-IDF**: >= 5.3.0
- **esp_video**: MIPI CSI/DVP/SPI video device support
- **esp_cam_sensor**: Camera sensor driver (OV5647)
- **esp_sccb_intf**: I2C/SCCB interface for camera configuration

## Reference

This implementation is based on the official ESP-IDF example:
`esp-video-components-master/esp_video/examples/capture_stream`

## Notes

- The camera task runs at priority 5 with 4KB stack
- Double buffering (2 buffers) is used for efficient streaming
- Memory-mapped I/O (MMAP) is used for zero-copy buffer access
- FPS calculation is updated every second for real-time monitoring
- Frame data can be further processed or transmitted over network

## Troubleshooting

### Camera fails to initialize
- Check I2C connections (SDA/SCL pins)
- Verify camera power supply
- Ensure correct camera sensor (OV5647)

### Low FPS or dropped frames
- Increase buffer count (`BUFFER_COUNT`)
- Check PSRAM configuration
- Verify MIPI CSI lane bit rate settings

### Memory allocation failures
- Enable PSRAM in menuconfig
- Increase heap size if needed
- Use PSRAM for buffers with `V4L2_MEMORY_USERPTR`

## License

ESP32-P4 Camera Project
Author: Orange
Date: 2025-12-30
