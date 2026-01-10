@echo off
chcp 65001 >nul
echo ========================================
echo ESP32-P4 UDP 快速诊断工具
echo ========================================
echo.

echo [1] 运行超简单UDP监听（显示原始数据包）
echo     用于检测ESP32是否在发送数据
echo.
echo [2] 运行详细调试工具（分析帧完整性）
echo     用于检测UDP分片和丢包问题
echo.
echo [3] 运行标准测试工具（解析帧头）
echo     用于检测数据格式是否正确
echo.
echo [4] 运行完整上位机（显示视频）
echo     用于正常使用
echo.

set /p choice="请选择 (1/2/3/4): "

if "%choice%"=="1" (
    echo.
    echo 启动超简单UDP监听器...
    echo 如果看到数据包，说明ESP32正在发送
    echo 如果没有数据，检查网络和ESP32
    echo.
    python udp_simple_test.py
) else if "%choice%"=="2" (
    echo.
    echo 启动详细调试工具...
    echo 显示每个包的详细信息和帧完整性分析
    echo.
    python udp_debug.py
) else if "%choice%"=="3" (
    echo.
    echo 启动标准测试工具...
    echo 显示解析后的帧统计
    echo.
    python udp_test.py
) else if "%choice%"=="4" (
    echo.
    echo 启动完整上位机...
    echo.
    python udp_receiver.py
) else (
    echo 无效选择，退出
)

pause
