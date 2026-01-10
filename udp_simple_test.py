#!/usr/bin/env python3
"""
超级简单的UDP监听器 - 打印收到的所有UDP包
用于快速诊断ESP32是否在发送数据
"""

import socket

UDP_IP = "0.0.0.0"
UDP_PORT = 8554

sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
sock.bind((UDP_IP, UDP_PORT))

print("=" * 60)
print(f"监听 {UDP_IP}:{UDP_PORT}")
print("等待任何UDP数据包...")
print("=" * 60)

packet_count = 0
try:
    while True:
        data, addr = sock.recvfrom(65535)
        packet_count += 1
        print(f"[{packet_count}] 收到 {len(data)} 字节 来自 {addr[0]}:{addr[1]}")
        
        # 显示前20字节的十六进制
        hex_data = ' '.join(f'{b:02x}' for b in data[:20])
        print(f"    数据: {hex_data}...")
        
except KeyboardInterrupt:
    print(f"\n总共收到 {packet_count} 个数据包")
