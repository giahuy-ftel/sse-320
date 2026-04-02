# 06 - Run VSI Input (Camera or Image)

This guide explains how to feed video frames into the example app using:

- live camera
- single image (looped as frames)

Script:

`/home/$USER/workspace/sse-320/sw/zephyrproject/IPC-SSE-320/projects/example/sources/vsi-interface/video/python/camera_writer.py`

## 1) Go to writer folder

```bash
cd /home/$USER/workspace/sse-320
cd /home/$USER/workspace/sse-320/sw/zephyrproject/IPC-SSE-320/projects/example/sources/vsi-interface/video/python
```

## 2) Camera input (default)

```bash
python3 camera_writer.py
```

Common camera options:

```bash
# Raw stream for VSI (BGR565, 15 FPS)
python3 camera_writer.py --camera-index 0 --output-mode raw --raw-format bgr565 --fps 15

# Write both RAW and MP4
python3 camera_writer.py --output-mode both --mp4-output ./camera_capture.mp4
```

## 3) Image input

Use one image file as the frame source:

```bash
python3 camera_writer.py --image cat.jpg --output-mode raw --raw-format bgr565 --fps 15 --frame-width 224 --frame-height 224
```

Single frame from image:

```bash
python3 camera_writer.py --image /path/to/image.jpg --single-frame --output-mode raw
```

## 4) Environment variable option

You can also set image input with env var:

```bash
export VSI_IMAGE_INPUT=/path/to/image.jpg
python3 camera_writer.py --output-mode raw --raw-format bgr565
```

## 5) Notes

- For your current app pipeline (`224x224`, `BGR565`), use:
  - `--raw-format bgr565`
  - frame size options if needed:
    - `--frame-width 224 --frame-height 224`
- RAW output default is `/tmp/video.raw`.
