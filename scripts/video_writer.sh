#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
PY_WRITER="${ROOT_DIR}/sw/IPC-SSE-320/projects/ipc/sources/vsi-interface/video/python/video_writer.py"

exec python3 "${PY_WRITER}" "$@"
