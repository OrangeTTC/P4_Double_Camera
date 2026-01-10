@echo off
chcp 65001 >nul
echo ========================================
echo ESP32-P4 双摄像头UDP流上位机启动器
echo ========================================
echo.

REM 检查Python是否安装
python --version >nul 2>&1
if errorlevel 1 (
    echo [错误] 未检测到Python，请先安装Python 3.7+
    echo 下载地址: https://www.python.org/downloads/
    pause
    exit /b 1
)

echo [信息] Python版本:
python --version
echo.

REM 检查依赖库
echo [检查] 正在检查依赖库...
python -c "import cv2" >nul 2>&1
if errorlevel 1 (
    echo [警告] OpenCV未安装，正在安装...
    pip install opencv-python
)

python -c "import numpy" >nul 2>&1
if errorlevel 1 (
    echo [警告] NumPy未安装，正在安装...
    pip install numpy
)

echo [完成] 依赖库检查完成
echo.

REM 检查防火墙规则
echo [检查] UDP端口 8554 防火墙规则...
netsh advfirewall firewall show rule name="ESP32-P4 UDP Stream" >nul 2>&1
if errorlevel 1 (
    echo [警告] 未找到防火墙规则
    echo [提示] 如无法接收数据，请以管理员身份运行以下命令:
    echo   netsh advfirewall firewall add rule name="ESP32-P4 UDP Stream" dir=in action=allow protocol=UDP localport=8554
    echo.
)

echo ========================================
echo 启动上位机程序...
echo ========================================
echo [提示] 按 'q' 键或 Ctrl+C 退出
echo.

REM 启动上位机
python udp_receiver.py

pause
