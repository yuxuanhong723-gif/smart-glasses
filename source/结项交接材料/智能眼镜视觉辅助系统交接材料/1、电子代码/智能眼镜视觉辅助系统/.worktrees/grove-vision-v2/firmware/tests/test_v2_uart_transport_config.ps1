$ErrorActionPreference = 'Stop'

$header = Get-Content -LiteralPath (Join-Path $PSScriptRoot '..\main\vision_v2_uart_transport.hpp') -Raw
$source = Get-Content -LiteralPath (Join-Path $PSScriptRoot '..\main\vision_v2_uart_transport.cpp') -Raw
$main = Get-Content -LiteralPath (Join-Path $PSScriptRoot '..\main\main.cpp') -Raw

foreach ($needle in @('UART_NUM_0', 'AT+INVOKE=1,0,1\r\n', 'uart_driver_install', 'uart_set_pin')) {
    if ($source -notmatch [regex]::Escape($needle)) { throw "Missing UART transport behavior: $needle" }
}
if ($source -notmatch 'write_command\("AT\+ID\?\\r\\n"\)') {
    throw 'V2 ID probe must use the official SSCMA CRLF command terminator.'
}
if ($source -notmatch 'kStartupReadyDelayMs\s*=\s*5[0-9]{3}') {
    throw 'V2 UART probe must wait at least five seconds for the V2 firmware to finish booting.'
}
if ($source -notmatch 'kProbeAttempts\s*=\s*3') {
    throw 'V2 UART probe must retry after an incomplete initial AT frame.'
}
foreach ($needle in @('VisionV2UartTransport', '43, 44, 921600')) {
    if ($main -notmatch [regex]::Escape($needle)) { throw "Main does not select V2 UART transport: $needle" }
}
if ($header -notmatch 'kRxBufferSize') { throw 'UART transport needs a persistent receive buffer.' }
Write-Host 'PASS: V2 UART transport configuration is present.'
