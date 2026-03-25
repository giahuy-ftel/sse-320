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
Usage: $(basename "$0") --input-tflite <path> --model-name <name> [options]

Required:
  --input-tflite PATH   Source .tflite model file.
  --model-name NAME     Output model folder name.

Options:
  --accelerator-config  Vela target (default: ethos-u85-2048)
  --input-size N        Generate input.h with N bytes (default: 1)
  --arena-size N        TENSOR_ARENA_SIZE in model.h (default: 200000)
  --sync-zephyr         Copy generated headers into Zephyr tflm_ethosu model folder.
  -h, --help            Show this help.
USAGE
}

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd -- "${SCRIPT_DIR}/.." && pwd)"

INPUT_TFLITE=""
MODEL_NAME=""
ACCELERATOR_CONFIG="ethos-u85-2048"
INPUT_SIZE=1
ARENA_SIZE=200000
SYNC_ZEPHYR=0

while [[ $# -gt 0 ]]; do
  case "$1" in
    --input-tflite)
      INPUT_TFLITE="$2"; shift 2 ;;
    --model-name)
      MODEL_NAME="$2"; shift 2 ;;
    --accelerator-config)
      ACCELERATOR_CONFIG="$2"; shift 2 ;;
    --input-size)
      INPUT_SIZE="$2"; shift 2 ;;
    --arena-size)
      ARENA_SIZE="$2"; shift 2 ;;
    --sync-zephyr)
      SYNC_ZEPHYR=1; shift ;;
    -h|--help)
      usage; exit 0 ;;
    *)
      echo "Unknown arg: $1" >&2
      usage
      exit 1 ;;
  esac
done

if [[ -z "$INPUT_TFLITE" || -z "$MODEL_NAME" ]]; then
  usage
  exit 1
fi

if ! command -v vela >/dev/null 2>&1; then
  echo "ERROR: vela not found. Install in venv: pip install ethos-u-vela" >&2
  exit 1
fi
if ! command -v xxd >/dev/null 2>&1; then
  echo "ERROR: xxd not found. Install: sudo apt-get install -y xxd" >&2
  exit 1
fi
if [[ ! -f "$INPUT_TFLITE" ]]; then
  echo "ERROR: missing input model: $INPUT_TFLITE" >&2
  exit 1
fi

OUT_DIR="$ROOT_DIR/sw/vela-ethosu/models/$MODEL_NAME"
mkdir -p "$OUT_DIR"

TMP_DIR="$(mktemp -d)"
trap 'rm -rf "$TMP_DIR"' EXIT

echo "[1/4] Vela compile"
vela "$INPUT_TFLITE" --accelerator-config "$ACCELERATOR_CONFIG" --output-dir "$TMP_DIR" ${VELA_EXTRA_ARGS:-}

STEM="$(basename "$INPUT_TFLITE" .tflite)"
VELA_TFLITE="$TMP_DIR/${STEM}_vela.tflite"
[[ -f "$VELA_TFLITE" ]] || { echo "ERROR: expected $VELA_TFLITE not found" >&2; exit 1; }

XXD_TMP="$TMP_DIR/model_xxd.h"
xxd -i "$VELA_TFLITE" > "$XXD_TMP"

echo "[2/4] Generate model.h"
{
  cat <<HDR
const char *modelName = "$MODEL_NAME";

#if defined(CONFIG_TAINT_BLOBS_TFLM_ETHOSU)
#define TENSOR_ARENA_SIZE $ARENA_SIZE
#else
#define TENSOR_ARENA_SIZE $ARENA_SIZE
#endif

#if CONFIG_DCACHE_LINE_SIZE > 16
#define NPU_ALIGN CONFIG_DCACHE_LINE_SIZE
#else
#define NPU_ALIGN 16
#endif

#if (defined(CONFIG_SOC_SERIES_MPS3) || defined(CONFIG_SOC_SERIES_MPS4)) && \\
    DT_NODE_HAS_STATUS(DT_NODELABEL(ddr4), okay)
#define TENSOR_ARENA_ATTR __aligned(NPU_ALIGN) __attribute__((section("tflm_arena")))
#define MODEL_ATTR        __aligned(NPU_ALIGN) __attribute__((section(".rodata.tflm_model")))
#else
#define TENSOR_ARENA_ATTR __aligned(NPU_ALIGN) __attribute__((section(".noinit.tflm_arena")))
#define MODEL_ATTR        __aligned(NPU_ALIGN) __attribute__((section(".rodata.tflm_model")))
#endif
HDR
  sed -E '1s/^unsigned char .*= \{/MODEL_ATTR uint8_t networkModelData[] = {/; /_len =/d' "$XXD_TMP"
} > "$OUT_DIR/model.h"

echo "[3/4] Generate input/output headers"
cat > "$OUT_DIR/input.h" <<INP
#if (defined(CONFIG_SOC_SERIES_MPS3) || defined(CONFIG_SOC_SERIES_MPS4)) && \\
    DT_NODE_HAS_STATUS(DT_NODELABEL(ddr4), okay)
#define INPUT_ATTR __aligned(4) __attribute__((section("tflm_input")))
#else
#define INPUT_ATTR __aligned(4) __attribute__((section(".rodata.tflm_input")))
#endif

/* Placeholder input buffer for inference-check. */
INPUT_ATTR uint8_t inputData[$INPUT_SIZE] = { 0 };
INP

cat > "$OUT_DIR/output.h" <<'OUT'
#if (defined(CONFIG_SOC_SERIES_MPS3) || defined(CONFIG_SOC_SERIES_MPS4)) && \
    DT_NODE_HAS_STATUS(DT_NODELABEL(ddr4), okay)
#define OUTPUT_ATTR __aligned(4) __attribute__((section("tflm_output")))
#else
#define OUTPUT_ATTR __aligned(4) __attribute__((section(".rodata.tflm_output")))
#endif

/* Inference-check mode: skip strict expected-output compare. */
#define MODEL_DISABLE_EXPECTED_OUTPUT_CHECK 1
OUTPUT_ATTR uint8_t expectedOutputData[] = { 0x00 };
OUT

echo "[4/4] Write notes"
cat > "$OUT_DIR/README.md" <<TXT
Model folder: $MODEL_NAME

Source tflite: $INPUT_TFLITE
Accelerator: $ACCELERATOR_CONFIG

This folder is generated for inference-check first.
If runtime says input tensor mismatch, update input.h size.
TXT

if [[ "$SYNC_ZEPHYR" -eq 1 ]]; then
  Z_DIR="$ROOT_DIR/sw/zephyrproject/zephyr/samples/modules/tflite-micro/tflm_ethosu/src/models/$MODEL_NAME"
  mkdir -p "$Z_DIR"
  cp -f "$OUT_DIR/model.h" "$OUT_DIR/input.h" "$OUT_DIR/output.h" "$OUT_DIR/README.md" "$Z_DIR/"
  echo "Synced to Zephyr sample: $Z_DIR"
fi

echo "Done: $OUT_DIR"
