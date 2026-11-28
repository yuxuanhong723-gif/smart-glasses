@echo off
setlocal enabledelayedexpansion
REM ----------------------------------------------------
REM Build script: Grove Vision AI V2 firmware
REM Sources copied to ASCII safe-path before invoking
REM ESP-IDF.  All paths and comments must be pure ASCII.
REM ----------------------------------------------------
title Grove-V2 Build

REM -- Script-relative source directory ---------------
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
echo [1/2] Copying source from worktree to ASCII-safe path...
if exist "%ASCII_SRC%" rmdir /s /q "%ASCII_SRC%"
robocopy "%PROJECT_DIR%" "%ASCII_SRC%" /e /xd ".pytest_cache" "build" > nul
if errorlevel 8 exit /b %errorlevel%
ver > nul
echo        Source: %ASCII_SRC%

echo [2/2] Building with ESP-IDF...
echo        Build:  %ASCII_BUILD%
echo.
"%IDF_PYTHON%" "%IDF_PATH%\tools\idf.py" -C "%ASCII_SRC%" -B "%ASCII_BUILD%" --no-ccache build %*
exit /b %errorlevel%
