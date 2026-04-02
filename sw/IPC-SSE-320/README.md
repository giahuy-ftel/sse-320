# IPC-SSE-320 Standalone West Project

This directory is a standalone west manifest repository.

It lets you keep your application in:

- `IPC-SSE-320/projects/ipc`

while west manages Zephyr and modules in the parent workspace (`sw/`).

## Initialize Workspace

Run inside the Docker container:

```bash
cd /home/$USER/workspace/sse-320/sw
west init -l IPC-SSE-320
west update
west zephyr-export
python3 -m pip install -r zephyr/scripts/requirements.txt
```

## Build IPC App

```bash
cd /home/$USER/workspace/sse-320/sw
west build -p always -b mps4/corstone320/fvp IPC-SSE-320/projects/ipc
```

Build output:

```bash
/home/$USER/workspace/sse-320/sw/build
```

## Notes

- Manifest is pinned to `zephyr` revision `v4.3.0` in `west.yml`.
- Existing legacy layout under `sw/zephyrproject` can coexist during migration.
