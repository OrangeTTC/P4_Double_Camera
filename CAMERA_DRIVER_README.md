# OV5647 Camera Driver for ESP32-P4

这是一个基于ESP-IDF 5.5的OV5647 MIPI CSI摄像头驱动任务实现，参考了ESP-IDF的mipi_isp_dsi示例。

## 功能特性

- 支持OV5647摄像头传感器（Raspberry Pi Camera V1）
- MIPI CSI-2接口（2-lane）
- ISP图像处理（RAW8 -> RGB565转换）
- 分辨率：800x640 @ 50fps
- 帧缓冲区分配在PSRAM中
- 完整的初始化、启动、停止、反初始化API

## 硬件要求

- ESP32-P4开发板
- OV5647摄像头模块
- 连接：
  - I2C SDA: GPIO7
  - I2C SCL: GPIO8
  - MIPI CSI数据线：根据ESP32-P4硬件连接

## 软件依赖

- ESP-IDF >= 5.5.0
- esp_cam_sensor 组件
- esp_sccb_intf 组件
- ESP32-P4 PSRAM支持

## 文件说明

### camera_task.h
相机驱动的头文件，定义了公共API接口：

- `camera_ov5647_init()` - 初始化OV5647摄像头
- `camera_start()` - 开始捕获
- `camera_stop()` - 停止捕获
- `camera_get_frame()` - 获取一帧数据
- `camera_deinit()` - 反初始化

### camera_task.c
相机驱动的实现文件，包含：

1. **SCCB接口初始化** - I2C总线配置和SCCB通信
2. **传感器初始化** - OV5647检测和格式配置
3. **CSI控制器初始化** - MIPI CSI-2接口配置
4. **ISP处理器初始化** - 图像信号处理配置
5. **帧缓冲区管理** - PSRAM缓冲区分配和缓存同步
6. **事件回调** - 帧传输回调处理

### main.c
示例主程序，演示如何使用相机驱动：

- 初始化摄像头
- 启动连续捕获
- 循环获取帧数据
- 打印统计信息

## 使用方法

### 1. 基本初始化

```c
#include "camera_task.h"

// 配置相机参数
camera_config_t cam_config = {
    .i2c_sda_io = 7,
    .i2c_scl_io = 8,
    .xclk_freq_hz = 24000000,
    .lane_bit_rate_mbps = 200,
};

// 初始化相机
camera_handle_t cam_handle = {0};
esp_err_t ret = camera_ov5647_init(&cam_config, &cam_handle);
if (ret != ESP_OK) {
    ESP_LOGE(TAG, "Camera init failed");
    return;
}
```

### 2. 开始捕获

```c
// 启动相机
ret = camera_start(&cam_handle);
if (ret != ESP_OK) {
    ESP_LOGE(TAG, "Camera start failed");
    return;
}
```

### 3. 获取帧数据

```c
esp_cam_ctlr_trans_t trans = {0};

while (1) {
    // 获取一帧（超时5000ms）
    ret = camera_get_frame(&cam_handle, &trans, 5000);
    if (ret == ESP_OK) {
        // 处理帧数据
        // trans.buffer: RGB565格式图像数据
        // trans.buflen: 数据大小（800*640*2 = 1024000字节）
        
        uint16_t *pixels = (uint16_t *)trans.buffer;
        // ... 处理像素数据 ...
    }
}
```

### 4. 停止和清理

```c
// 停止相机
camera_stop(&cam_handle);

// 释放资源
camera_deinit(&cam_handle);
```

## 配置说明

### 分辨率配置
在 `camera_task.c` 中修改：
```c
#define CAMERA_HRES    800   // 水平分辨率
#define CAMERA_VRES    640   // 垂直分辨率
```

相应地修改格式字符串：
```c
#define CAMERA_FORMAT_NAME  "MIPI_2lane_24Minput_RAW8_800x640_50fps"
```

支持的格式取决于OV5647传感器驱动中的配置。

### MIPI速率配置
```c
#define MIPI_CSI_LANE_BITRATE_MBPS  200  // 每lane 200 Mbps
```

