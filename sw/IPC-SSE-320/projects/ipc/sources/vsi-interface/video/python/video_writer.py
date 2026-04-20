import argparse
import os
import tempfile
import time

import cv2
import numpy as np


DEFAULT_CAMERA_INDEX = "0"
DEFAULT_FRAME_WIDTH = 640
DEFAULT_FRAME_HEIGHT = 640
GRAY244_WIDTH = 244
GRAY244_HEIGHT = 244
RAW_FORMAT_RGB888 = "rgb888"
RAW_FORMAT_BGR565 = "bgr565"
RAW_FORMAT_GRAY8 = "gray8"
DEFAULT_RAW_OUTPUT = "/tmp/video.raw"
DEFAULT_MP4_OUTPUT = os.path.join(os.path.dirname(__file__), "video_capture.mp4")
DEFAULT_FPS = 15.0
DEFAULT_IMAGE_LIST_DIR = os.path.join(os.path.dirname(__file__), "image-list")
IMAGE_BROWSE_SENTINEL = "__browse_image_list__"


def parse_args():
    parser = argparse.ArgumentParser(
        description="Write frames from image/video/camera sources for VSI."
    )
    parser.add_argument(
        "--image",
        nargs="?",
        const=IMAGE_BROWSE_SENTINEL,
        default=os.environ.get("VSI_IMAGE_INPUT", ""),
        help=(
            "Optional image path. If set without a path (`--image`), browse "
            f"and select from: {DEFAULT_IMAGE_LIST_DIR}"
        ),
    )
    parser.add_argument(
        "--camera-index",
        default=os.environ.get("VSI_CAMERA_INDEX", DEFAULT_CAMERA_INDEX),
        help=f"Camera index to open. Default: {DEFAULT_CAMERA_INDEX}",
    )
    parser.add_argument(
        "--video",
        default=os.environ.get("VSI_VIDEO_INPUT", ""),
        help="Optional video file path. If set, use this file as input frame source.",
    )
    parser.add_argument(
        "--fps",
        type=float,
        default=DEFAULT_FPS,
        help=f"Output frame rate. Default: {int(DEFAULT_FPS)}",
    )
    parser.add_argument(
        "--output-mode",
        choices=("raw", "mp4", "both"),
        default=os.environ.get("VSI_VIDEO_OUTPUT_MODE", "raw"),
        help="Output format: raw (VSI), mp4 (recording), or both. Default: raw",
    )
    parser.add_argument(
        "--mp4-output",
        default=os.environ.get("VSI_VIDEO_MP4_OUTPUT", DEFAULT_MP4_OUTPUT),
        help=f"MP4 output path. Default: {DEFAULT_MP4_OUTPUT}",
    )
    parser.add_argument(
        "--raw-output",
        default=os.environ.get("VSI_VIDEO_RAW_OUTPUT", DEFAULT_RAW_OUTPUT),
        help=f"RAW output path for VSI. Default: {DEFAULT_RAW_OUTPUT}",
    )
    parser.add_argument(
        "--raw-format",
        choices=(RAW_FORMAT_RGB888, RAW_FORMAT_BGR565, RAW_FORMAT_GRAY8, "brg565"),
        default=os.environ.get("VSI_VIDEO_RAW_FORMAT", RAW_FORMAT_BGR565),
        help="RAW pixel format: rgb888, bgr565, or gray8 (brg565 alias accepted). Default: bgr565",
    )
    parser.add_argument(
        "--frame-width",
        type=int,
        default=int(os.environ.get("VSI_VIDEO_FRAME_WIDTH", DEFAULT_FRAME_WIDTH)),
        help=f"Output frame width. Default: {DEFAULT_FRAME_WIDTH}",
    )
    parser.add_argument(
        "--frame-height",
        type=int,
        default=int(os.environ.get("VSI_VIDEO_FRAME_HEIGHT", DEFAULT_FRAME_HEIGHT)),
        help=f"Output frame height. Default: {DEFAULT_FRAME_HEIGHT}",
    )
    parser.add_argument(
        "--capture-gray244",
        action="store_true",
        help="Capture/write 244x244 grayscale raw frames to /tmp/video.raw.",
    )
    parser.add_argument(
        "--single-frame",
        action="store_true",
        help="Write one frame and exit.",
    )
    return parser.parse_args()


