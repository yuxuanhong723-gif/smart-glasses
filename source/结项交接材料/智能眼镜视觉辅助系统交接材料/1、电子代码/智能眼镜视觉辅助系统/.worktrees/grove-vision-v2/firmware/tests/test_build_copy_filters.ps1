$ErrorActionPreference = 'Stop'

$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$script = Get-Content -LiteralPath (Join-Path $repo 'firmware\build.bat') -Raw

if ($script -notmatch 'robocopy .* /xd .*\.pytest_cache') {
    throw 'FAIL: build copy must exclude .pytest_cache from the ASCII source mirror.'
}

if ($script -notmatch 'robocopy[\s\S]*if errorlevel 8 exit /b %errorlevel%[\s\S]*ver > nul') {
    throw 'FAIL: successful robocopy exit codes must be cleared before idf.py runs.'
}

Write-Output 'PASS: build mirror excludes Python cache directories.'
