#!/usr/bin/env python3
"""
详细UDP数据包调试工具
显示每个收到的包的详细信息，帮助诊断问题
"""

import socket
import struct
import time
from collections import defaultdict

UDP_IP = "0.0.0.0"
UDP_PORT = 8554
HEADER_SIZE = 16
HEADER_FORMAT = '!BBHIII'

def main():
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 2*1024*1024)  # 2MB缓冲
    sock.bind((UDP_IP, UDP_PORT))
    
    print("=" * 70)
    print("ESP32-P4 UDP详细数据包调试工具")
    print("=" * 70)
    print(f"监听: {UDP_IP}:{UDP_PORT}")
    print("按 Ctrl+C 查看统计并退出")
    print("=" * 70)
    
    frame_info = defaultdict(lambda: {'packets': 0, 'bytes': 0, 'offsets': set()})
    packet_count = 0
    start_time = time.time()
    
    try:
        while True:
            data, addr = sock.recvfrom(65535)
            packet_count += 1
            
            if len(data) < HEADER_SIZE:
                print(f"[{packet_count}] 警告：数据包太短 ({len(data)} bytes)")
                continue
            
            try:
                source, frame_type, seq_num, timestamp, total_size, offset = struct.unpack(
                    HEADER_FORMAT, data[:HEADER_SIZE]
                )
                
                payload_size = len(data) - HEADER_SIZE
                camera = "CSI" if source == 0 else "USB"
                
                # 记录帧信息
                frame_key = (source, seq_num)
                frame_info[frame_key]['packets'] += 1
                frame_info[frame_key]['bytes'] += payload_size
                frame_info[frame_key]['offsets'].add(offset)
                frame_info[frame_key]['total_size'] = total_size
                
                # 每10个包打印一次详细信息
                if packet_count % 10 == 0:
                    print(f"\n[包#{packet_count}] {camera} 摄像头")
                    print(f"  序列号: {seq_num}")
                    print(f"  帧总大小: {total_size} bytes ({total_size/1024:.1f} KB)")
                    print(f"  偏移量: {offset}")
                    print(f"  负载大小: {payload_size} bytes")
                    print(f"  预计分片数: {(total_size + 1399) // 1400}")
                    
                    # 检查这帧的完整性
                    info = frame_info[frame_key]
                    expected_packets = (total_size + 1399) // 1400
                    print(f"  当前帧已收: {info['packets']}/{expected_packets} 包")
                    
                    if info['packets'] >= expected_packets:
                        # 检查是否连续
                        expected_offsets = set(range(0, total_size, 1400))
                        missing = len(expected_offsets - info['offsets'])
                        if missing == 0:
                            print(f"  ✓ 帧完整！")
                        else:
                            print(f"  ✗ 缺少 {missing} 个分片")
                
            except struct.error as e:
                print(f"[{packet_count}] 解析错误: {e}")
                hex_data = ' '.join(f'{b:02x}' for b in data[:32])
                print(f"  数据: {hex_data}...")
                continue
                
    except KeyboardInterrupt:
        elapsed = time.time() - start_time
        print("\n\n" + "=" * 70)
        print("统计信息")
        print("=" * 70)
        print(f"运行时间: {elapsed:.1f} 秒")
        print(f"总数据包: {packet_count}")
        print(f"数据包速率: {packet_count/elapsed:.1f} 包/秒")
        print()
        
        # 统计完整帧
        complete_frames = 0
        incomplete_frames = 0
        
        for (source, seq_num), info in frame_info.items():
            camera = "CSI" if source == 0 else "USB"
            expected = (info['total_size'] + 1399) // 1400
            
            if info['packets'] >= expected:
                complete_frames += 1
            else:
                incomplete_frames += 1
                if incomplete_frames <= 5:  # 只显示前5个不完整帧
                    print(f"不完整帧: {camera} seq={seq_num}, "
                          f"收到 {info['packets']}/{expected} 包")
        
        print(f"\n完整帧: {complete_frames}")
        print(f"不完整帧: {incomplete_frames}")
        print("=" * 70)

if __name__ == "__main__":
    main()
