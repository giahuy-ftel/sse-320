# Overall Flow (YOLO26 -> ExecuTorch -> Ethos-U85)

## Start Dev Container
Run this first:

```bash
cd ~/workspace/sse-320/ai
bash scripts/host-docker-dev.sh build
bash scripts/host-docker-dev.sh up
bash scripts/host-docker-dev.sh shell
```

## 1) Pull YOLO checkpoint from Ultralytics (`.pt`)
Inside container:

```bash
cd /home/giahuy/workspace/sse-320/ai
python3 -m venv .venv
source .venv/bin/activate

python -m pip install -U pip setuptools wheel

# satisfy OpenCV runtime in container
sudo apt-get update
sudo apt-get install -y libgl1 libglib2.0-0

# install compatible versions
python -m pip install \
  "numpy==1.26.4" \
  "flatbuffers==25.2.10" \
  "ml_dtypes==0.5.1" \
  "pybind11==2.10.4" \
  "tosa-tools==2026.2.1" \
  "opencv-python==4.11.0.86" \
  "ultralytics==8.4.40"

# export pipeline dependencies
python -m pip install -U \
  huggingface_hub \
  executorch \
  torch \
  torchvision \
  torchaudio \
  torchao

# sanity check for Arm exporter deps
python - <<'PY'
import tosa_serializer
print("OK: tosa_serializer import")
PY
```

Set up Vela in a dedicated venv (recommended to avoid dependency conflicts):

```bash
cd /home/giahuy/workspace/sse-320/ai
python3 -m venv .vela-venv
source .vela-venv/bin/activate
python -m pip install -U pip setuptools wheel
python -m pip install "ethos-u-vela==5.0.0"
deactivate

# point exporter to this Vela environment
export VELA_VENV=/home/giahuy/workspace/sse-320/ai/.vela-venv
```

Download default YOLO26n checkpoint:

```bash
python scripts/download_yolo26n_person_pt.py \
  --model yolo26n.pt \
  --out /home/giahuy/workspace/sse-320/ai/models/yolo26/yolo26n.pt
```

Optional: generate person-only checkpoint (class id 0):

```bash
python scripts/download_yolo26n_person_pt.py \
  --model yolo26n.pt \
  --person-only \
  --person-class-id 0 \
  --out /home/giahuy/workspace/sse-320/ai/models/yolo26/yolo26n_person_only.pt
```

## 2) Train/Export PyTorch YOLO Checkpoint (`.pt`)
Use your own checkpoint or the downloaded Ultralytics checkpoint.

## 3) Bootstrap ExecuTorch source (if missing)

If `executorch/` does not exist under `ai/`, clone it:

```bash
cd /home/giahuy/workspace/sse-320/ai
git clone -b viable/strict --recurse-submodules https://github.com/pytorch/executorch.git executorch
```

If `executorch/` already exists, just ensure submodules are ready:

```bash
cd /home/giahuy/workspace/sse-320/ai/executorch
git submodule sync
git submodule update --init --recursive
```

## 4) Run ExecuTorch Export Pipeline to Generate Target `.pte`
From project root:

```bash
cd /home/giahuy/workspace/sse-320/ai/
source .venv/bin/activate
export VELA_VENV=/home/giahuy/workspace/sse-320/ai/.vela-venv

python scripts/export_yolo26_ethosu_int8.py \
  --weights /home/giahuy/workspace/sse-320/ai/models/yolo26/yolo26n_person_only.pt \
  --imgsz 640 \
  --output-mode raw_head \
  --quantized-io \
  --ethosu-target ethos-u85-2048 \
  --mode int8_ethosu \
  --ethosu-memory-mode Shared_Sram \
  --pt2-out /home/giahuy/workspace/sse-320/ai/yolo26_pre_tosa.pt2 \
  --out /home/giahuy/workspace/sse-320/ai/yolo26_ethosu_u85_2048.pte
```

Notes:
- `--quantized-io` keeps model I/O quantized and removes boundary `quantize_per_tensor`/`dequantize_per_tensor` nodes (true end-to-end int8 I/O).
- With `--quantized-io`, runtime inputs and outputs are int8. Omit this flag if you want float I/O at runtime.
- By default, outputs are emitted directly from `EthosUBackend` (no in-graph candidate truncate/pad path).
- `--candidate-count` sets the target candidate value and is only used when `--candidate-count-in-graph` is enabled.
- `--candidate-count-in-graph` enforces fixed candidate count in graph by truncating or zero-padding raw head outputs (this may add post-backend ops like `slice_copy`).
- Use `u85_eval_with_TA_config_900_MHz.ini` with `--ethosu-memory-mode Sram_Only`, or `u85_eval_with_TA_config_900_MHz_shared_SRAM.ini` with `--ethosu-memory-mode Shared_Sram`.

Fixed candidate count example (in-graph):

```bash
python scripts/export_yolo26_ethosu_int8.py \
  --imgsz 224 \
  --candidate-count 300 \
  --candidate-count-in-graph \
  --person-only \
  --person-class-id 0 \
  --quantized-io \
  --ethosu-target ethos-u85-2048 \
  --calib-steps 1 \
  --ethosu-memory-mode Sram_Only \
  --int8-graph-out yolo26_int8_pre_tosa.pt2 \
  --out yolo26_ethosu_u85_2048.pte
```

Artifacts:
- `yolo26_int8_pre_tosa.pt2` (INT8 graph before TOSA lowering)
- `yolo26_ethosu_u85_2048.pte` (final ExecuTorch program)
