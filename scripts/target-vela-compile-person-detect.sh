#!/usr/bin/env bash
set -euo pipefail

# Must run in container/target environment, not on host.
if [[ ! -f /.dockerenv ]] && ! grep -qaE '(docker|containerd|podman)' /proc/1/cgroup 2>/dev/null; then
  echo "ERROR: This script is for target/container environment." >&2
  echo "Run: ./scripts/host-docker-dev.sh shell" >&2
  exit 1
fi

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd -- "${SCRIPT_DIR}/.." && pwd)"

INPUT_TFLITE_DEFAULT="${ROOT_DIR}/sw/zephyrproject/optional/modules/lib/tflite-micro/tensorflow/lite/micro/models/person_detect.tflite"
OUTPUT_MODEL_DIR_DEFAULT="${ROOT_DIR}/sw/vela-ethosu/models/person_detection_int8"

INPUT_TFLITE="${INPUT_TFLITE:-${INPUT_TFLITE_DEFAULT}}"
OUTPUT_MODEL_DIR="${OUTPUT_MODEL_DIR:-${OUTPUT_MODEL_DIR_DEFAULT}}"
ACCELERATOR_CONFIG="${ACCELERATOR_CONFIG:-ethos-u85-2048}"
TENSOR_ARENA_SIZE="${TENSOR_ARENA_SIZE:-120000}"

if ! command -v vela >/dev/null 2>&1; then
  echo "ERROR: 'vela' command not found." >&2
  echo "Install with: pip install --upgrade ethos-u-vela" >&2
  exit 1
fi

if ! command -v xxd >/dev/null 2>&1; then
  echo "ERROR: 'xxd' command not found." >&2
  echo "Install with: sudo apt-get install -y xxd" >&2
  exit 1
fi

if [[ ! -f "${INPUT_TFLITE}" ]]; then
  echo "ERROR: input model not found: ${INPUT_TFLITE}" >&2
  exit 1
fi

mkdir -p "${OUTPUT_MODEL_DIR}"

tmpdir="$(mktemp -d)"
cleanup() {
  rm -rf "${tmpdir}"
}
trap cleanup EXIT

echo "[1/3] Vela compile"
echo "  input:        ${INPUT_TFLITE}"
echo "  accelerator:  ${ACCELERATOR_CONFIG}"
vela "${INPUT_TFLITE}" \
  --accelerator-config "${ACCELERATOR_CONFIG}" \
  --output-dir "${tmpdir}" \
  ${VELA_EXTRA_ARGS:-}

input_base="$(basename -- "${INPUT_TFLITE}")"
input_stem="${input_base%.tflite}"
vela_tflite="${tmpdir}/${input_stem}_vela.tflite"

if [[ ! -f "${vela_tflite}" ]]; then
  echo "ERROR: expected Vela output missing: ${vela_tflite}" >&2
  echo "Check Vela logs above; you may need ACCELERATOR_CONFIG/VELA_EXTRA_ARGS." >&2
  exit 1
fi

model_tmp="${tmpdir}/model_xxd.h"
xxd -i "${vela_tflite}" > "${model_tmp}"

OUTPUT_MODEL_H="${OUTPUT_MODEL_DIR}/model.h"

echo "[2/3] Generate ${OUTPUT_MODEL_H}"
{
  cat <<HDR
const char *modelName = "person_detection_int8";

#if defined(CONFIG_TAINT_BLOBS_TFLM_ETHOSU)
#define TENSOR_ARENA_SIZE ${TENSOR_ARENA_SIZE}
#else
#define TENSOR_ARENA_SIZE ${TENSOR_ARENA_SIZE}
#endif

#if CONFIG_DCACHE_LINE_SIZE > 16
#define NPU_ALIGN CONFIG_DCACHE_LINE_SIZE
#else
#define NPU_ALIGN 16
#endif

#if (defined(CONFIG_SOC_SERIES_MPS3) || defined(CONFIG_SOC_SERIES_MPS4)) && \
    DT_NODE_HAS_STATUS(DT_NODELABEL(ddr4), okay)
#define TENSOR_ARENA_ATTR __aligned(NPU_ALIGN) __attribute__((section("tflm_arena")))
#define MODEL_ATTR        __aligned(NPU_ALIGN) __attribute__((section(".rodata.tflm_model")))
#else
#define TENSOR_ARENA_ATTR __aligned(NPU_ALIGN) __attribute__((section(".noinit.tflm_arena")))
#define MODEL_ATTR        __aligned(NPU_ALIGN) __attribute__((section(".rodata.tflm_model")))
#endif
HDR
  sed -E '1s/^unsigned char .*= \{/MODEL_ATTR uint8_t networkModelData[] = {/; /_len =/d' "${model_tmp}"
} > "${OUTPUT_MODEL_H}"

echo "[3/3] Done"
echo "  generated: ${OUTPUT_MODEL_H}"
echo "  mode: full Ethos-U path requires CONFIG_TAINT_BLOBS_TFLM_ETHOSU=y"
