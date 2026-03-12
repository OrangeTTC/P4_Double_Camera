# ESP32-P4 USB摄像头驱动 - 使用说明

## 概述

重构后的USB摄像头驱动，支持USB 3.0/2.0自动协商，可获取YUV422或MJPEG数据流并输出实时帧率统计。

## 主要特性

✅ **USB 3.0/2.0 支持** - 自动降速协商  
✅ **ESP Video Device API** - 使用ESP-IDF原生视频接口  
✅ **多格式支持** - YUYV (YUV422), MJPEG, NV12  
✅ **完整的USB设备检测** - 枚举所有USB设备和接口  
✅ **智能错误恢复** - 自动重连和流重启  
✅ **详细FPS统计** - 每5秒输出帧率、带宽、帧大小  
✅ **数据验证** - MJPEG魔术字节检查，YUV数据验证  

## 硬件要求

- ESP32-P4 开发板
- USB 3.0/2.0 UVC摄像头
- 确保USB供电充足（USB 3.0可能需要外部供电）

## 配置要求

### 1. menuconfig配置

确保以下组件已启用：

```
Component config → ESP Video → 
  [*] Enable USB Video Device Support
  (1) Maximum number of USB UVC devices
```

### 2. main.c初始化

在`app_main()`中先初始化video子系统：

```c
#include "esp_video_init.h"

void app_main(void)
{
    // 初始化video子系统（在启动USB摄像头任务之前）
    esp_err_t ret = esp_video_init();
    if (ret != ESP_OK) {
        ESP_LOGE("main", "Failed to init video: %s", esp_err_to_name(ret));
    }
    
    // 启动USB摄像头任务
    usb_cam_task_start();
}
```

## 使用方法

### 启动摄像头

```c
#include "usb_cam_task.h"

// 启动USB摄像头采集任务
esp_err_t ret = usb_cam_task_start();
if (ret == ESP_OK) {
    ESP_LOGI(TAG, "USB camera started");
}
```

### 获取实时FPS

```c
float fps = get_usb_camera_fps();
ESP_LOGI(TAG, "Current FPS: %.2f", fps);
```

### 检查运行状态

```c
if (is_usb_camera_running()) {
    ESP_LOGI(TAG, "Camera is streaming");
}
```

## 日志输出说明

### 正常启动日志

```
I (1234) usb_cam: Starting USB camera task (USB 3.0/2.0 auto-detect)
I (1235) usb_cam: USB camera task created successfully
I (1236) usb_cam: USB camera task started (core=0)
I (1237) usb_cam: Starting USB host...
I (1238) usb_cam: Initializing video subsystem...
I (1239) usb_cam: Waiting 3000 ms for USB camera enumeration...
I (4240) usb_cam: Scanning for USB devices...
I (4241) usb_cam: Found 1 USB device(s)
I (4242) usb_cam:   Device 0 address: 3
```

### USB设备信息

```
I (4250) usb_cam: ========== USB Device Information ==========
I (4251) usb_cam: VID: 0x046D, PID: 0x0825
I (4252) usb_cam: Class: 0xEF, SubClass: 0x02, Protocol: 0x01
I (4253) usb_cam: bcdUSB: 0x0300 (USB 3.0)
I (4254) usb_cam: bNumInterfaces: 4
I (4255) usb_cam:   Interface 0:
I (4256) usb_cam:     Class: 0x0E, SubClass: 0x01, Protocol: 0x00, Endpoints: 1
I (4257) usb_cam:     -> Video Class Interface (UVC)
I (4258) usb_cam:        SubClass: Video Control
I (4259) usb_cam:   Interface 1:
I (4260) usb_cam:     Class: 0x0E, SubClass: 0x02, Protocol: 0x00, Endpoints: 1
I (4261) usb_cam:     -> Video Class Interface (UVC)
I (4262) usb_cam:        SubClass: Video Streaming
```

### 格式枚举

