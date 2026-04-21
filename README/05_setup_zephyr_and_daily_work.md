# Setup Zephyr And Daily Work (IPC-SSE-320)

This document describes the standalone west-manifest workflow for:

- `sw/IPC-SSE-320`

The manifest file is:

- `sw/IPC-SSE-320/west.yml`

## Purpose

This setup lets your app stay in:

- `sw/IPC-SSE-320/projects/ipc`

while west manages Zephyr and dependencies in the parent workspace (`sw/`).

## 1) Start Docker and enter container

From repository root (host):

```bash
./scripts/host-docker-dev.sh run
./scripts/host-docker-dev.sh shell
```

## 2) Verify tools in container

Inside container:

```bash
west --version
```

If `west` is missing (`bash: west: command not found`), bootstrap it in the
workspace venv:

```bash
cd ~/workspace/sse-320/sw
python3 -m venv .venv
source .venv/bin/activate
python -m pip install --upgrade pip
python -m pip install west
west --version
```

If that still fails, you are likely on an older image. Rebuild from host:

```bash
./scripts/host-docker-dev.sh rebuild
```

## 3) First-time setup from local manifest

Inside container:

```bash
cd sw
python3 -m venv .venv
source .venv/bin/activate
python -m pip install --upgrade pip
python -m pip install west
west init -l IPC-SSE-320
west update
west zephyr-export
python -m pip install -r zephyr/scripts/requirements.txt
python -m pip install torchgen && python -m pip install -e modules/lib/executorch --no-build-isolation
```

If your shell is already at `~/workspace/sse-320/sw`, do not run `cd sw` again.

If you see `bash: .venv/bin/activate: No such file or directory`, create it first:

```bash
cd ~/workspace/sse-320/sw
python3 -m venv .venv
source .venv/bin/activate
python -m ensurepip --upgrade
python -m pip install -r zephyr/scripts/requirements.txt
```

Verify Python points to your project venv:

```bash
which python
```

Expected path ends with:

```bash
sw/.venv/bin/python
```

## 4) Daily build flow

```bash
cd sw
source .venv/bin/activate
west build -p always -b mps4/corstone320/fvp IPC-SSE-320/projects/ipc
```

Build output:

```bash
sw/build
```

## 5) ExecuTorch setup (first time only)

`west.yml` includes:

- `modules/lib/executorch` (revision `viable/strict`)

After `west update`, initialize ExecuTorch submodules and install helper deps:

```bash
cd modules/lib/executorch
git submodule sync
git submodule update --init --recursive
./install_executorch.sh --editable
```

## Notes

- `west.yml` is pinned to Zephyr `v4.3.0`.
- Workspace root is `sw/` (not `sw/zephyrproject`).
- If `west` is still not found, verify the venv is active:
  - `source ~/workspace/sse-320/sw/.venv/bin/activate`
- Use the repo-root helper script path:
  - `./scripts/host-docker-dev.sh ...` (not `ai/scripts/...`)
- Prefer `python -m pip ...` instead of plain `pip ...` in this workspace.
- If ExecuTorch install fails with `pybind11::module` and missing `/usr/include/python3.12`,
  install Python dev headers in container, then retry:
  - `sudo apt-get update && sudo apt-get install -y python3-dev python3.12-dev`
