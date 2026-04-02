# 05 - Vela Compile (Ethos-U85 MobileNet)

This note shows how to compile:

`/home/$USER/workspace/sse-320/sw/vela-ethosu/models/mobilenet-v2-ethos-u85/mobilenet_v2_1.0_224_INT8.tflite`

for Ethos-U85 using Vela.

## 1) Enter target env

```bash
cd /home/$USER/workspace/sse-320
vela --version
```

Note: In this Docker image, `vela` is preinstalled globally (`/opt/vela-venv/bin/vela` on `PATH`).

## 2) Compile with Vela directly

```bash
cd /home/$USER/workspace/sse-320/sw/vela-ethosu/models/mobilenet-v2-ethos-u85

vela mobilenet_v2_1.0_224_INT8.tflite \
  --accelerator-config ethos-u85-2048 \
  --config u85_eval_with_TA_config_400_MHz.ini \
  --system-config Ethos_U85_400MHz_SRAM_3.2_GBs_Flash_0.05_GBs \
  --memory-mode Sram_Only \
  --output-dir ./vela_out
```

Output model:

`./vela_out/mobilenet_v2_1.0_224_INT8_vela.tflite`

## 3) Generate model headers for this repo (recommended)

Use repo helper script to produce `model.h`, `input.h`, `output.h` and sync to Zephyr sample:

```bash
sudo apt-get update
sudo apt-get install -y xxd

cd /home/$USER/workspace/sse-320

VELA_EXTRA_ARGS="--config /home/$USER/workspace/sse-320/sw/vela-ethosu/models/mobilenet-v2-ethos-u85/u85_eval_with_TA_config_400_MHz.ini --system-config Ethos_U85_400MHz_SRAM_3.2_GBs_Flash_0.05_GBs --memory-mode Sram_Only" \
./scripts/target-vela-compile-model.sh \
  --input-tflite /home/$USER/workspace/sse-320/sw/vela-ethosu/models/mobilenet-v2-ethos-u85/mobilenet_v2_1.0_224_INT8.tflite \
  --model-name mobilenet_v2_1_0_224_INT8_vela \
  --input-size 150528 \
  --arena-size 400000 \
  --sync-zephyr
```

## 4) Notes

- `input-size 150528` = `224 * 224 * 3` bytes.
- The ini file now contains only:
  - `Ethos_U85_400MHz_SRAM_3.2_GBs_Flash_0.05_GBs`
