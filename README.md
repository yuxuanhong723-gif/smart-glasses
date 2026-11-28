# Smart Glasses Vision-Assist System (offline, on-device)

> 中文版说明见 [README.zh-CN.md](README.zh-CN.md).

A wearable, **fully offline** vision-assist prototype: a camera on the glasses captures the walking scene, an on-device model detects a small set of nearby hazards, and the wearer gets graded **sound / voice alerts**. The design priority is a safe, demonstrable and measurable closed loop:

**camera → on-device detection → risk assessment → audio alert**

> Safety statement: this is a teaching/research prototype. It is not a medical device and must not be used as the only safety aid for visually impaired mobility or on its own in road traffic.

## Hardware architecture (final handoff version)

```
OV5647 camera → Grove Vision AI Module V2 (inference) → UART → XIAO ESP32 (logic) → SYN6288 voice module + buzzer/speaker
```

- **Grove Vision AI V2** (Seeed, Himax HX6538 with Ethos-U55 NPU): image capture, model inference, NMS; outputs detections.
- **XIAO ESP32** board: parses detections, estimates distance/direction/risk, drives the voice module and buzzer.
- Detection classes in the deployed model: `pedestrian`, `vehicle` (two-class "B1" model).
- An earlier **ESP32-S3 + ESP-DL** on-device-inference branch is kept as a learning/alternative path (`firmware/corridor_assist`).

## Repository structure

```text
├─ docs/                      # requirements (V0.1 scope & safety), study plans, decision records (ADR), meeting notes, final topic document
├─ firmware/
│  ├─ corridor_assist/        # ESP-IDF learning project for ESP32-S3: risk engine, buzzer PWM, mock detector
│  └─ grove_ai_v2_corridor_assist/  # firmware notes for the Grove Vision AI V2 + XIAO route
├─ models/training/           # Python training/evaluation scripts and config (corridor.yaml)
├─ mechanical/                # glasses frame & electronics CAD (SolidWorks, STEP, STL), integration studies, reference models, scripts
├─ figures/                   # design reference images (with source notes)
├─ outputs/                   # deliverables (e.g. editable frame models v01)
├─ scripts/, tests/
└─ source/
   ├─ component-selection-2026-07-28/        # component selection material
   └─ 结项交接材料/智能眼镜视觉辅助系统交接材料/   # final project handoff package
      ├─ 1、电子代码/智能眼镜视觉辅助系统/     # main code: HANDOFF.md, training/ (SwiftYOLO), tools/, scripts/, tests/, models/v2_models (deployed .tflite)
      │  └─ .worktrees/grove-vision-v2/      # firmware branch: ESP-IDF project for XIAO ESP32-S3 (main/, components/, model/, build & flash scripts)
      ├─ 3、三维模型/                         # final SolidWorks parts/assemblies + STEP
      └─ *.xlsx                              # bill of materials and handoff checklist
```

Start with `source/结项交接材料/智能眼镜视觉辅助系统交接材料/1、电子代码/智能眼镜视觉辅助系统/HANDOFF.md` – the authoritative handoff document (environment setup, module overview, build/flash/test steps, model details).

## Tools & technologies

ESP-IDF v5.4 (C/C++), Seeed Grove Vision AI V2, XIAO ESP32, OV5647 camera, SYN6288 TTS module, ESP-DL / TFLite, SSCMA / SwiftYOLO model training (Python, PyTorch), SolidWorks, STEP/STL, OpenSCAD (parametric frame reference), Python CAD automation scripts.

## Omitted from this repository

**Videos and training datasets were omitted because of their size.** Specifically:

- All video files (`*.mp4` etc.), including the six project demo videos in `source/结项交接材料/智能眼镜视觉辅助系统交接材料/项目演示视频/` (≈451 MB).
- The training dataset `…/智能眼镜视觉辅助系统/data/` (≈1.9 GB, ~7,700 labeled images) and the training-run artifacts `…/.training_artifacts/` (checkpoints `.pth`, logs, intermediate ONNX/TFLite exports, ≈86 MB).
- The nested Git history of the code repository (`.git`, ≈1.9 GB) – the current files are included, the history is not.
- Large reference models over GitHub's 100 MB file limit: `mechanical/reference-models/AIGlasses_for_navigation/3dmodel_original.obj` (≈120 MB) and `mechanical/reference-models/solidworks-compatible-mature-frames/OpenSourceSmartGlasses.zip` (≈143 MB; its STEP files are included unzipped).
- Uncompressed review screenshots `mechanical/*/review/**/*.bmp` (≈696 MB); the review notes (`.md`/`.json`) are included.
- Downloaded ESP-IDF `managed_components/` (≈83 MB; restored automatically from `dependencies.lock` by the IDF component manager), `__pycache__`, `.pytest_cache`, build logs and SolidWorks lock files (`~$*`).
