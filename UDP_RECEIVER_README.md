# ESP32-P4 双摄像头UDP流上位机

## 功能特性

- ✅ 同时接收CSI和USB两路摄像头UDP数据流
- ✅ 自动重组分片的UDP数据包
- ✅ 实时显示视频流（支持MJPEG格式）
- ✅ 实时FPS、丢帧统计
- ✅ 双窗口显示（CSI左侧，USB右侧）

## 环境要求

```bash
Python 3.7+
pip install opencv-python numpy
```

## 快速开始

### 1. 安装依赖
```bash
pip install opencv-python numpy
```

### 2. 确认网络配置
- ESP32-P4 IP: 192.168.31.164
- 上位机 IP: 192.168.31.72
- UDP端口: 8554

### 3. 运行上位机
```bash
python udp_receiver.py
```

### 4. 启动ESP32-P4
确保ESP32-P4已连接到网络并开始推流

## 窗口布局

```
+------------------+  +------------------+
| CSI Camera       |  | USB Camera       |
| (OV5647)         |  | (UVC)            |
| 左侧窗口          |  | 右侧窗口          |
+------------------+  +------------------+
```

## 显示信息

每个窗口左上角显示：
- FPS: 实时帧率
- Frames: 总接收帧数
- Dropped: 丢失帧数
- Size: 当前帧大小

控制台每秒打印统计信息。

## 控制按键

- **q**: 退出程序
- **Ctrl+C**: 强制退出

## 数据包格式

### UDP包头 (16字节)
```c
typedef struct {
    uint8_t source;      // 0=CSI, 1=USB
    uint8_t frame_type;  // 0=I-frame, 1=P-frame
    uint16_t seq_num;    // 序列号
    uint32_t timestamp;  // 时间戳(ms)
    uint32_t total_size; // 帧总大小
    uint32_t offset;     // 片段偏移量
} frame_header_t;
```

### 数据流程
1. ESP32发送分片UDP包（最大1400字节负载）
2. 上位机接收并按序列号缓存
3. 所有片段到达后重组完整帧
4. 解码并显示图像

## 故障排除

### 问题1: 无法接收数据
- 检查防火墙是否允许UDP 8554端口
- 确认上位机IP是否为192.168.31.72
- 检查ESP32是否成功连接以太网

### 问题2: 窗口显示"Waiting..."
- ESP32可能未启动推流
- 检查串口监视器确认UDP初始化成功
- ping ESP32确认网络连通

### 问题3: 画面卡顿或丢帧
- 网络带宽不足（建议千兆网络）
- 上位机性能不足
- 尝试降低ESP32发送帧率

### 问题4: 无法解码图像
- 当前版本仅支持MJPEG格式
- 如显示"Raw Data"说明格式不支持
- 需要在ESP32端配置MJPEG输出

## Windows防火墙设置

如果收不到数据，运行以下命令（管理员PowerShell）：

```powershell
# 允许UDP 8554入站
New-NetFirewallRule -DisplayName "ESP32-P4 UDP Stream" -Direction Inbound -Protocol UDP -LocalPort 8554 -Action Allow
```

## 高级配置

### 修改监听端口
编辑 `udp_receiver.py`:
```python
UDP_PORT = 8554  # 改为你的端口号
```

### 修改缓冲区大小
```python
sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 2*1024*1024)  # 2MB
```

### 调整窗口大小
```python
cv2.resizeWindow(window_name, 800, 600)  # 自定义尺寸
```

## 性能优化建议

1. **使用有线网络** - WiFi容易丢包
2. **千兆以太网** - 双摄像头流量较大
3. **关闭其他网络程序** - 避免带宽竞争
4. **调整ESP32发送帧率** - 根据网络状况调整

## 开发者信息

- ESP32固件: C语言 (ESP-IDF)
- 上位机: Python 3 + OpenCV
- 协议: UDP自定义协议
- 日期: 2025-12-31
