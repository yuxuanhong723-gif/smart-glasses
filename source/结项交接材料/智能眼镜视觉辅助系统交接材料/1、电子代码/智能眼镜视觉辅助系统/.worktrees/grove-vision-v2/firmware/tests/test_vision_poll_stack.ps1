$ErrorActionPreference = 'Stop'

$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$source = Get-Content -LiteralPath (Join-Path $repo 'firmware\main\main.cpp') -Raw

if ($source -notmatch 'xTaskCreate\(vision_poll_task, "vision_poll", 8192') {
    throw 'FAIL: vision poll task must reserve 8192 bytes because SSCMA response parsing allocates a 1024-byte frame buffer plus result objects.'
}

Write-Output 'PASS: vision poll task has sufficient stack budget.'
