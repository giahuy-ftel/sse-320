#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
COMPOSE_FILE="${ROOT_DIR}/docker/docker-compose.yml"

if [[ -n "${SUDO_USER:-}" && "${SUDO_USER}" != "root" ]]; then
  HOST_USER="${SUDO_USER}"
else
  HOST_USER="${USER:-$(id -un)}"
fi

export PROJECT_ROOT="${ROOT_DIR}"
export LOCAL_USER="${HOST_USER}"
export LOCAL_UID="$(id -u "${HOST_USER}")"
export LOCAL_GID="$(id -g "${HOST_USER}")"

usage() {
  cat <<USAGE
Usage: $(basename "$0") [build|run|up|down|shell|logs]

Commands:
  build   Build the Docker image
  run     Start container if not already running (skip if running)
  up      Build (if needed) and start container in background
  down    Stop and remove the container
  shell   Open a bash shell in the running container
  logs    Follow container logs
USAGE
}

is_dev_running() {
  docker compose -f "${COMPOSE_FILE}" ps --status running --services | grep -qx dev
}

cmd="${1:-run}"

case "${cmd}" in
  build)
    docker compose -f "${COMPOSE_FILE}" build
    ;;
  run)
    if is_dev_running; then
      echo "Container 'dev' is already running. Skipping."
    else
      docker compose -f "${COMPOSE_FILE}" up -d --build
    fi
    ;;
  up)
    docker compose -f "${COMPOSE_FILE}" up -d --build
    ;;
  down)
    docker compose -f "${COMPOSE_FILE}" down
    ;;
  shell)
    docker compose -f "${COMPOSE_FILE}" exec dev bash
    ;;
  logs)
    docker compose -f "${COMPOSE_FILE}" logs -f
    ;;
  *)
    usage
    exit 1
    ;;
esac
