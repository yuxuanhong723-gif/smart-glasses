$ErrorActionPreference = 'Stop'

$repo = Split-Path -Parent $PSScriptRoot
$scriptPath = Join-Path $repo 'training\swiftyolo_5class\run_epoch_chunks.ps1'
$source = Get-Content -LiteralPath $scriptPath -Raw

if ($source -notmatch '\$work\s*=\s*\(Resolve-Path \(Join-Path \$PSScriptRoot') {
    throw 'FAIL: epoch chunk runner must derive its workspace from $PSScriptRoot, not embed a non-ASCII absolute path.'
}

Write-Output 'PASS: epoch chunk runner uses an encoding-safe workspace path.'
