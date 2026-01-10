@echo off
cd /d C:\Users\Orange\Camera_P4_Orange
call C:\Users\Orange\esp\v5.5.1\esp-idf\export.bat
idf.py build
pause
