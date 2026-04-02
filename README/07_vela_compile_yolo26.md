# 07 - Vela Compile YOLO26 (ONNX -> TFLite -> Ethos-U85)

This note shows how to compile YOLO26 models from:

`/home/$USER/workspace/sse-320/sw/vela-ethosu/models/yolo26`

using:

1. `onnx2tf` to convert ONNX to TFLite
2. quantize float TFLite to INT8
3. `vela` to compile INT8 TFLite for Ethos-U85

## 1) Enter target env (do not reuse `.venv` for conversion/vela)

```bash
cd /home/$USER/workspace/sse-320/sw/zephyrproject
```

`onnx2tf` and `ethos-u-vela` have conflicting pinned dependencies:

- `onnx2tf==2.4.0` requires `flatbuffers==25.12.19`
- `ethos-u-vela==5.0.0` requires `flatbuffers==24.3.25`

Because of that, use two isolated virtual environments and never install both in the same env.

Create tool environments:

```bash
# 1) ONNX -> TFLite env
python3 -m venv .venv-onnx2tf
source .venv-onnx2tf/bin/activate
python -m pip install -U pip wheel "setuptools<81"
python -m pip install onnx2tf==2.4.0
deactivate

# 2) Vela compile env
python3 -m venv .venv-vela
source .venv-vela/bin/activate
python -m pip install -U pip wheel "setuptools<81"
python -m pip install ethos-u-vela==5.0.0
deactivate
```

Quick check:

```bash
source .venv-onnx2tf/bin/activate && python -m pip show onnx2tf flatbuffers && deactivate
source .venv-vela/bin/activate && python -m pip show ethos-u-vela flatbuffers && deactivate
```

## 2) Go to YOLO26 model folder

```bash
cd /home/$USER/workspace/sse-320/sw/vela-ethosu/models/yolo26
ls -1 *.onnx
```

Current ONNX files:

- `yolo26n_crowdhuman_fp32_best.onnx`
- `yolo26n_qat_like_v2_musgd_best.onnx`

## 3) Convert ONNX -> TFLite (onnx2tf)

Activate `onnx2tf` env first:

```bash
cd /home/$USER/workspace/sse-320/sw/vela-ethosu/models/yolo26
source /home/$USER/workspace/sse-320/sw/zephyrproject/.venv-onnx2tf/bin/activate
```

Use the conversion command format:

```bash
onnx2tf -i model.onnx -o out_dir
```

Example for your QAT-like model:

```bash
onnx2tf -i yolo26n_qat_like_v2_musgd_best.onnx -o ./onnx2tf_yolo26n_qat
```

Example for crowdhuman model:

```bash
onnx2tf -i yolo26n_crowdhuman_fp32_best.onnx -o ./onnx2tf_yolo26n_crowdhuman
```

Check generated `.tflite` files:

```bash
find ./onnx2tf_yolo26n_qat -name "*.tflite"
find ./onnx2tf_yolo26n_crowdhuman -name "*.tflite"
```

```bash
deactivate
```

Pick one output `.tflite` file for Vela (example variable below):

```bash
TFLITE_IN="./onnx2tf_yolo26n_qat/<your_model>.tflite"
```

## 4) Quantize FP model to INT8 (required before Vela)

Ethos-U flow should use INT8/full-integer quantized model.

`onnx2tf` can generate INT8 TFLite directly with `-oiqt`, but you must provide calibration data (`.npy`) using `-cind`.

`calib_input.npy` means a NumPy tensor used for calibration with shape:

- `[N, H, W, C]` (NHWC)
- `float32`
- values normalized to `0..1`

Quick way to create it from images:

