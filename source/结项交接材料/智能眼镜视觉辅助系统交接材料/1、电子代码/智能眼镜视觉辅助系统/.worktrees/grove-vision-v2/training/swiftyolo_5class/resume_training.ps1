$ErrorActionPreference = 'Stop'

$work = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$runner = Join-Path $PSScriptRoot 'run_epoch_chunks.ps1'
$checkpoint = Join-Path $work '.training_artifacts\sscma_swiftyolo_5class_192\epoch63_batch4\epoch_63.pth'

& $runner -StartEpoch 64 -EndEpoch 200 -InitialCheckpoint $checkpoint
exit $LASTEXITCODE
