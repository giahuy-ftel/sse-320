import cv2
import time
import os
import argparse
import tempfile
import numpy as np

DEFAULT_FRAME_WIDTH = 480
DEFAULT_FRAME_HEIGHT = 320
GRAY244_WIDTH = 244
GRAY244_HEIGHT = 244
RAW_FORMAT_RGB888 = "rgb888"
RAW_FORMAT_BGR565 = "bgr565"
RAW_FORMAT_GRAY8 = "gray8"
DEFAULT_INPUT_MP4 = os.path.join(os.path.dirname(__file__), "test.mp4")
DEFAULT_RAW_OUTPUT = "/tmp/video.raw"
DEFAULT_MP4_OUTPUT = os.path.join(os.path.dirname(__file__), "video_capture.mp4")
DEFAULT_FPS = 15.0


def parse_args():
    parser = argparse.ArgumentParser(description="Generate/write raw frames for VSI.")
    parser.add_argument(
        "--source",
        default=os.environ.get("VSI_VIDEO_SOURCE", DEFAULT_INPUT_MP4),
        help=f"Camera index (e.g. 0) or video file path. Default: {DEFAULT_INPUT_MP4}",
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
        default=os.environ.get("VSI_VIDEO_RAW_FORMAT", RAW_FORMAT_RGB888),
        help="RAW pixel format: rgb888, bgr565, or gray8 (brg565 alias accepted). Default: rgb888",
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


def open_capture(source):
    if source.isdigit():
        # On Linux hosts, avoid noisy OpenCV errors when no /dev/videoX exists.
        dev_node = f"/dev/video{int(source)}"
        if os.name != "nt" and not os.path.exists(dev_node):
            return None
        return cv2.VideoCapture(int(source))
    return cv2.VideoCapture(source)


def synthetic_frame(frame_idx, frame_width, frame_height):
    # Deterministic test pattern for headless hosts with no webcam.
    x = np.arange(frame_width, dtype=np.uint16)[None, :]
    y = np.arange(frame_height, dtype=np.uint16)[:, None]
    r = np.broadcast_to(((x + frame_idx * 3) & 0xFF), (frame_height, frame_width)).astype(np.uint8)
    g = np.broadcast_to(((y + frame_idx * 2) & 0xFF), (frame_height, frame_width)).astype(np.uint8)
    b = (((x >> 1) + (y >> 1) + frame_idx * 5) & 0xFF).astype(np.uint8)
    return np.dstack((b, g, r))  # BGR for consistency with OpenCV capture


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
        # Little-endian 16-bit pixels for the target memory layout.
        return bgr565.astype("<u2").tobytes()

    if raw_format == RAW_FORMAT_GRAY8:
        gray8 = cv2.cvtColor(frame_bgr, cv2.COLOR_BGR2GRAY)
        return gray8.tobytes()

    raise ValueError(f"Unsupported raw format: {raw_format}")


args = parse_args()
raw_format = RAW_FORMAT_BGR565 if args.raw_format == "brg565" else args.raw_format
frame_width = args.frame_width
frame_height = args.frame_height

if args.capture_gray244:
    raw_format = RAW_FORMAT_GRAY8
    frame_width = GRAY244_WIDTH
    frame_height = GRAY244_HEIGHT
    args.output_mode = "raw"
    args.raw_output = DEFAULT_RAW_OUTPUT

cap = open_capture(args.source)
source_is_camera_index = args.source.isdigit()
source_opened = (cap is not None) and cap.isOpened()
use_synthetic = source_is_camera_index and (not source_opened)
write_raw = args.output_mode in ("raw", "both")
write_mp4 = args.output_mode in ("mp4", "both")
video_writer = None
raw_output = args.raw_output
raw_dir = os.path.dirname(os.path.abspath(raw_output)) or "."
raw_base = os.path.basename(raw_output)
tmp_output = os.path.join(raw_dir, f".{raw_base}.{os.getpid()}.tmp")
raw_frame_size = frame_size_bytes(raw_format, frame_width, frame_height)

if (not source_is_camera_index) and (not source_opened):
    print(f"Failed to open video file source: {args.source}")
    raise SystemExit(2)
elif use_synthetic:
    print(f"No camera source available ('{args.source}'). Using synthetic frames.")
else:
    print(f"Reading video source: {args.source}")

if write_raw:
    print(f"Writing RAW frames to: {raw_output} @ {args.fps:.2f} FPS ({raw_format})")
    print(f"Using temp file: {tmp_output}")
if write_mp4:
    print(f"Writing MP4 video to: {args.mp4_output} @ {args.fps:.2f} FPS")

if write_raw and not os.path.exists(raw_output):
    with open(raw_output, 'wb') as f:
        f.write(b'\x00' * raw_frame_size)

if write_raw:
    try:
        with open(raw_output, "r+b"):
            pass
    except PermissionError as e:
        print(f"Cannot write RAW output file '{raw_output}': {e}")
        raise SystemExit(1)

if write_raw:
    # Pre-flight temp file access so failures are reported early and clearly.
    try:
        with open(tmp_output, "wb") as f:
            f.write(b"")
    except PermissionError as e:
        print(f"Cannot create temp output file '{tmp_output}': {e}")
        raise SystemExit(1)

if write_mp4:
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
    if use_synthetic:
        frame = synthetic_frame(frame_idx, frame_width, frame_height)
    else:
        ret, frame = cap.read()
        if not ret:
            # Loop video files continuously for stable VSI streaming.
            if not source_is_camera_index:
                cap.release()
                cap = open_capture(args.source)
                if (cap is not None) and cap.isOpened():
                    continue
            print("Video source ended or capture failed.")
            break

    # Resize frame to target resolution.
    frame = cv2.resize(frame, (frame_width, frame_height))
    raw_bytes = encode_raw_frame(frame, raw_format)

    if write_raw:
        # Atomic update: write complete frame to temp file, then replace target.
        # This avoids VSI reading half-written frames.
        try:
            with open(tmp_output, 'wb') as f:
                f.write(raw_bytes)
                f.flush()
        except PermissionError:
            # If a temp path unexpectedly becomes inaccessible, pick a fresh one.
            fd, fresh_tmp = tempfile.mkstemp(prefix=f".{raw_base}.", suffix=".tmp", dir=raw_dir)
            os.close(fd)
            tmp_output = fresh_tmp
            with open(tmp_output, 'wb') as f:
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
        # OpenCV VideoWriter expects BGR frames.
        video_writer.write(frame)

    frame_idx += 1
    if args.single_frame:
        break
    time.sleep(1.0 / max(args.fps, 1.0))

if cap is not None:
    cap.release()
if video_writer is not None:
    video_writer.release()
if write_raw and os.path.exists(tmp_output):
    try:
        os.remove(tmp_output)
    except OSError:
        pass
