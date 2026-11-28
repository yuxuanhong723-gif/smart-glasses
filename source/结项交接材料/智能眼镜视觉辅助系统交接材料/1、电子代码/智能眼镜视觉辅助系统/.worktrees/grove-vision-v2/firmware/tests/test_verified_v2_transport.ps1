$ErrorActionPreference = 'Stop'

$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$source = Get-Content -LiteralPath (Join-Path $repo 'firmware\main\main.cpp') -Raw

if ($source -notmatch '#if CONFIG_V2_HARDWARE_VERIFIED') {
    throw 'FAIL: main.cpp has no verified-V2 build branch.'
}
if ($source -notmatch 'VisionV2I2cTransport\s+g_transport') {
    throw 'FAIL: verified build does not instantiate VisionV2I2cTransport.'
}
if ($source -notmatch '#else\s+static smart_glasses::VisionV2UnverifiedTransport\s+g_transport') {
    throw 'FAIL: unverified build fallback is missing.'
}

Write-Output 'PASS: V2 transport is selected by the hardware-verification build flag.'
