#!/usr/bin/env bash
set -euo pipefail

# Run only in container/target env.
if [[ ! -f /.dockerenv ]] && ! grep -qaE '(docker|containerd|podman)' /proc/1/cgroup 2>/dev/null; then
  echo "ERROR: run inside container/target." >&2
  echo "Use: ./scripts/host-docker-dev.sh shell" >&2
  exit 1
fi

usage() {
  cat <<USAGE
Usage: $(basename "$0") --onnx <path> --input-op <name> --calib-npy <path> [options]

Required:
  --onnx PATH          Source ONNX model.
  --input-op NAME      Input tensor name for onnx2tf -cind.
  --calib-npy PATH     Calibration tensor (.npy), NHWC float32 [0..1].

Options:
  --work-dir PATH      Output folder for onnx2tf artifacts.
                       default: <onnx-dir>/onnx2tf_<onnx-stem>_int8
  --accelerator-config Vela target (default: ethos-u85-2048)
  --vela-config PATH   Vela .ini config
                       default: /home/giahuy/workspace/sse-320/sw/vela-ethosu/models/yolo26/u85_eval_with_TA_config_400_MHz.ini
  --system-config NAME default: Ethos_U85_400MHz_SRAM_3.2_GBs_Flash_0.05_GBs
  --memory-mode NAME   default: Sram_Only
  --output-dir PATH    Vela output dir. default: <onnx-dir>/vela_out_yolo26n
  --keep-going         Continue even if Vela fails (for debugging logs)
  -h, --help           Show this help.
USAGE
}

if ! command -v onnx2tf >/dev/null 2>&1; then
  echo "ERROR: onnx2tf not found. Install in venv: pip install onnx2tf" >&2
  exit 1
fi
if ! command -v vela >/dev/null 2>&1; then
  echo "ERROR: vela not found. Install in venv: pip install ethos-u-vela" >&2
  exit 1
fi

ONNX_PATH=""
INPUT_OP=""
CALIB_NPY=""
WORK_DIR=""
ACCELERATOR_CONFIG="ethos-u85-2048"
VELA_CONFIG="/home/giahuy/workspace/sse-320/sw/vela-ethosu/models/yolo26/u85_eval_with_TA_config_400_MHz.ini"
SYSTEM_CONFIG="Ethos_U85_400MHz_SRAM_3.2_GBs_Flash_0.05_GBs"
MEMORY_MODE="Sram_Only"
OUTPUT_DIR=""
KEEP_GOING=0

while [[ $# -gt 0 ]]; do
  case "$1" in
    --onnx)
      ONNX_PATH="$2"; shift 2 ;;
    --input-op)
      INPUT_OP="$2"; shift 2 ;;
    --calib-npy)
      CALIB_NPY="$2"; shift 2 ;;
    --work-dir)
      WORK_DIR="$2"; shift 2 ;;
    --accelerator-config)
      ACCELERATOR_CONFIG="$2"; shift 2 ;;
    --vela-config)
      VELA_CONFIG="$2"; shift 2 ;;
    --system-config)
      SYSTEM_CONFIG="$2"; shift 2 ;;
    --memory-mode)
      MEMORY_MODE="$2"; shift 2 ;;
    --output-dir)
      OUTPUT_DIR="$2"; shift 2 ;;
    --keep-going)
      KEEP_GOING=1; shift ;;
    -h|--help)
      usage; exit 0 ;;
    *)
      echo "Unknown arg: $1" >&2
      usage
      exit 1 ;;
  esac
done

if [[ -z "$ONNX_PATH" || -z "$INPUT_OP" || -z "$CALIB_NPY" ]]; then
  usage
  exit 1
fi
if [[ ! -f "$ONNX_PATH" ]]; then
  echo "ERROR: missing ONNX: $ONNX_PATH" >&2
  exit 1
fi
if [[ ! -f "$CALIB_NPY" ]]; then
  echo "ERROR: missing calib npy: $CALIB_NPY" >&2
  exit 1
fi
if [[ ! -f "$VELA_CONFIG" ]]; then
  echo "ERROR: missing Vela config: $VELA_CONFIG" >&2
  exit 1
fi

ONNX_DIR="$(cd -- "$(dirname -- "$ONNX_PATH")" && pwd)"
ONNX_STEM="$(basename "$ONNX_PATH" .onnx)"

if [[ -z "$WORK_DIR" ]]; then
  WORK_DIR="$ONNX_DIR/onnx2tf_${ONNX_STEM}_int8"
fi
if [[ -z "$OUTPUT_DIR" ]]; then
  OUTPUT_DIR="$ONNX_DIR/vela_out_yolo26n"
fi

mkdir -p "$WORK_DIR" "$OUTPUT_DIR"

echo "[1/3] ONNX -> TFLite (+ INT8 outputs)"
onnx2tf \
  -i "$ONNX_PATH" \
  -o "$WORK_DIR" \
  -oiqt \
  -cind "$INPUT_OP" "$CALIB_NPY" "[[[[0.0,0.0,0.0]]]]" "[[[[1.0,1.0,1.0]]]]"

FULL_INT8_TFLITE="$WORK_DIR/${ONNX_STEM}_full_integer_quant.tflite"
if [[ ! -f "$FULL_INT8_TFLITE" ]]; then
  echo "ERROR: expected full-int8 model not found: $FULL_INT8_TFLITE" >&2
  echo "Check onnx2tf logs and input-op/calibration settings." >&2
  exit 1
fi

echo "[2/3] Vela compile"
set +e
vela "$FULL_INT8_TFLITE" \
  --accelerator-config "$ACCELERATOR_CONFIG" \
  --config "$VELA_CONFIG" \
  --system-config "$SYSTEM_CONFIG" \
  --memory-mode "$MEMORY_MODE" \
  --output-dir "$OUTPUT_DIR"
VELA_RC=$?
set -e

echo "[3/3] Summary"
echo "ONNX:           $ONNX_PATH"
echo "Calib NPY:      $CALIB_NPY"
echo "Input OP:       $INPUT_OP"
echo "onnx2tf out:    $WORK_DIR"
echo "INT8 tflite:    $FULL_INT8_TFLITE"
echo "Vela out:       $OUTPUT_DIR"

if [[ $VELA_RC -ne 0 ]]; then
  echo ""
  echo "Vela failed with code: $VELA_RC" >&2
  echo "If logs include many float/unsupported-op warnings, this YOLO export likely contains postprocess ops" >&2
  echo "(e.g. TopK/Gather/FloorMod/Cast). Export a deployment ONNX without decode/NMS for Ethos-U." >&2
  if [[ "$KEEP_GOING" -eq 1 ]]; then
    exit 0
  fi
  exit "$VELA_RC"
fi

echo "Done."
