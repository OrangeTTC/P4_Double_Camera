#!/usr/bin/env python3
"""
简易UDP数据包监听工具 - 用于调试ESP32-P4 UDP流
显示接收到的数据包统计信息，不进行图像解码
"""

import socket
import struct
import time
from collections import defaultdict

UDP_IP = "0.0.0.0"
UDP_PORT = 8554
HEADER_SIZE = 16
HEADER_FORMAT = '!BBHIII'  # B=uint8, H=uint16, I=uint32

def main():
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.bind((UDP_IP, UDP_PORT))
    
    print("=" * 60)
    print("ESP32-P4 UDP数据包监听工具")
    print("=" * 60)
    print(f"监听: {UDP_IP}:{UDP_PORT}")
    print("按 Ctrl+C 退出")
    print("=" * 60)
    
    stats = {
        'csi': {'packets': 0, 'bytes': 0, 'frames': set()},
        'usb': {'packets': 0, 'bytes': 0, 'frames': set()}
    }
    
    start_time = time.time()
    last_print = start_time
    
    try:
        while True:
            data, addr = sock.recvfrom(65535)
            
            if len(data) < HEADER_SIZE:
                continue
            
            try:
                source, frame_type, seq_num, timestamp, total_size, offset = struct.unpack(
                    HEADER_FORMAT, data[:HEADER_SIZE]
                )
                
                camera = 'csi' if source == 0 else 'usb'
                stats[camera]['packets'] += 1
                stats[camera]['bytes'] += len(data)
                stats[camera]['frames'].add(seq_num)
                
                # 每秒打印统计
                current = time.time()
                if current - last_print >= 1.0:
                    elapsed = current - start_time
                    
                    print(f"\n[{elapsed:.1f}s] 数据统计:")
                    for cam in ['csi', 'usb']:
                        cam_name = "CSI摄像头" if cam == 'csi' else "USB摄像头"
                        pkt = stats[cam]['packets']
                        bytes_val = stats[cam]['bytes']
                        frames = len(stats[cam]['frames'])
                        
                        if pkt > 0:
                            print(f"  {cam_name}: {pkt}包 | {bytes_val/1024:.1f}KB | {frames}帧")
                        else:
                            print(f"  {cam_name}: 无数据")
                    
                    last_print = current
                    
            except Exception as e:
                print(f"解析错误: {e}")
                continue
                
    except KeyboardInterrupt:
        print("\n\n程序退出")
        print("=" * 60)
        print("总计统计:")
        for cam in ['csi', 'usb']:
            cam_name = "CSI摄像头" if cam == 'csi' else "USB摄像头"
            print(f"  {cam_name}:")
            print(f"    - 数据包: {stats[cam]['packets']}")
            print(f"    - 字节数: {stats[cam]['bytes']} ({stats[cam]['bytes']/1024/1024:.2f} MB)")
            print(f"    - 帧数: {len(stats[cam]['frames'])}")
        print("=" * 60)

if __name__ == "__main__":
    main()
