# Pull and Setup Zephyr (Manual in Docker)

This flow is manual: you enter the Docker container yourself, then run the target setup script.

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
2. Creates Zephyr workspace at `sw/zephyrproject`
3. Creates virtualenv at `sw/zephyrproject/.venv`
4. Initializes/syncs Zephyr with ref `main` by default (latest upstream)
5. Runs `west update`, `west zephyr-export`
6. Installs Zephyr Python requirements

## Install Zephyr SDK (inside container)

Recommended install path:

```bash
/home/$USER/zephyr-sdk-0.17.0
```

Commands:

```bash
cd /home/$USER
source /home/$USER/workspace/sse-320/sw/zephyrproject/.venv/bin/activate

SDK_VER=0.17.0
wget https://github.com/zephyrproject-rtos/sdk-ng/releases/download/v${SDK_VER}/zephyr-sdk-${SDK_VER}_linux-x86_64.tar.xz

# Use verbose extraction on purpose
# so you can confirm all files (including sdk_toolchains) are extracted.
tar -xvf zephyr-sdk-${SDK_VER}_linux-x86_64.tar.xz

cd zephyr-sdk-${SDK_VER}
ls -l sdk_toolchains setup.sh
./setup.sh
```

Set environment for build shell:

```bash
export ZEPHYR_TOOLCHAIN_VARIANT=zephyr
export ZEPHYR_SDK_INSTALL_DIR=/home/$USER/zephyr-sdk-0.17.0
```

## Optional Arguments (inside container)

```bash
./scripts/target-zephyr-setup.sh --ref v4.3.0
./scripts/target-zephyr-setup.sh --workspace /home/$USER/workspace/sse-320/sw/zephyrproject
./scripts/target-zephyr-setup.sh --remote https://github.com/<org>/zephyr
```

## Notes

- Setup is idempotent and safe to rerun.
- Zephyr files are in mounted project path, so they persist on host.
- For reproducible builds, pin a tag with `--ref`.
