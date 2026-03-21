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

1. Ensures required tools exist in container (`git`, `python3`, `python3-venv`, `pip`)
2. Creates Zephyr workspace at `sw/zephyrproject`
3. Creates virtualenv at `sw/zephyrproject/.venv`
4. Initializes west with Zephyr `v3.7.0` (first run only)
5. Runs `west update`, `west zephyr-export`
6. Installs Zephyr Python requirements

## Optional Arguments (inside container)

```bash
./scripts/target-zephyr-setup.sh --ref v4.0.0
./scripts/target-zephyr-setup.sh --workspace /home/$USER/workspace/sse-320/sw/zephyrproject
./scripts/target-zephyr-setup.sh --remote https://github.com/<org>/zephyr
```

## Notes

- Setup is idempotent and safe to rerun.
- Zephyr files are in mounted project path, so they persist on host.
