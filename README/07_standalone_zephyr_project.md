# Standalone Zephyr Project (IPC-SSE-320)

This document describes the standalone west-manifest flow for the project at:

- `sw/IPC-SSE-320`

The manifest file is:

- `sw/IPC-SSE-320/west.yml`

## Purpose

This setup lets your app stay in:

- `sw/IPC-SSE-320/projects/ipc`

while west manages Zephyr and dependencies in the parent workspace (`sw/`).

## Setup (inside Docker container)

```bash
cd sw
west init -l IPC-SSE-320
west update
west zephyr-export
python3 -m pip install -r zephyr/scripts/requirements.txt
```

## Build

```bash
cd sw
west build -p always -b mps4/corstone320/fvp IPC-SSE-320/projects/ipc
```

Build output:

```bash
sw/build
```

## Notes

- `west.yml` is pinned to Zephyr `v4.3.0`.
- Legacy layout under `sw` can coexist while migrating.