```bash
python3 - <<'PY'
import glob
import numpy as np
from PIL import Image

# Adjust these to your model input
H, W = 640, 640
IMG_GLOB = "./calib_images/*.jpg"   # put calibration images here
OUT = "./calib_input.npy"
MAX_N = 32

imgs = []
for p in sorted(glob.glob(IMG_GLOB))[:MAX_N]:
    im = Image.open(p).convert("RGB").resize((W, H))
    arr = np.asarray(im, dtype=np.float32) / 255.0
    imgs.append(arr)

if not imgs:
    raise SystemExit("No images found for calibration. Put jpg files in ./calib_images/")

x = np.stack(imgs, axis=0).astype(np.float32)  # [N,H,W,3]
np.save(OUT, x)
print("saved:", OUT, "shape:", x.shape, "dtype:", x.dtype, "min/max:", float(x.min()), float(x.max()))
PY
```

Install Pillow if missing:

```bash
source /home/$USER/workspace/sse-320/sw/zephyrproject/.venv-onnx2tf/bin/activate
python -m pip install -U pillow
```

Example:

```bash
# 1) Prepare calibration numpy (NHWC, float32, normalized to 0..1)
#    Replace input_op_name with your real model input tensor name.
#
# 2) Run int8 quantization export
onnx2tf \
  -i yolo26n_crowdhuman_fp32_best.onnx \
  -o ./onnx2tf_yolo26n_crowdhuman_int8 \
  -oiqt \
  -cind input_op_name ./calib_input.npy "[[[[0.0,0.0,0.0]]]]" "[[[[1.0,1.0,1.0]]]]"
```

Find quantized outputs:

```bash
find ./onnx2tf_yolo26n_crowdhuman_int8 -name "*integer*quant*.tflite"
```

Use full-int8 output for Vela (example):

```bash
TFLITE_IN="./onnx2tf_yolo26n_crowdhuman_int8/yolo26n_crowdhuman_fp32_best_full_integer_quant.tflite"
```

```bash
deactivate
```

## 5) Compile TFLite with Vela

Activate Vela env first:

```bash
cd /home/$USER/workspace/sse-320/sw/vela-ethosu/models/yolo26
source /home/$USER/workspace/sse-320/sw/zephyrproject/.venv-vela/bin/activate
```

Direct Vela command:

```bash
VELA_CFG="./u85_eval_with_TA_config_400_MHz.ini"

vela "$TFLITE_IN" \
  --accelerator-config ethos-u85-2048 \
  --config "$VELA_CFG" \
  --system-config Ethos_U85_400MHz_SRAM_3.2_GBs_Flash_0.05_GBs \
  --memory-mode Sram_Only \
  --output-dir ./vela_out_yolo26n
```

Compiled output model:

```bash
./vela_out_yolo26n/*_vela.tflite
```

```bash
deactivate
```

## 6) Optional: generate Zephyr model headers (recommended)

Use repo helper script to generate `model.h`, `input.h`, `output.h` under `sw/vela-ethosu/models/<model-name>/` and optionally sync into Zephyr sample.

```bash
cd /home/$USER/workspace/sse-320

# Adjust --input-size to your model input bytes.
# Example below uses 640x640x3 = 1228800 bytes.
./scripts/target-vela-compile-model.sh \
  --input-tflite /home/$USER/workspace/sse-320/sw/vela-ethosu/models/yolo26/onnx2tf_yolo26n_crowdhuman_int8/<your_model>_full_integer_quant.tflite \
  --model-name yolo26n_qat_vela \
  --input-size 1228800 \
  --arena-size 1200000 \
  --sync-zephyr
```

If you need extra Vela system settings, pass them via `VELA_EXTRA_ARGS`:

```bash
VELA_EXTRA_ARGS="--config /home/$USER/workspace/sse-320/sw/vela-ethosu/models/yolo26/u85_eval_with_TA_config_400_MHz.ini --system-config Ethos_U85_400MHz_SRAM_3.2_GBs_Flash_0.05_GBs --memory-mode Sram_Only" \
./scripts/target-vela-compile-model.sh \
  --input-tflite /abs/path/model.tflite \
  --model-name yolo26n_qat_vela \
  --input-size 1228800 \
  --arena-size 1200000 \
  --sync-zephyr
```

## 7) Notes

