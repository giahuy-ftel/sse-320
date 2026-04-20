# Install and Run SSE-320 FVP on Host

## Important Host Requirement

This FVP package is intended to run on **Ubuntu Linux host**.

- Recommended: Ubuntu 22.04 or newer (64-bit)
- If host is not Ubuntu, install/run FVP in a compatible Ubuntu environment first

## Install Location

Install under project `vp/` folder.

Recommended install directory:

```bash
./vp/FVP_Corstone_SSE-320
```

## Prerequisites (Host)

1. `bash`
2. `tar`
3. Downloaded archive in `./vp/`:
   - `FVP_Corstone_SSE-320_11.27_25_Linux64.tgz`

## Install FVP

From project root:

```bash
./scripts/host-sse-320-fvp-install.sh \
  --accept-eula \
  --install-dir ./vp/FVP_Corstone_SSE-320
```

## Run FVP

Basic run:

```bash
./scripts/host-sse-320-fvp-run.sh
```

Show model help/options:

```bash
./scripts/host-sse-320-fvp-run.sh --help-model
```

Pass arguments directly to the model:

```bash
./scripts/host-sse-320-fvp-run.sh -- -a
./scripts/host-sse-320-fvp-run.sh -- --list-params
```

Run with GUI:

```bash
./scripts/host-sse-320-fvp-run.sh --gui
```

GUI mode requires a valid X display (`DISPLAY` set, or SSH with X11 forwarding).
If `DISPLAY` is unavailable but `SCREEN` is set, the launcher will use `SCREEN` as a fallback display value.
Example for VS Code or similar remote sessions where only `SCREEN` is available:

```bash
SCREEN=localhost:11.0 ./scripts/host-sse-320-fvp-run.sh --gui
```

If `DISPLAY` is unavailable, the script falls back to headless mode.

## Verify Installation

Check installation directory exists:

```bash
ls -la ./vp/FVP_Corstone_SSE-320
```

## Notes

- `--accept-eula` is required for automated install.
- Install and run scripts are host-only and will refuse to run inside Docker container.
- Keep the `.tgz` in `./vp/` for reproducible setup.
- Use `host-sse-320-fvp-run.sh` instead of executing the model binary directly.
  This script sources Arm `runtime.sh` and handles required runtime environment variables (`PYTHONHOME`, `LD_LIBRARY_PATH`) safely.

## Troubleshooting

### `libpython3.9.so.1.0: cannot open shared object file`

Run FVP through:

```bash
./scripts/host-sse-320-fvp-run.sh
```

Do not call `vp/FVP_Corstone_SSE-320/models/Linux64_GCC-9.3/FVP_Corstone_SSE-320` directly.