### I2C配置
```c
#define I2C_MASTER_FREQ_HZ  100000  // 100 KHz
```

## 技术细节

### 数据流程

1. **OV5647传感器** - 输出RAW8格式（Bayer格式）
2. **MIPI CSI接口** - 2-lane传输，200 Mbps per lane
3. **ISP处理器** - RAW8转换为RGB565
4. **DMA传输** - 写入PSRAM帧缓冲区
5. **应用程序** - 读取RGB565格式的图像数据

### 内存布局

- 帧缓冲区大小：800 × 640 × 2 = 1,024,000 字节
- 存储位置：PSRAM（外部SRAM）
- 对齐要求：64字节对齐（缓存行对齐）
- RGB565格式：5位红色 + 6位绿色 + 5位蓝色

### ISP配置

- 时钟频率：80 MHz
- 输入格式：RAW8
- 输出格式：RGB565
- 数据源：CSI接口

## 编译和烧录

```bash
# 配置目标芯片
idf.py set-target esp32p4

# 编译项目
idf.py build

# 烧录
idf.py flash

# 监控输出
idf.py monitor
```

## 预期输出

```
I (xxx) main: === OV5647 Camera Demo ===
I (xxx) main: Free heap: xxxxxx bytes
I (xxx) main: Free PSRAM: xxxxxx bytes
I (xxx) main: Initializing OV5647 camera...
I (xxx) camera_task: Step 1: Initializing SCCB interface
I (xxx) camera_task: Creating I2C bus: SDA=7, SCL=8
I (xxx) camera_task: Creating SCCB interface
I (xxx) camera_task: Step 2: Initializing OV5647 sensor
I (xxx) camera_task: Detecting OV5647 sensor
I (xxx) camera_task: Camera sensor detected, available formats: X
I (xxx) camera_task: Setting camera format: MIPI_2lane_24Minput_RAW8_800x640_50fps
I (xxx) camera_task: Step 3: Allocating frame buffer
I (xxx) camera_task: Allocating frame buffer: 1024000 bytes
I (xxx) camera_task: Frame buffer allocated at: 0xXXXXXXXX
I (xxx) camera_task: Step 4: Initializing CSI controller
I (xxx) camera_task: Creating CSI controller: 800x640, 200 Mbps, RAW8->RGB565
I (xxx) camera_task: Enabling CSI controller
I (xxx) camera_task: Step 5: Initializing ISP processor
I (xxx) camera_task: Creating ISP processor: 800x640, RAW8->RGB565
I (xxx) camera_task: Enabling ISP processor
I (xxx) camera_task: OV5647 camera initialized successfully
I (xxx) main: Camera initialized successfully
I (xxx) main: Starting camera capture...
I (xxx) camera_task: Starting camera capture
I (xxx) main: Camera started successfully
I (xxx) main: Entering main loop...
I (xxx) main: Frame 30: buffer=0xXXXXXXXX, size=1024000 bytes
```

## 故障排除

### 问题：摄像头检测失败
- 检查I2C连接（SDA/SCL）
- 确认摄像头供电正常
- 验证I2C地址是否正确（OV5647默认0x36）

### 问题：获取帧超时
- 检查MIPI CSI数据线连接
- 确认时钟配置正确
- 检查ISP使能状态

### 问题：内存不足
- 确保PSRAM已启用（sdkconfig中CONFIG_SPIRAM=y）
- 检查PSRAM大小是否足够（至少需要1MB）

### 问题：图像颜色异常
- 检查ISP配置（RAW8格式类型）
- 验证传感器格式配置
- 确认RGB565字节序

## 参考资料

- [ESP-IDF Camera Driver](https://docs.espressif.com/projects/esp-idf/en/latest/esp32p4/api-reference/peripherals/camera_driver.html)
- [ESP-IDF ISP Driver](https://docs.espressif.com/projects/esp-idf/en/latest/esp32p4/api-reference/peripherals/isp.html)
- [OV5647 Datasheet](https://www.ovt.com/sensors/OV5647)
- ESP-IDF mipi_isp_dsi Example

## 许可证

SPDX-License-Identifier: Apache-2.0
