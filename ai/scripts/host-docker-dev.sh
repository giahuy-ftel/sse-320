#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
SSE320_ROOT="$(cd "${ROOT_DIR}/.." && pwd)"
HOST_DOCKER_SCRIPT="${SSE320_ROOT}/scripts/host-docker-dev.sh"

if [[ -n "${SUDO_USER:-}" && "${SUDO_USER}" != "root" ]]; then
  HOST_USER="${SUDO_USER}"
else
  HOST_USER="${USER:-$(id -un)}"
fi

export LOCAL_USER="${HOST_USER}"
AI_WORKDIR="/home/${LOCAL_USER}/workspace/sse-320/ai"

usage() {
  cat <<USAGE
Usage: $(basename "$0") [build|rebuild|run|up|down|shell|logs]

Commands:
  build   Build the shared sse-320 container image
  rebuild Rebuild and recreate the shared sse-320 container
  run     Start shared container if needed
  up      Start shared container in background
  down    Stop and remove the shared container
  shell   Open a bash shell in /home/<user>/workspace/sse-320/ai
  logs    Follow shared container logs
USAGE
}

ensure_host_script_exists() {
  if [[ ! -x "${HOST_DOCKER_SCRIPT}" ]]; then
    echo "Error: Missing host docker script: ${HOST_DOCKER_SCRIPT}" >&2
    exit 1
  fi
}

cmd="${1:-run}"
ensure_host_script_exists

case "${cmd}" in
  build)
    exec "${HOST_DOCKER_SCRIPT}" build
    ;;
  rebuild)
    exec "${HOST_DOCKER_SCRIPT}" rebuild
    ;;
  run)
    exec "${HOST_DOCKER_SCRIPT}" run
    ;;
  up)
    exec "${HOST_DOCKER_SCRIPT}" up
    ;;
  down)
    exec "${HOST_DOCKER_SCRIPT}" down
    ;;
  shell)
    "${HOST_DOCKER_SCRIPT}" run
    exec docker exec -it -w "${AI_WORKDIR}" sse-320-zephyr bash
    ;;
  logs)
    exec "${HOST_DOCKER_SCRIPT}" logs
    ;;
  *)
    usage
    exit 1
    ;;
esac