def prompt_image_from_list(list_dir):
    if not os.path.isdir(list_dir):
        raise FileNotFoundError(f"Image list directory not found: {list_dir}")

    image_exts = {".jpg", ".jpeg", ".png", ".bmp", ".webp"}
    entries = []
    for name in sorted(os.listdir(list_dir)):
        full = os.path.join(list_dir, name)
        if os.path.isfile(full) and os.path.splitext(name.lower())[1] in image_exts:
            entries.append((name, full))

    if not entries:
        raise FileNotFoundError(f"No image files found in: {list_dir}")

    print("Select image:")
    for idx, (name, _) in enumerate(entries, start=1):
        print(f"  {idx}: {name}")

    while True:
        choice = input(f"Enter choice [1-{len(entries)}] (default 1): ").strip()
        if choice == "":
            return entries[0][1]
        if choice.isdigit():
            i = int(choice)
            if 1 <= i <= len(entries):
                return entries[i - 1][1]
        print("Invalid selection. Try again.")


def open_camera(camera_index):
    if not camera_index.isdigit():
        raise ValueError(f"Camera index must be numeric, got '{camera_index}'")

    dev_node = f"/dev/video{int(camera_index)}"
    if os.name != "nt" and not os.path.exists(dev_node):
        return None

    return cv2.VideoCapture(int(camera_index))


def synthetic_frame(frame_idx, frame_width, frame_height):
    x = np.arange(frame_width, dtype=np.uint16)[None, :]
    y = np.arange(frame_height, dtype=np.uint16)[:, None]
    r = np.broadcast_to(((x + frame_idx * 3) & 0xFF), (frame_height, frame_width)).astype(np.uint8)
    g = np.broadcast_to(((y + frame_idx * 2) & 0xFF), (frame_height, frame_width)).astype(np.uint8)
    b = (((x >> 1) + (y >> 1) + frame_idx * 5) & 0xFF).astype(np.uint8)
    return np.dstack((b, g, r))


def frame_size_bytes(raw_format, frame_width, frame_height):
    if raw_format == RAW_FORMAT_RGB888:
        return frame_width * frame_height * 3
    if raw_format == RAW_FORMAT_BGR565:
        return frame_width * frame_height * 2
    if raw_format == RAW_FORMAT_GRAY8:
        return frame_width * frame_height
    raise ValueError(f"Unsupported raw format: {raw_format}")


def encode_raw_frame(frame_bgr, raw_format):
    if raw_format == RAW_FORMAT_RGB888:
        rgb888 = cv2.cvtColor(frame_bgr, cv2.COLOR_BGR2RGB)
        return rgb888.tobytes()

    if raw_format == RAW_FORMAT_BGR565:
        b = frame_bgr[..., 0].astype(np.uint16)
        g = frame_bgr[..., 1].astype(np.uint16)
        r = frame_bgr[..., 2].astype(np.uint16)
        bgr565 = ((b >> 3) << 11) | ((g >> 2) << 5) | (r >> 3)
        return bgr565.astype("<u2").tobytes()

    if raw_format == RAW_FORMAT_GRAY8:
        gray8 = cv2.cvtColor(frame_bgr, cv2.COLOR_BGR2GRAY)
        return gray8.tobytes()

    raise ValueError(f"Unsupported raw format: {raw_format}")


