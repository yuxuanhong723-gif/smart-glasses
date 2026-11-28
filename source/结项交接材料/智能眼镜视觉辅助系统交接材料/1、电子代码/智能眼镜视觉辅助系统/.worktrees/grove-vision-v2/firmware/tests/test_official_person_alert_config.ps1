$ErrorActionPreference = 'Stop'

$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$defaults = Get-Content -LiteralPath (Join-Path $repo 'firmware\sdkconfig.defaults') -Raw
$main = Get-Content -LiteralPath (Join-Path $repo 'firmware\main\main.cpp') -Raw
$alerts = Get-Content -LiteralPath (Join-Path $repo 'firmware\main\alert_manager.cpp') -Raw

foreach ($entry in @(
    'CONFIG_V2_HARDWARE_VERIFIED=y',
    'CONFIG_AUDIO_HARDWARE_VERIFIED=y',
    'CONFIG_SYN6288_TX_GPIO=2'
)) {
    if (-not $defaults.Contains($entry)) { throw "FAIL: missing $entry" }
}
if ($main -notmatch 'DisabledBuzzer') { throw 'FAIL: main.cpp still instantiates hardware buzzer output.' }
if ($alerts -match 'event\.channel = AlertChannel::kBoth') { throw 'FAIL: alert manager still requests buzzer output.' }

Write-Output 'PASS: official person alert enables V2 and D1 voice only, with no buzzer output.'
