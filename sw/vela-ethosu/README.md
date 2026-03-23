# Ethos-U Model Guide for Zephyr (SSE-320)

This guide shows how to prepare and use a model for Ethos-U on Zephyr in this repo.

## 0) Scope

- Target board: `mps4/corstone320/fvp`
- NPU target: `ethos-u85-2048`
- Sample app: `zephyr/samples/modules/tflite-micro/tflm_ethosu`
- Model folder in sample: `src/models/<your_model_name>`

## 1) Requirements (inside Docker target)

```bash
cd /home/$USER/workspace/sse-320/sw/zephyrproject
source .venv/bin/activate

python -m pip install --upgrade pip
python -m pip install "numpy<2" ethos-u-vela
```

Also ensure `xxd` exists in container:

```bash
sudo apt-get update
sudo apt-get install -y xxd
```

## 2) Prepare Input Model

You need an **INT8 quantized** `.tflite` model.

Example input path used in this repo:

`sw/zephyrproject/optional/modules/lib/tflite-micro/tensorflow/lite/micro/models/person_detect.tflite`

## 3) Compile Model with Vela (Ethos-U)

Use the repo helper script:

```bash
cd /home/$USER/workspace/sse-320
ACCELERATOR_CONFIG=ethos-u85-2048 ./scripts/target-vela-compile-person-detect.sh
```

This generates:

- `sw/vela-ethosu/models/person_detection_int8/model.h`

## 4) Create/Update Model Folder

Create a model folder under:

`sw/vela-ethosu/models/`

Expected files:

- `model.h` (Vela-compiled model as `networkModelData[]`)
- `input.h` (input tensor bytes)
- `output.h` (expected output bytes for validation)

Use `person_detection_int8` as a template in `sw/vela-ethosu/models/`.

## 5) Build Zephyr with Your Model
Before building, copy your generated headers into the sample model folder used by CMake, or point your app/CMake to `sw/vela-ethosu/models/<your_model_name>`.


```bash
cd /home/$USER/workspace/sse-320/sw/zephyrproject
west build -p always -b mps4/corstone320/fvp zephyr/samples/modules/tflite-micro/tflm_ethosu -- \
  -DTFLM_ETHOSU_MODEL=person_detection_int8 \
  -DCONFIG_ETHOS_U85_2048=y
```

If using timing-adapter overlay:

```bash
west build -p always -b mps4/corstone320/fvp zephyr/samples/modules/tflite-micro/tflm_ethosu -- \
  -DTFLM_ETHOSU_MODEL=person_detection_int8 \
  -DCONFIG_ETHOS_U85_2048=y \
  -DDTC_OVERLAY_FILE=boards/mps4_corstone320_fvp.ta.overlay
```

## 6) Run on Host FVP

```bash
cd /home/$USER/workspace/sse-320
./scripts/host-sse-320-fvp-run.sh
```

Current host run script already sets:

- `mps4_board.subsystem.ethosu.num_macs=2048`
- `core_clk.mul=1000000000`

## 7) Verify Ethos-U Path Is Active

After build:

```bash
rg "CONFIG_ETHOS_U|CONFIG_TAINT_BLOBS_TFLM_ETHOSU|CONFIG_ETHOS_U85_2048" build/zephyr/.config
```

Expected key flags:

- `CONFIG_ETHOS_U=y`
- `CONFIG_TAINT_BLOBS_TFLM_ETHOSU=y`
- `CONFIG_ETHOS_U85_2048=y`

## 8) Common Issues

- `ERROR: 'vela' command not found`
  - install `ethos-u-vela` in `.venv`.
- `ERROR: 'xxd' command not found`
  - install `xxd` or `vim-common`.
- `Didn't find op for builtin opcode ...`
  - model is running CPU fallback path; add missing ops in resolver or use Ethos-U Vela model.
- Output mismatch
  - update `output.h` expected bytes to match chosen `input.h` + model pair.

## 9) Notes

- FVP wall-clock speed is not equal to real silicon speed.
- Compare NPU PMU cycles for fair performance checks.
- TA warnings can happen if your FVP package only has TA stub support.

## 10) True Object Detection (256x256)

If you have a real object-detection model file (for example SSD/YOLO, INT8, 256x256), generate headers with:

```bash
cd /home/$USER/workspace/sse-320
./scripts/target-vela-compile-model.sh \
  --input-tflite /path/to/your_object_detection_256x256_int8.tflite \
  --model-name object_detection_256x256_int8 \
  --input-size 196608 \
  --arena-size 400000 \
  --sync-zephyr
```

Then build:

```bash
cd /home/$USER/workspace/sse-320/sw/zephyrproject
west build -p always -b mps4/corstone320/fvp zephyr/samples/modules/tflite-micro/tflm_ethosu -- \
  -DTFLM_ETHOSU_MODEL=object_detection_256x256_int8 \
  -DCONFIG_ETHOS_U85_2048=y
```

Note: `--input-size` is a starting point (`256*256*3=196608` for RGB). If runtime reports mismatch, update the value to match the model's actual input tensor bytes.

