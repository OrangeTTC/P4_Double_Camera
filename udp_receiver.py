#!/usr/bin/env python3
"""
ESP32-P4 Dual Camera UDP Stream Receiver
接收并显示来自ESP32-P4的双摄像头UDP视频流
Author: Orange
Date: 2025-12-31
"""

import socket
import struct
import time
import cv2
import numpy as np
from collections import defaultdict
from threading import Thread, Lock
import sys

# UDP配置
UDP_IP = "0.0.0.0"  # 监听所有接口
UDP_PORT = 8554

# 帧头结构 (16 bytes)
# typedef struct {
#     uint8_t source;      // 0=CSI, 1=USB
#     uint8_t frame_type;  // 0=I-frame, 1=P-frame
#     uint16_t seq_num;    // Sequence number
#     uint32_t timestamp;  // Timestamp
#     uint32_t total_size; // Total frame size
#     uint32_t offset;     // Offset in frame
# } frame_header_t;
HEADER_FORMAT = '!BBHIII'  # Big-endian format: B=uint8, H=uint16, I=uint32
HEADER_SIZE = 16

class FrameBuffer:
    """帧缓冲区，用于重组分片的帧"""
    def __init__(self):
        self.fragments = {}
        self.total_size = 0
        self.received_size = 0
        self.timestamp = 0
        self.frame_type = 0
        
    def add_fragment(self, offset, data):
        """添加帧片段"""
        self.fragments[offset] = data
        self.received_size += len(data)
        
    def is_complete(self):
        """检查帧是否完整"""
        if self.total_size == 0 or self.received_size < self.total_size:
            return False
        return True
        
    def assemble(self):
        """组装完整帧"""
        if not self.is_complete():
            return None
        
        # 按offset排序并组装
        sorted_fragments = sorted(self.fragments.items())
        frame_data = b''.join([data for _, data in sorted_fragments])
        return frame_data[:self.total_size]  # 只取有效数据

class CameraStreamReceiver:
    """摄像头流接收器"""
    def __init__(self, camera_name):
        self.camera_name = camera_name
        self.frame_buffers = {}  # seq_num -> FrameBuffer
        self.latest_frame = None
        self.latest_frame_lock = Lock()
        
        # 统计信息
        self.stats = {
            'total_frames': 0,
            'total_bytes': 0,
            'dropped_frames': 0,
            'last_seq': -1,
            'fps': 0.0,
            'last_fps_time': time.time(),
            'fps_frame_count': 0,
        }
        
    def process_packet(self, header, payload):
        """处理接收到的UDP数据包"""
        source, frame_type, seq_num, timestamp, total_size, offset = header
        
        # 创建或获取帧缓冲区
        if seq_num not in self.frame_buffers:
            self.frame_buffers[seq_num] = FrameBuffer()
            self.frame_buffers[seq_num].total_size = total_size
            self.frame_buffers[seq_num].timestamp = timestamp
            self.frame_buffers[seq_num].frame_type = frame_type
            
        # 添加片段
        frame_buf = self.frame_buffers[seq_num]
        frame_buf.add_fragment(offset, payload)
        
        # 检查是否完整
        if frame_buf.is_complete():
            frame_data = frame_buf.assemble()
            if frame_data:
                with self.latest_frame_lock:
                    self.latest_frame = frame_data
                    
                # 更新统计
                self.stats['total_frames'] += 1
                self.stats['total_bytes'] += len(frame_data)
                self.stats['fps_frame_count'] += 1
                
                # 每帧都打印调试信息（前10帧）
                if self.stats['total_frames'] <= 10:
                    expected_packets = (total_size + 1399) // 1400
                    actual_packets = len(frame_buf.fragments)
                    print(f"\n[{self.camera_name}] ✓ 完整帧 #{seq_num}:")
                    print(f"  大小: {len(frame_data)} bytes")
                    print(f"  分片: {actual_packets} 个")
                    print(f"  前16字节: {' '.join(f'{b:02x}' for b in frame_data[:16])}")
                elif self.stats['total_frames'] % 10 == 0:
                    actual_packets = len(frame_buf.fragments)
                    print(f"[{self.camera_name}] ✓ 完整帧 #{seq_num}: "
                          f"{len(frame_data)} bytes, {actual_packets} packets")
                
                # 计算FPS
                current_time = time.time()
                elapsed = current_time - self.stats['last_fps_time']
                if elapsed >= 1.0:
                    self.stats['fps'] = self.stats['fps_frame_count'] / elapsed
                    self.stats['fps_frame_count'] = 0
                    self.stats['last_fps_time'] = current_time
                
                # 检测丢帧
                if self.stats['last_seq'] != -1:
                    expected_seq = (self.stats['last_seq'] + 1) & 0xFFFF
                    if seq_num != expected_seq:
                        dropped = (seq_num - expected_seq) & 0xFFFF
                        self.stats['dropped_frames'] += dropped
                        
                self.stats['last_seq'] = seq_num
                
            # 清理旧的缓冲区
            del self.frame_buffers[seq_num]
            
        # 清理超时的不完整帧 (保留最近50个)
        if len(self.frame_buffers) > 50:
            old_seqs = sorted(self.frame_buffers.keys())[:-50]
            for old_seq in old_seqs:
                # 打印不完整帧信息（偶尔打印）
                incomplete = self.frame_buffers[old_seq]
                expected = (incomplete.total_size + 1399) // 1400
                actual = len(incomplete.fragments)
                if actual % 100 == 0:  # 只偶尔打印
                    print(f"[{self.camera_name}] ✗ 丢弃不完整帧 #{old_seq}: "
                          f"{actual}/{expected} 包")
                del self.frame_buffers[old_seq]
                self.stats['dropped_frames'] += 1
                
    def get_latest_frame(self):
        """获取最新的完整帧"""
        with self.latest_frame_lock:
            return self.latest_frame
            
    def get_stats(self):
        """获取统计信息"""
        return self.stats.copy()

