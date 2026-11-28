$ErrorActionPreference = 'Stop'

$source = Get-Content -LiteralPath (Join-Path $PSScriptRoot '..\main\vision_v2_i2c_transport.cpp') -Raw
if ($source -notmatch 'V2 probe at 0x%02X failed') {
    throw 'Missing V2 probe failure log.'
}

$probeFailure = [regex]::Match(
    $source,
    'if \(err != ESP_OK\) \{\s*ESP_LOGW\(TAG, "V2 probe at 0x%02X failed:(?<body>[\s\S]*?)\}\s*else \{\s*ESP_LOGI\(TAG, "V2 detected',
    [System.Text.RegularExpressions.RegexOptions]::Singleline)
if (-not $probeFailure.Success -or $probeFailure.Groups['body'].Value -notmatch 'return false;') {
    throw 'V2 probe failure must return false before continuing.'
}

Write-Host 'PASS: V2 probe failure guard exists.'
