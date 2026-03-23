# Object Detection Model Asset (Ethos-U)

This folder contains an object-detection model header for Ethos-U use.

- Source: `IPC-SSE-320/projects/ipc/sources/application/yolo-fastest-1.1_480x320_gray_fullint8_vela.h`
- Exported as: `model.h`
- Model name: `object_detection_yolo_fastest_480x320_gray_int8`

Notes:
- This is a model asset only.
- Running object detection end-to-end also needs matching pre-processing and post-processing code (YOLO decode/NMS), which is not part of the current `tflm_ethosu` sample logic.
- `TENSOR_ARENA_SIZE` is set to a conservative starting value (`400000`) and should be tuned on target.