- Run these commands inside the Docker target container (`./scripts/host-docker-dev.sh shell`).
- `target-vela-compile-model.sh` requires `vela` and `xxd`.
- If output tensor checks fail at runtime, keep `MODEL_DISABLE_EXPECTED_OUTPUT_CHECK` enabled (already set by script output).
- If `input.h` size mismatches your model input tensor, update `--input-size` and regenerate.
- If Vela prints many `unsupported DataType Float32` warnings, verify `TFLITE_IN` points to `*_full_integer_quant.tflite` (not `*_float32.tflite` or `*_float16.tflite`).

## 8) Known Limitation for This YOLO26 Export

Even with `*_full_integer_quant.tflite`, this YOLO26 export still contains post-processing graph parts (e.g. `TOPK_V2`, `GATHER_ND`, `FLOOR_MOD`, multiple `CAST`, mixed float/int paths).

On current Vela flow this can lead to:

- many unsupported-op warnings
- `Could not find a valid OFM microblock for Add with 64-bit input`
- possible `Segmentation fault` during compilation

This means the model needs graph cleanup for Ethos-U deployment:

1. Export a deployment model without decode/NMS/post-processing ops inside the network graph.
2. Keep only backbone/head tensors for NPU; run decode/NMS on CPU side in application code.
3. Re-quantize and re-run Vela on that trimmed model.

Quick sanity command:

```bash
find ./onnx2tf_yolo26n_crowdhuman_int8 -name "*full_integer_quant.tflite"
```

Use that file with Vela:

```bash
vela ./onnx2tf_yolo26n_crowdhuman_int8/yolo26n_crowdhuman_fp32_best_full_integer_quant.tflite \
  --accelerator-config ethos-u85-2048 \
  --config ./u85_eval_with_TA_config_400_MHz.ini \
  --system-config Ethos_U85_400MHz_SRAM_3.2_GBs_Flash_0.05_GBs \
  --memory-mode Sram_Only \
  --output-dir ./vela_out_yolo26n
```

## 9) Troubleshooting

### Conflict loop between `onnx2tf` and `ethos-u-vela`

Symptom:

- install `onnx2tf` -> `flatbuffers` becomes `25.12.19`
- install `ethos-u-vela` -> `flatbuffers` is downgraded to `24.3.25`
- tools break each other repeatedly

Fix:

1. Delete and recreate `.venv-onnx2tf` and `.venv-vela` as in section 1.
2. Keep Zephyr build env (`.venv`) separate from conversion/compiler envs.
3. Always run `onnx2tf` only in `.venv-onnx2tf`; run `vela` only in `.venv-vela`.

### `ModuleNotFoundError: No module named 'pkg_resources'` when installing `ethos-u-vela`

This usually happens when building in an incompatible Python/package-build environment.

1. Ensure you are in the Zephyr target container and using the project venv:

```bash
cd /home/$USER/workspace/sse-320/sw/zephyrproject
source .venv-vela/bin/activate
python --version
```

2. If your Python is `3.12` and install fails, try pinning build tooling then retry:

```bash
python -m pip install -U "setuptools<81" "setuptools_scm<8" wheel
python -m pip install --no-build-isolation ethos-u-vela
```

3. If still failing, create a clean venv with Python `3.10` or `3.11` and install there.

## 10) One-Command Helper (repo root)

You can run everything (onnx2tf + int8 quant + vela) from repo root with:

```bash
cd /home/$USER/workspace/sse-320
./scripts/target-yolo26-onnx2vela.sh \
  --onnx /home/$USER/workspace/sse-320/sw/vela-ethosu/models/yolo26/yolo26n_crowdhuman_fp32_best.onnx \
  --input-op images \
  --calib-npy /home/$USER/workspace/sse-320/sw/vela-ethosu/models/yolo26/calib_input.npy
```

Notes:

- Replace `--input-op images` with your real ONNX input tensor name.
- By default, the script uses:
  - `/home/$USER/workspace/sse-320/sw/vela-ethosu/models/yolo26/u85_eval_with_TA_config_400_MHz.ini`
- The helper script should be run from a shell where both `.venv-onnx2tf` and `.venv-vela` were prepared.
- Run `./scripts/target-yolo26-onnx2vela.sh -h` for all options.