def main():
    args = parse_args()
    if args.image == IMAGE_BROWSE_SENTINEL:
        args.image = prompt_image_from_list(DEFAULT_IMAGE_LIST_DIR)
        print(f"Selected image: {args.image}")

    raw_format = RAW_FORMAT_BGR565 if args.raw_format == "brg565" else args.raw_format
    frame_width = args.frame_width
    frame_height = args.frame_height

    if args.capture_gray244:
        raw_format = RAW_FORMAT_GRAY8
        frame_width = GRAY244_WIDTH
        frame_height = GRAY244_HEIGHT
        args.output_mode = "raw"
        args.raw_output = DEFAULT_RAW_OUTPUT

    input_image = None
    input_video = None
    if args.image:
        if not os.path.isfile(args.image):
            raise FileNotFoundError(f"Image file not found: {args.image}")
        input_image = cv2.imread(args.image, cv2.IMREAD_COLOR)
        if input_image is None:
            raise ValueError(f"Failed to read image: {args.image}")
    if args.video:
        if not os.path.isfile(args.video):
            raise FileNotFoundError(f"Video file not found: {args.video}")
        input_video = args.video
    if input_image is not None and input_video is not None:
        raise ValueError("Please use only one source: --image or --video.")

    if input_image is not None:
        cap = None
    elif input_video is not None:
        cap = cv2.VideoCapture(input_video)
    else:
        cap = open_camera(args.camera_index)
    use_synthetic = (input_image is None) and ((cap is None) or (not cap.isOpened()))
    write_raw = args.output_mode in ("raw", "both")
    write_mp4 = args.output_mode in ("mp4", "both")
    raw_output = args.raw_output
    raw_dir = os.path.dirname(os.path.abspath(raw_output)) or "."
    raw_base = os.path.basename(raw_output)
    tmp_output = os.path.join(raw_dir, f".{raw_base}.{os.getpid()}.tmp")
    raw_frame_size = frame_size_bytes(raw_format, frame_width, frame_height)
    video_writer = None

    if input_image is not None:
        print(f"Using image input: {args.image}")
    elif input_video is not None and not use_synthetic:
        print(f"Using video input: {args.video}")
    elif use_synthetic:
        print(f"No camera available at index {args.camera_index}. Using synthetic frames.")
    else:
        print(f"Reading camera index: {args.camera_index}")

    if write_raw:
        print(f"Writing RAW frames to: {raw_output} @ {args.fps:.2f} FPS ({raw_format})")
        print(f"Using temp file: {tmp_output}")
        if not os.path.exists(raw_output):
            with open(raw_output, "wb") as f:
                f.write(b"\x00" * raw_frame_size)
        with open(raw_output, "r+b"):
            pass
        with open(tmp_output, "wb") as f:
            f.write(b"")

    if write_mp4:
        print(f"Writing MP4 video to: {args.mp4_output} @ {args.fps:.2f} FPS")
        fourcc = cv2.VideoWriter_fourcc(*"mp4v")
        video_writer = cv2.VideoWriter(
            args.mp4_output,
            fourcc,
            max(args.fps, 1.0),
            (frame_width, frame_height),
        )
        if not video_writer.isOpened():
            print(f"Failed to open MP4 writer: {args.mp4_output}")
            if args.output_mode == "mp4":
                raise SystemExit(1)
            print("Continuing with RAW output only.")
            write_mp4 = False
            video_writer = None

    frame_idx = 0
    warned_non_atomic_raw_write = False
    while True:
        if input_image is not None:
            frame = input_image
        elif use_synthetic:
            frame = synthetic_frame(frame_idx, frame_width, frame_height)
        else:
            ret, frame = cap.read()
            if not ret:
                if input_video is not None:
                    print("Video stream ended.")
                else:
                    print("Camera capture failed.")
                break

        frame = cv2.resize(frame, (frame_width, frame_height))
        raw_bytes = encode_raw_frame(frame, raw_format)

        if write_raw:
            try:
                with open(tmp_output, "wb") as f:
                    f.write(raw_bytes)
                    f.flush()
            except PermissionError:
                fd, fresh_tmp = tempfile.mkstemp(prefix=f".{raw_base}.", suffix=".tmp", dir=raw_dir)
                os.close(fd)
                tmp_output = fresh_tmp
                with open(tmp_output, "wb") as f:
                    f.write(raw_bytes)
                    f.flush()
            try:
                os.replace(tmp_output, raw_output)
            except PermissionError:
                if not warned_non_atomic_raw_write:
                    print(f"Warning: cannot atomically replace '{raw_output}'. Falling back to direct writes.")
                    warned_non_atomic_raw_write = True
                with open(raw_output, "wb") as f:
                    f.write(raw_bytes)
                    f.flush()

        if write_mp4 and video_writer is not None:
            video_writer.write(frame)

        frame_idx += 1
        if args.single_frame:
            break
        time.sleep(1.0 / max(args.fps, 1.0))

    if cap is not None:
        cap.release()
    if video_writer is not None:
        video_writer.release()


if __name__ == "__main__":
    main()
