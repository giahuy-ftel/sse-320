# 06 - Run VSI Input (Camera or Image)

This guide explains how to feed video frames into the example app using:

- live camera
- single image (looped as frames)

Script:

`sw/IPC-SSE-320/projects/ipc/sources/vsi-interface/video/python/video_writer.py`

Recommended launcher from repo root:

`scripts/video_writer.sh`

## 1) Run from repo root (recommended)

```bash
scripts/video_writer.sh --help
```

## 2) Or run from writer folder

```bash
cd sw/IPC-SSE-320/projects/ipc/sources/vsi-interface/video/python
```

## 3) Camera input (default)

```bash
python3 video_writer.py
```

Common camera options:

```bash
# Raw stream for VSI (BGR565, 15 FPS)
python3 video_writer.py --camera-index 0 --output-mode raw --raw-format bgr565 --fps 15

# Write both RAW and MP4
python3 video_writer.py --output-mode both --mp4-output ./video_capture.mp4
```

## 4) Image input

Use one image file as the frame source:

```bash
python3 video_writer.py --image cat.jpg --output-mode raw --raw-format bgr565 --fps 15 --frame-width 224 --frame-height 224

# Example for 360x360:
python3 video_writer.py --image tiger-cat.jpg --output-mode raw --raw-format bgr565 --fps 15 --frame-width 360 --frame-height 360
```

Interactive image picker from `image-list`:

```bash
python3 video_writer.py --image --output-mode raw
```

Single frame from image:

```bash
python3 video_writer.py --image /path/to/image.jpg --single-frame --output-mode raw
```

## 5) Environment variable option

You can also set image input with env var:

```bash
export VSI_IMAGE_INPUT=/path/to/image.jpg
python3 video_writer.py --output-mode raw --raw-format bgr565
```

## 6) Notes

- Defaults:
  - `--raw-format bgr565`
  - `--frame-width 480 --frame-height 480`
- For your app pipeline, match model input format/resolution, for example:
  - `--raw-format bgr565`
  - `--frame-width <W> --frame-height <H>` (e.g. `224x224` or `360x360`)
- RAW output default is `/tmp/video.raw`.