def decode_frame(frame_data, format_hint='auto'):
    """解码帧数据为OpenCV图像"""
    if not frame_data or len(frame_data) < 100:
        return None
    
    # 打印前几个字节用于调试
    header_hex = ' '.join(f'{b:02x}' for b in frame_data[:16])
    print(f"[Decoder] Frame size: {len(frame_data)} bytes, Header: {header_hex}")
        
    # 尝试MJPEG解码
    if frame_data[0:2] == b'\xff\xd8':  # JPEG magic number
        print(f"[Decoder] Detected JPEG/MJPEG format")
        try:
            img_array = np.frombuffer(frame_data, dtype=np.uint8)
            img = cv2.imdecode(img_array, cv2.IMREAD_COLOR)
            if img is not None:
                print(f"[Decoder] ✓ Successfully decoded JPEG: {img.shape}")
                return img
            else:
                print(f"[Decoder] ✗ JPEG decode returned None")
        except Exception as e:
            print(f"[Decoder] ✗ JPEG decode error: {e}")
    else:
        print(f"[Decoder] Not JPEG format (magic: {frame_data[0]:02x}{frame_data[1]:02x})")
    
    # 尝试作为原始YUYV/RGB数据
    # 检查常见的原始格式
    possible_formats = [
        (320, 240, 'GRBG'),  # Bayer
        (320, 240, 'YUYV'),  # YUV422
        (640, 480, 'GRBG'),
        (640, 480, 'YUYV'),
    ]
    
    for width, height, fmt in possible_formats:
        expected_size = width * height * 2  # 大多数格式是2 bytes/pixel
        if len(frame_data) == expected_size:
            print(f"[Decoder] Trying to decode as {width}x{height} {fmt}")
            # 暂时不实现原始格式解码
            break
    
    print(f"[Decoder] ✗ Unable to decode frame")
    return None

def udp_receiver_thread(csi_receiver, usb_receiver):
    """UDP接收线程"""
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 4*1024*1024)  # 4MB接收缓冲
    sock.bind((UDP_IP, UDP_PORT))
    
    print(f"[UDP Receiver] 监听 {UDP_IP}:{UDP_PORT}")
    print(f"[UDP Receiver] 接收缓冲区: 4MB")
    print(f"[UDP Receiver] 等待ESP32-P4数据...")
    print()
    
    while True:
        try:
            data, addr = sock.recvfrom(65535)
            
            if len(data) < HEADER_SIZE:
                continue
                
            # 解析帧头
            header_data = data[:HEADER_SIZE]
            payload = data[HEADER_SIZE:]
            
            try:
                source, frame_type, seq_num, timestamp, total_size, offset = struct.unpack(
                    HEADER_FORMAT, header_data
                )
            except struct.error:
                continue
            
            # 根据source分发到不同的接收器
            if source == 0:  # CSI camera
                csi_receiver.process_packet(
                    (source, frame_type, seq_num, timestamp, total_size, offset),
                    payload
                )
            elif source == 1:  # USB camera
                usb_receiver.process_packet(
                    (source, frame_type, seq_num, timestamp, total_size, offset),
                    payload
                )
                
        except Exception as e:
            print(f"[UDP Receiver] 错误: {e}")
            continue

