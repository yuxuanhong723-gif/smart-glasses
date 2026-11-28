$ErrorActionPreference = 'Stop'

$source = Get-Content -LiteralPath (Join-Path $PSScriptRoot '..\main\syn6288_voice.cpp') -Raw

if ($source -notmatch 'uint8_t packet\[64\]\{\};') {
    throw 'SYN6288 TX buffer must hold the 34-byte vendor-compatible near-person frame.'
}

Write-Host 'PASS: SYN6288 TX buffer capacity holds the verified warning frame.'
