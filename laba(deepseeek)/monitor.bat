@echo off
chcp 65001 >nul
setlocal
cd /d "%~dp0"
set "PORT=COM8"
if not "%~1"=="" set "PORT=%~1"
set "PYTHONUTF8=1"
title Serial Monitor %PORT% 115200
echo ============================================
echo  ESP32-S31 serial log  %PORT%  115200
echo  Press Ctrl+C to quit. Press RST on board to see boot log.
echo ============================================
echo.
"C:\Espressif\tools\python\v6.1\venv\Scripts\python.exe" tools\serial_monitor.py %PORT%
echo.
pause