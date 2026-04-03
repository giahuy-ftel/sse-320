# Daily Zephyr Workflow on Target (Docker)

This guide is for daily development after Zephyr is already pulled and set up on target.

## Scope

- Work happens inside Docker target container
- Zephyr workspace path:
  - `sw`
- Primary MPS4 board qualifier:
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
cd sw
source .venv/bin/activate
```

If activation fails or `.venv/bin/python` is broken (for example after switching
container image / Python version), recreate `.venv`:

```bash
cd sw
rm -rf .venv
python3 -m venv .venv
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

If Zephyr SDK detection fails, set them manually in the current shell:

```bash
export ZEPHYR_TOOLCHAIN_VARIANT=zephyr
export ZEPHYR_SDK_INSTALL_DIR=/opt/zephyr-sdk-0.17.0
```

## 3) Sync Zephyr Repositories (Daily Pull)

Inside container:

```bash
cd sw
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
cd sw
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

Important:

- For Zephyr firmware builds, you do **not** need to run
  `modules/lib/executorch/install_executorch.sh`.
- That script is for Python package installation and can fail independently of
  Zephyr C/C++ builds.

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
cd sw
west build -p always -b mps4/corstone320/fvp zephyr/samples/modules/tflite-micro/tflm_ethosu -- -DTFLM_ETHOSU_MODEL=person_detection_int8 -DCONFIG_ETHOS_U85_2048=y
```

Build with Timing Adapter enabled (Corstone-320 TA overlay):

```bash
cd sw
west build -p always -b mps4/corstone320/fvp zephyr/samples/modules/tflite-micro/tflm_ethosu -- -DTFLM_ETHOSU_MODEL=person_detection_int8 -DCONFIG_ETHOS_U85_2048=y -DDTC_OVERLAY_FILE=boards/mps4_corstone320_fvp.ta.overlay
```

Note: full Ethos-U path requires `CONFIG_TAINT_BLOBS_TFLM_ETHOSU=y` (enabled by default in sample Kconfig).

## 6) Run with FVP

Inside container, point `west -t run` to host-installed FVP binary directory (mounted into container):

```bash
export ARMFVP_BIN_PATH=vp/FVP_Corstone_SSE-320/models/Linux64_GCC-9.3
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

Note: GUI mode needs a valid X display (`DISPLAY` set, or SSH with X11 forwarding).
If `DISPLAY` is unavailable but `SCREEN` is set, the launcher will use `SCREEN` as a fallback display value.
Example for VS Code or similar remote sessions where only `SCREEN` is available:

```bash
SCREEN=localhost:11.0 ./scripts/host-sse-320-fvp-run.sh --gui
```

Without `DISPLAY`, the script falls back to headless mode.


To generate a `244x244` grayscale raw frame for the VSI video path, use:

```bash
python3 sw/IPC-SSE-320/projects/ipc/sources/vsi-interface/video/python/video_writer.py --capture-gray244 --single-frame
```

This writes one grayscale frame to:

```bash
/tmp/video.raw
```

For continuous updates instead of a single frame:

```bash
python3 sw/IPC-SSE-320/projects/ipc/sources/vsi-interface/video/python/video_writer.py --capture-gray244
```

By default, the script reads from the bundled `test.mp4`. You can also use a webcam or another file:

```bash
python3 sw/IPC-SSE-320/projects/ipc/sources/vsi-interface/video/python/camera_writer.py --camera-index 0 --raw-format bgr565 --frame-width 224 --frame-height 224
python3 sw/IPC-SSE-320/projects/ipc/sources/vsi-interface/video/python/video_writer.py --capture-gray244 --single-frame --source /path/to/input.mp4
```

## 8) Custom Resolution and Format

The HDLCD build settings and the VSI raw input must match exactly:

- width
- height
- pixel format

If they do not match, the display output can look corrupted or like random noise.

Example: `224x224` grayscale build in `IPC-SSE-320/projects/ipc/sources/CMakeLists.txt`:

```cmake
set(HDLCD_RES_WIDTH 224 CACHE STRING "HDLCD output width in pixels")
set(HDLCD_RES_HEIGHT 224 CACHE STRING "HDLCD output height in pixels")
set(HDLCD_PIXEL_FORMAT "GRAYSCALE8" CACHE STRING "HDLCD/VSI pixel format: GRAYSCALE8, BGR565, RGB888, or ARGB8888")

set(HDLCD_TIMING_H_FRONT_PORCH "100" CACHE STRING "HDLCD horizontal front porch")
set(HDLCD_TIMING_H_SYNC "5" CACHE STRING "HDLCD horizontal sync width")
set(HDLCD_TIMING_H_BACK_PORCH "100" CACHE STRING "HDLCD horizontal back porch")
set(HDLCD_TIMING_V_FRONT_PORCH "100" CACHE STRING "HDLCD vertical front porch")
set(HDLCD_TIMING_V_SYNC "5" CACHE STRING "HDLCD vertical sync width")
set(HDLCD_TIMING_V_BACK_PORCH "100" CACHE STRING "HDLCD vertical back porch")
```

Rebuild after changing these values:

```bash
cd sw
west build -p always -b mps4/corstone320/fvp IPC-SSE-320/projects/ipc
```

Then generate a matching raw input file:

```bash
python3 sw/IPC-SSE-320/projects/ipc/sources/vsi-interface/video/python/video_writer.py --raw-format gray8 --frame-width 224 --frame-height 224 --raw-output /tmp/video.raw
```

Or capture from a camera:

```bash
python3 sw/IPC-SSE-320/projects/ipc/sources/vsi-interface/video/python/camera_writer.py --camera-index 0 --raw-format gray8 --frame-width 224 --frame-height 224 --raw-output /tmp/video.raw
```

Notes:

- Do not use `--capture-gray244` when the firmware is built for `224x224`; that preset writes `244x244` frames.
- Grayscale VSI input now defaults to `/tmp/video.raw`.
- Custom HDLCD timings may still need tuning. If a custom mode is unstable, keep the display at a known-good resolution such as `480x320` and place the smaller grayscale image inside that framebuffer instead.

## 9) If BOARD Is Invalid

Your workspace may be on an incompatible Zephyr ref for SDK `0.17.0`.
Re-sync to the project default:

```bash
./scripts/target-zephyr-setup.sh --ref v4.3.0
```

If you intentionally want latest upstream:

```bash
./scripts/target-zephyr-setup.sh --ref main
```

Note: `main` may require a newer Zephyr SDK than `0.17.0`.

## 10) End of Day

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

## 11) Quick Recovery (Common Build Breakages)

If you see errors like:

- `Could NOT find Python3 ... Cannot run .../.venv/bin/python`
- `Could not find package configuration file provided by "Zephyr-sdk"`
- `.../.venv/lib/python3.12/.../cmake: No such file or directory`

run:

```bash
cd sw
rm -rf .venv build
python3 -m venv .venv
source .venv/bin/activate
export ZEPHYR_TOOLCHAIN_VARIANT=zephyr
export ZEPHYR_SDK_INSTALL_DIR=/opt/zephyr-sdk-0.17.0
west build -b mps4/corstone320/fvp IPC-SSE-320/projects/ipc -d build
```
