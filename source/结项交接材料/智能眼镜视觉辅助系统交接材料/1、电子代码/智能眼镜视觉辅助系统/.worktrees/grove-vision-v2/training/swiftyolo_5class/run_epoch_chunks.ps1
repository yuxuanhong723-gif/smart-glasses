param(
    [int]$StartEpoch = 64,
    [int]$EndEpoch = 200,
    [string]$InitialCheckpoint
)

$ErrorActionPreference = 'Stop'
$work = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$python = 'C:\Users\o\miniconda3\envs\esp-detection\python.exe'
$config = 'D:\esp_build\modelassistant_2_0_0\configs\swift_yolo\swift_yolo_tiny_1xb16_300e_coco.py'
$artifact = Join-Path $work '.training_artifacts\sscma_swiftyolo_5class_192'
$data = Join-Path $artifact 'dataset'
$managerLog = Join-Path $artifact 'chunk_manager.log'

if (-not $InitialCheckpoint) {
    throw 'InitialCheckpoint is required.'
}

$env:PYTHONUTF8 = '0'
$env:PYTHONPATH = "$work;$work\training\swiftyolo_5class\vendor\yapf_shim;$work\training\swiftyolo_5class\vendor\mmcv_ops_shim"
$checkpoint = $InitialCheckpoint

for ($epoch = $StartEpoch; $epoch -le $EndEpoch; $epoch++) {
    if (-not (Test-Path -LiteralPath $checkpoint)) {
        throw "Missing checkpoint: $checkpoint"
    }

    $runDir = Join-Path $artifact ("epoch{0:D3}_batch4" -f $epoch)
    $stdout = Join-Path $artifact ("epoch{0:D3}_batch4.out.log" -f $epoch)
    $stderr = Join-Path $artifact ("epoch{0:D3}_batch4.err.log" -f $epoch)
    $args = @(
        '-u', '-m', 'training.swiftyolo_5class.run_training', $config,
        '--work-dir', $runDir,
        '--resume', $checkpoint,
        '--cfg-options',
        "data_root=$data", 'num_classes=5', 'height=192', 'width=192',
        "epochs=$epoch", 'batch=4', 'val_batch=8', 'workers=0', 'val_workers=0',
        'persistent_workers=False', 'val_interval=1'
    )

    "$(Get-Date -Format s) starting epoch $epoch from $checkpoint" | Add-Content -LiteralPath $managerLog
    $previousErrorActionPreference = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    & $python @args 1>>$stdout 2>>$stderr
    $exitCode = $LASTEXITCODE
    $ErrorActionPreference = $previousErrorActionPreference
    if ($exitCode -ne 0) {
        "$(Get-Date -Format s) epoch $epoch failed with exit code $exitCode" | Add-Content -LiteralPath $managerLog
        exit $exitCode
    }

    $checkpoint = Join-Path $runDir ("epoch_{0}.pth" -f $epoch)
    "$(Get-Date -Format s) epoch $epoch completed: $checkpoint" | Add-Content -LiteralPath $managerLog
}
