@echo off
setlocal enabledelayedexpansion
REM ----------------------------------------------------
REM Flash script: Grove Vision AI V2 firmware
REM Copies source to ASCII-safe path, builds, flashes,
REM and opens serial monitor.
REM All paths and comments must be pure ASCII.
REM ----------------------------------------------------
title Grove-V2 Flash

REM -- Serial port (default COM19) --------------------
set "COM_PORT=COM19"
if not "%1"=="" set "COM_PORT=%1"

REM -- Script-relative source -------------------------
set "PROJECT_DIR=%~dp0"

REM -- ASCII-safe build paths -------------------------
set "ASCII_SRC=D:\esp_build\grove_v2_src"
set "ASCII_BUILD=D:\esp_build\grove-v2"

REM -- ESP-IDF toolchain (pure ASCII) -----------------
set "IDF_PATH=D:\ESP-IDF\.espressif\v5.4.4\esp-idf"
set "IDF_TOOLS_PATH=D:\DevTools\.espressif"
set "IDF_PYTHON=D:\DevTools\.espressif\python_env\idf5.4_py3.13_env\Scripts\python.exe"
set "PYTHONUTF8=1"

set "PATH=D:\DevTools\.espressif\tools\cmake\4.2.20251105\bin;D:\DevTools\.espressif\tools\ninja\1.14.3;%PATH%"
set "CCACHE_DISABLE=1"
set "ESP_ROM_ELF_DIR=%IDF_PATH%\components\esp_rom\elf"

echo.
echo Flash config:
echo   Port:     %COM_PORT%
echo   Source:   %ASCII_SRC%
echo   Build:    %ASCII_BUILD%
echo.
echo Put XIAO in download mode: hold BOOT, press RESET, release BOOT
pause

echo [1/3] Copying source...
if exist "%ASCII_SRC%" rmdir /s /q "%ASCII_SRC%"
xcopy /e /i /q "%PROJECT_DIR%" "%ASCII_SRC%" > nul

echo [2/3] Building...
"%IDF_PYTHON%" "%IDF_PATH%\tools\idf.py" -C "%ASCII_SRC%" -B "%ASCII_BUILD%" --no-ccache build
if %errorlevel% neq 0 (
    echo Build failed (exit code %errorlevel%).
    pause
    exit /b %errorlevel%
)

echo [3/3] Flashing and monitoring...
"%IDF_PYTHON%" "%IDF_PATH%\tools\idf.py" --no-ccache -C "%ASCII_SRC%" -B "%ASCII_BUILD%" -p "%COM_PORT%" flash monitor %2 %3
exit /b %errorlevel%