def display_window(window_name, receiver, x_pos=0, y_pos=0):
    """显示窗口"""
    cv2.namedWindow(window_name, cv2.WINDOW_NORMAL)
    cv2.resizeWindow(window_name, 640, 480)
    cv2.moveWindow(window_name, x_pos, y_pos)
    
    # 创建占位图像
    placeholder = np.zeros((480, 640, 3), dtype=np.uint8)
    cv2.putText(placeholder, f"Waiting for {window_name}...", 
                (150, 240), cv2.FONT_HERSHEY_SIMPLEX, 0.8, (255, 255, 255), 2)
    
    last_stats_time = time.time()
    
    while True:
        frame_data = receiver.get_latest_frame()
        
        if frame_data:
            img = decode_frame(frame_data)
            if img is not None:
                # 获取统计信息
                stats = receiver.get_stats()
                
                # 在图像上绘制统计信息
                info_text = [
                    f"FPS: {stats['fps']:.1f}",
                    f"Frames: {stats['total_frames']}",
                    f"Dropped: {stats['dropped_frames']}",
                    f"Size: {len(frame_data)} bytes"
                ]
                
                y_offset = 30
                for text in info_text:
                    cv2.putText(img, text, (10, y_offset), 
                              cv2.FONT_HERSHEY_SIMPLEX, 0.6, (0, 255, 0), 2)
                    y_offset += 25
                
                cv2.imshow(window_name, img)
            else:
                # 无法解码，显示原始数据信息
                info_img = placeholder.copy()
                cv2.putText(info_img, f"{window_name} - Raw Data", 
                          (150, 200), cv2.FONT_HERSHEY_SIMPLEX, 0.8, (255, 255, 0), 2)
                cv2.putText(info_img, f"Size: {len(frame_data)} bytes", 
                          (200, 250), cv2.FONT_HERSHEY_SIMPLEX, 0.6, (255, 255, 255), 1)
                cv2.imshow(window_name, info_img)
        else:
            cv2.imshow(window_name, placeholder)
        
        # 每秒打印统计信息
        current_time = time.time()
        if current_time - last_stats_time >= 1.0:
            stats = receiver.get_stats()
            print(f"[{window_name}] FPS: {stats['fps']:.1f} | "
                  f"Frames: {stats['total_frames']} | "
                  f"Dropped: {stats['dropped_frames']} | "
                  f"Size: {stats['total_bytes']/1024:.1f} KB")
            last_stats_time = current_time
        
        # 按'q'退出
        if cv2.waitKey(1) & 0xFF == ord('q'):
            return False
            
    return True

def main():
    """主函数"""
    print("=" * 60)
    print("ESP32-P4 双摄像头UDP流接收上位机")
    print("=" * 60)
    print(f"监听地址: {UDP_IP}:{UDP_PORT}")
    print("按 'q' 键退出")
    print("=" * 60)
    
    # 创建接收器
    csi_receiver = CameraStreamReceiver("CSI Camera")
    usb_receiver = CameraStreamReceiver("USB Camera")
    
    # 启动UDP接收线程
    receiver_thread = Thread(target=udp_receiver_thread, 
                           args=(csi_receiver, usb_receiver),
                           daemon=True)
    receiver_thread.start()
    
    # 等待一下让接收线程启动
    time.sleep(0.5)
    
    # 创建显示线程
    try:
        # CSI摄像头窗口 (左侧)
        csi_thread = Thread(target=display_window, 
                          args=("CSI Camera (OV5647)", csi_receiver, 0, 0),
                          daemon=True)
        csi_thread.start()
        
        # USB摄像头窗口 (右侧)
        usb_thread = Thread(target=display_window, 
                          args=("USB Camera (UVC)", usb_receiver, 660, 0),
                          daemon=True)
        usb_thread.start()
        
        # 主线程等待
        csi_thread.join()
        usb_thread.join()
        
    except KeyboardInterrupt:
        print("\n[Main] 接收到退出信号")
    
    cv2.destroyAllWindows()
    print("[Main] 程序退出")

if __name__ == "__main__":
    # 检查依赖
    try:
        import cv2
        import numpy as np
    except ImportError as e:
        print(f"缺少依赖库: {e}")
        print("请安装: pip install opencv-python numpy")
        sys.exit(1)
    
    main()
