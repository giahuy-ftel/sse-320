# Pull and Setup Zephyr (Manual in Docker)

This flow is manual: you enter the Docker container yourself, then run the target setup script.

## Standalone IPC-SSE-320 Manifest (Recommended)

The project now includes a standalone manifest repo at:

- `sw/IPC-SSE-320/west.yml`

From inside container:

```bash
cd sw
west init -l IPC-SSE-320
west update
west zephyr-export
python3 -m pip install -r zephyr/scripts/requirements.txt
west build -p always -b mps4/corstone320/fvp IPC-SSE-320/projects/ipc
```

See `sw/IPC-SSE-320/README.md` for details.

## Script

- `scripts/target-zephyr-setup.sh` (run this inside container)

## Prerequisites

1. Docker Engine
2. Docker Compose plugin

## Manual Flow

From project root on host:

```bash
./scripts/host-docker-dev.sh run
./scripts/host-docker-dev.sh shell
```

Then inside the container:

```bash
./scripts/target-zephyr-setup.sh
```

What the target script does:

1. Ensures required build tools exist in container
2. Creates Zephyr workspace at `sw`
3. Creates virtualenv at `sw/.venv`
4. Initializes/syncs Zephyr with ref `v4.3.0` by default (pinned for Zephyr SDK `0.17.0` compatibility)
5. Runs `west update`, `west zephyr-export`
6. Installs Zephyr Python requirements

## Zephyr SDK and Vela in Container

The Docker image now installs Zephyr SDK `0.17.0` and Vela during image build.
After you start the container, these are already available:

```bash
echo $ZEPHYR_TOOLCHAIN_VARIANT
echo $ZEPHYR_SDK_INSTALL_DIR
vela --version
```

Expected values:

```bash
zephyr
/opt/zephyr-sdk-0.17.0
```

Add the tflite-micro module to your West manifest and pull it:

```bash
west config manifest.project-filter -- +tflite-micro
west update
```

If you change Docker image files, rebuild and recreate the container from the host:

```bash
./scripts/host-docker-dev.sh rebuild
```

## Optional Arguments (inside container)

```bash
./scripts/target-zephyr-setup.sh --ref v4.3.0
./scripts/target-zephyr-setup.sh --workspace sw
./scripts/target-zephyr-setup.sh --remote https://github.com/<org>/zephyr
```

## Notes

- Setup is idempotent and safe to rerun.
- Zephyr SDK and Vela are provided by the Docker image; you do not need to install the SDK manually under `/home/$USER`.
- Zephyr files are in mounted project path, so they persist on host.
- Default ref is `v4.3.0` to match Zephyr SDK `0.17.0`.
- If you intentionally want latest upstream (`main`), you may also need a newer Zephyr SDK.