```
I (4300) usb_cam: Supported video formats:
I (4301) usb_cam:   [0] Motion-JPEG (MJPG) 0x47504A4D
I (4302) usb_cam:   [1] YUYV 4:2:2 (YUYV) 0x56595559
I (4303) usb_cam:   [2] NV12 (NV12) 0x3231564E
```

### FPS统计输出

```
I (9400) usb_cam: ═══ USB Camera Stats (5.0s) ═══
I (9401) usb_cam:   FPS:        30.00
I (9402) usb_cam:   Bandwidth:  12345.6 kbps
I (9403) usb_cam:   Frame size: 102.4 KB avg
I (9404) usb_cam:   Total:      150 frames, 15.00 MB
```

## 故障排查

### 问题1: 没有检测到USB设备

**症状：**
```
W (4241) usb_cam: No USB devices detected yet (this may be normal)
W (6242) usb_cam: No USB camera found, retrying in 2 seconds...
```

**解决方案：**
1. 检查USB硬件连接
2. 确认USB供电（3.0设备可能需要外部供电）
3. 尝试USB 2.0摄像头
4. 增加等待时间：修改 `USB_ENUM_WAIT_MS` 到 5000

### 问题2: 设备打开失败

**症状：**
```
E (4500) usb_cam: Failed to open USB camera device
```

**解决方案：**
1. 确认 `esp_video_init()` 在 main.c 中已调用
2. 检查 menuconfig 中 USB Video 支持已启用
3. 查看是否有其他任务占用了video设备

### 问题3: VIDIOC_DQBUF超时

**症状：**
```
W (6500) usb_cam: Timeout waiting for frame (2000 ms)
```

**解决方案：**
1. 检查USB带宽是否足够
2. USB 3.0降速到USB 2.0可能需要更多初始化时间
3. 尝试降低分辨率或使用MJPEG格式
4. 增加 `DEQUEUE_TIMEOUT_MS`

### 问题4: 帧数据无效

**症状：**
```
W (7000) usb_cam: Frame[15] MJPEG len=1024, INVALID header: 00 00
```

**解决方案：**
1. 可能是缓冲区配置问题，尝试增加 `BUFFER_COUNT` 到 6
2. 检查内存是否充足
3. 尝试切换到YUYV格式

## 性能优化建议

### 1. 任务优先级调整

默认优先级为5，可根据需求调整：
```c
// 在 usb_cam_task_start() 中修改
xTaskCreate(..., 
    7,  // 更高优先级用于实时性能
    ...);
```

### 2. 缓冲区数量

USB 3.0高速摄像头建议使用6-8个缓冲区：
```c
#define BUFFER_COUNT 6  // 在文件顶部修改
```

### 3. 分辨率和格式选择

- **低带宽**: 使用MJPEG压缩格式，降低分辨率
- **高质量**: 使用YUYV格式，确保USB 3.0连接
- **平衡**: 1280x720 MJPEG @ 30fps

## API参考

### usb_cam_task_start()

启动USB摄像头采集任务。

**返回值:**
- `ESP_OK`: 成功
- `ESP_FAIL`: 失败

### get_usb_camera_fps()

获取当前帧率。

**返回值:**
- `float`: 当前FPS（0.0表示未在流式传输）

### is_usb_camera_running()

检查摄像头是否正在运行。

**返回值:**
- `true`: 正在流式传输
- `false`: 未运行

## 兼容性

- ESP-IDF: v5.1+
- ESP32-P4
- USB UVC 1.0/1.1/1.5 摄像头
- 格式: YUYV, MJPEG, NV12

## 更新日志

**2026-02-09** - 重大重构
- 添加ESP Video Device API支持
- 实现完整USB设备枚举和信息显示
- 增强错误处理和自动恢复
- 添加详细的FPS和带宽统计
- 支持USB 3.0自动降速
- MJPEG数据验证
- 改进日志输出

## 技术支持

如有问题，请检查：
1. ESP-IDF版本兼容性
2. menuconfig配置
3. USB硬件连接和供电
4. 日志输出中的错误信息
