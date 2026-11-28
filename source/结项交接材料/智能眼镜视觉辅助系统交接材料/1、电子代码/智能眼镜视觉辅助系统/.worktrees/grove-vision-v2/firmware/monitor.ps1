# ── monitor.ps1 ─────────────────────────────────────────────────
# 用途: 独立串口监视器（不烧录）
# 用法: .\monitor.ps1                  (COM19 默认)
#       .\monitor.ps1 -Port COM7       (指定串口)
# ================================================================
param(
    [string]$Port = "COM19"
)

$idf_py = "D:\DevTools\.espressif\python_env\idf5.4_py3.13_env\Scripts\python.exe"
$idf_tools = "D:\ESP-IDF\.espressif\v5.4.4\esp-idf\tools\idf.py"
$src = "D:\esp_build\grove_v2_src"
$build = "D:\esp_build\grove-v2"

$env:IDF_PATH = "D:\ESP-IDF\.espressif\v5.4.4\esp-idf"
$env:IDF_TOOLS_PATH = "D:\DevTools\.espressif"
$env:CCACHE_DISABLE = "1"
$env:ESP_ROM_ELF_DIR = "$env:IDF_PATH\components\esp_rom\elf"
$env:PATH = "D:\DevTools\.espressif\tools\cmake\4.2.20251105\bin;D:\DevTools\.espressif\tools\ninja\1.14.3;$env:PATH"

Write-Host "=== 串口监视器 ===" -ForegroundColor Cyan
Write-Host "  串口: $Port"
Write-Host "  Ctrl+C 退出" -ForegroundColor Yellow
Write-Host ""

& $idf_py $idf_tools --no-ccache -C $src -B $build -p $Port monitor
