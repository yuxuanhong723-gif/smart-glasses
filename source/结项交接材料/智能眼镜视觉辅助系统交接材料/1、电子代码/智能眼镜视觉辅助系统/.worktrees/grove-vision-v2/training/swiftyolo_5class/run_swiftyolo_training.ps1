$ErrorActionPreference = 'Stop'

$python = 'C:\Users\o\miniconda3\envs\esp-detection\python.exe'
$projectRoot = 'D:\工作文件\智能眼镜视觉辅助系统\.worktrees\grove-vision-v2'
$modelAssistant = 'D:\esp_build\modelassistant_2_0_0'
$artifactRoot = Join-Path $projectRoot '.training_artifacts\sscma_swiftyolo_5class_192'
$dataset = Join-Path $artifactRoot 'dataset'
$runRoot = Join-Path $artifactRoot 'runs'
$log = Join-Path $artifactRoot 'overnight_training.log'
$pretrain = Join-Path $artifactRoot 'pretrain.pth'
$config = Join-Path $modelAssistant 'configs\swift_yolo\swift_yolo_tiny_1xb16_300e_coco.py'

New-Item -ItemType Directory -Path $artifactRoot -Force | Out-Null
"[$(Get-Date -Format s)] Swift-YOLO overnight job started" | Add-Content -LiteralPath $log -Encoding utf8

function Invoke-Step([string]$name, [string[]]$arguments) {
    "[$(Get-Date -Format s)] START $name" | Add-Content -LiteralPath $log -Encoding utf8
    & $python @arguments *>> $log
    if ($LASTEXITCODE -ne 0) { throw "$name failed with exit code $LASTEXITCODE" }
    "[$(Get-Date -Format s)] DONE $name" | Add-Content -LiteralPath $log -Encoding utf8
}

Invoke-Step 'install-openmim' @('-m', 'pip', 'install', '--timeout', '45', '--retries', '8', 'openmim>=0.3.7')
Invoke-Step 'install-mmengine' @('-m', 'pip', 'install', '--timeout', '45', '--retries', '8', 'mmengine==0.8.5')
Invoke-Step 'install-mmcv' @('-m', 'mim', 'install', 'mmcv==2.0.0')
Invoke-Step 'install-mmdet' @('-m', 'pip', 'install', '--timeout', '45', '--retries', '8', 'mmdet==3.0.0', 'mmcls==1.0.0rc6', 'albumentations==1.3.1', 'pycocotools', 'tensorboard')
Invoke-Step 'install-modelassistant' @('-m', 'pip', 'install', '--no-deps', '-e', $modelAssistant)

if (-not (Test-Path -LiteralPath $pretrain)) {
    "[$(Get-Date -Format s)] START download-pretrain" | Add-Content -LiteralPath $log -Encoding utf8
    Invoke-WebRequest -Uri 'https://files.seeedstudio.com/sscma/model_zoo/detection/person/person_detection.pth' -OutFile $pretrain
    "[$(Get-Date -Format s)] DONE download-pretrain" | Add-Content -LiteralPath $log -Encoding utf8
}

Invoke-Step 'cuda-smoke' @('-c', 'import torch; assert torch.cuda.is_available(); print(torch.cuda.get_device_name(0))')

$trainArgs = @(
    '-m', 'sscma.tools.train', $config,
    '--cfg-options',
    "work_dir=$runRoot",
    'num_classes=5',
    'epochs=120',
    'height=192',
    'width=192',
    'batch=16',
    "data_root=$dataset",
    "load_from=$pretrain"
)
Invoke-Step 'swift-yolo-train' $trainArgs
"[$(Get-Date -Format s)] TRAINING_COMPLETE" | Add-Content -LiteralPath $log -Encoding utf8
