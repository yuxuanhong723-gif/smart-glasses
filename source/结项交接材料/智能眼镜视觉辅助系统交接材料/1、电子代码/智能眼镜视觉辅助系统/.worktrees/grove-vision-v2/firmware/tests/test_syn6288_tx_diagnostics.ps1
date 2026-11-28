$ErrorActionPreference = 'Stop'

$source = Get-Content -LiteralPath (Join-Path $PSScriptRoot '..\main\syn6288_voice.cpp') -Raw

if ($source -notmatch 'SYN6288 TX: prompt=%u bytes=%d/%u') {
    throw 'SYN6288 send path must report the UART accepted-byte count.'
}
if ($source -notmatch 'SYN6288 unsupported prompt=%u') {
    throw 'Unsupported prompts must be rejected instead of using a person fallback.'
}
if ($source -notmatch 'uart_wait_tx_done') {
    throw 'SYN6288 send path must wait for the UART shift register to drain.'
}

Write-Host 'PASS: SYN6288 UART transmission diagnostics are present.'
