@echo off
rem ESP32-S31 voice module - build helper (no IDF terminal needed)
rem Usage: build.bat [build|clean|menuconfig]
setlocal
cd /d "%~dp0"

set "IDF_PATH=D:\esp\v6.1\esp-idf"
set "IDF_TOOLS_PATH=C:\Espressif\tools"
set "IDF_PYTHON_ENV_PATH=C:\Espressif\tools\python\v6.1\venv"
set "ESP_ROM_ELF_DIR=C:\Espressif\tools\esp-rom-elfs\20241011\"
set "PYTHONUTF8=1"
set "ESP_IDF_VERSION=6.1.0"

set "PATH=C:\Espressif\tools\ccache\4.12.1\ccache-4.12.1-windows-x86_64;C:\Espressif\tools\cmake\4.0.3\bin;C:\Espressif\tools\ninja\1.12.1;C:\Espressif\tools\riscv32-esp-elf\esp-15.2.0_20251204\riscv32-esp-elf\bin;C:\Espressif\tools\riscv32-esp-elf-gdb\17.1_20260402\riscv32-esp-elf-gdb\bin;C:\Espressif\tools\xtensa-esp-elf\esp-15.2.0_20251204\xtensa-esp-elf\bin;C:\Espressif\tools\esp32ulp-elf\2.38_20240113\esp32ulp-elf\bin;C:\Espressif\tools\idf-exe\1.0.3;C:\Espressif\tools\openocd-esp32\v0.12.0-esp32-20260703\openocd-esp32\bin;%IDF_PYTHON_ENV_PATH%\Scripts;%PATH%"

if "%~1"=="" goto build
if /i "%~1"=="build" goto build
if /i "%~1"=="clean" goto clean
if /i "%~1"=="menuconfig" goto menuconfig
echo Unknown argument: %~1
exit /b 1

:build
"%IDF_PYTHON_ENV_PATH%\Scripts\python.exe" "%IDF_PATH%\tools\idf.py" --preview build
exit /b %errorlevel%

:clean
"%IDF_PYTHON_ENV_PATH%\Scripts\python.exe" "%IDF_PATH%\tools\idf.py" --preview fullclean
exit /b %errorlevel%

:menuconfig
"%IDF_PYTHON_ENV_PATH%\Scripts\python.exe" "%IDF_PATH%\tools\idf.py" --preview menuconfig
exit /b %errorlevel%