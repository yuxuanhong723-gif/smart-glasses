$ErrorActionPreference = 'Stop'

$script = Get-Content -Raw (Join-Path $PSScriptRoot '..\resume_training.ps1')
foreach ($needle in @('run_epoch_chunks.ps1', '-StartEpoch 64', '-EndEpoch 200', 'epoch63_batch4\epoch_63.pth')) {
    if ($script -notmatch [regex]::Escape($needle)) {
        throw "Missing resumable training task behavior: $needle"
    }
}
$runner = Get-Content -Raw (Join-Path $PSScriptRoot '..\run_epoch_chunks.ps1')
if ($runner -notmatch [regex]::Escape("`$ErrorActionPreference = 'Continue'")) {
    throw 'Missing native stderr handling in epoch runner.'
}
if ($runner -notmatch [regex]::Escape("`$env:PYTHONUTF8 = '0'")) {
    throw 'Missing Windows native encoding configuration in epoch runner.'
}
Write-Output 'PASS: resumable training task is configured.'
