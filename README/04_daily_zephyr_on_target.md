# Daily Zephyr Workflow on Target (Docker)

This guide is for daily development after Zephyr is already pulled and set up on target.

## Scope

- Work happens inside Docker target container
- Zephyr workspace path:
  - `/home/$USER/workspace/sse-320/sw/zephyrproject`
- MPS4 board qualifiers:
  - `mps4/corstone315/fvp`
  - `mps4/corstone320/fvp`

## 1) Start and Enter Container

From project root on host:

```bash
./scripts/host-docker-dev.sh run
./scripts/host-docker-dev.sh shell
```

## 2) Enter Zephyr Workspace and Activate venv

Inside container:

```bash
cd sw/zephyrproject
source .venv/bin/activate
```

The container now provides Zephyr SDK and Vela out of the box.
These environment variables are already set when the container starts:

```bash
echo $ZEPHYR_TOOLCHAIN_VARIANT
echo $ZEPHYR_SDK_INSTALL_DIR
```

Expected values:

```bash
zephyr
/opt/zephyr-sdk-0.17.0
```

Quick checks:

```bash
west --version
python --version
cmake --version
vela --version
```

## 3) Sync Zephyr Repositories (Daily Pull)

Inside container:

```bash
cd sw/zephyrproject
west update
west zephyr-export
```

If Python packages changed in Zephyr:

```bash
pip install -r zephyr/scripts/requirements.txt
```

## 4) Build for MPS4

Hello World (Corstone-320 FVP):

```bash
cd sw/zephyrproject
west build -p always -b mps4/corstone320/fvp zephyr/samples/hello_world
```

Hello World (Corstone-315 FVP):

```bash
west build -p always -b mps4/corstone315/fvp zephyr/samples/hello_world
```

Ethos-U TFLM sample:

```bash
# enable optional modules (includes tflite-micro)
west config manifest.group-filter "+optional,-babblesim"

# fetch missing projects
west update


west build -p always -b mps4/corstone320/fvp zephyr/samples/modules/tflite-micro/tflm_ethosu 
```

Rebuild without pristine:

```bash
west build
```

Build with explicit build dir:

```bash
west build -d build/<name> -b mps4/corstone320/fvp <app_path>
```

## 5) Full Ethos-U (Vela) Build for Person Detection

Inside container, regenerate a Vela-compiled model header:

```bash
./scripts/target-vela-compile-person-detect.sh
```

Optional: choose accelerator / extra Vela flags:

```bash
ACCELERATOR_CONFIG=ethos-u85-2048 VELA_EXTRA_ARGS="--verbose-all" ./scripts/target-vela-compile-person-detect.sh
```

Build sample with the person-detection model:

```bash
cd sw/zephyrproject
west build -p always -b mps4/corstone320/fvp zephyr/samples/modules/tflite-micro/tflm_ethosu -- -DTFLM_ETHOSU_MODEL=person_detection_int8 -DCONFIG_ETHOS_U85_2048=y
```

Build with Timing Adapter enabled (Corstone-320 TA overlay):

```bash
cd sw/zephyrproject
west build -p always -b mps4/corstone320/fvp zephyr/samples/modules/tflite-micro/tflm_ethosu -- -DTFLM_ETHOSU_MODEL=person_detection_int8 -DCONFIG_ETHOS_U85_2048=y -DDTC_OVERLAY_FILE=boards/mps4_corstone320_fvp.ta.overlay
```

Note: full Ethos-U path requires `CONFIG_TAINT_BLOBS_TFLM_ETHOSU=y` (enabled by default in sample Kconfig).

## 6) Run with FVP

Inside container, point `west -t run` to host-installed FVP binary directory (mounted into container):

```bash
export ARMFVP_BIN_PATH=/home/$USER/workspace/sse-320/vp/FVP_Corstone_SSE-320/models/Linux64_GCC-9.3
```

Then run current build:

```bash
west build -t run
```


Run built MPS4 Zephyr ELF directly with host FVP script:

```bash
exit
./scripts/host-sse-320-fvp-run.sh
```

Run with FVP GUI (from host):

```bash
./scripts/host-sse-320-fvp-run.sh --gui
```


## 7) If BOARD Is Invalid

Your workspace may still be pinned to an older Zephyr ref. Re-sync to latest:

```bash
./scripts/target-zephyr-setup.sh --ref main
```

Or pin a specific release:

```bash
./scripts/target-zephyr-setup.sh --ref v4.3.0
```

## 8) End of Day

Exit container shell:

```bash
exit
```

Stop container from host (optional):

```bash
./scripts/host-docker-dev.sh down
```

## Notes

- Run `scripts/target-zephyr-setup.sh` only inside container.
- Zephyr SDK and Vela are baked into the Docker image. If Docker files change, recreate the container with `./scripts/host-docker-dev.sh rebuild`.
- Zephyr files are in a bind-mounted project folder, so changes persist on host.
- MPS4 qualifiers must include `/fvp` variant.
