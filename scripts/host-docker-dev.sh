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
Usage: $(basename "$0") [build|rebuild|run|up|down|shell|logs]

Commands:
  build   Build the Docker image
  rebuild Rebuild image and recreate container (destructive for in-container installs)
  run     Start existing container if present, or create it without forcing rebuild
  up      Start container in background without forcing rebuild
  down    Stop and remove the container
  shell   Open a bash shell in the running container
  logs    Follow container logs
USAGE
}

is_dev_running() {
  docker compose -f "${COMPOSE_FILE}" ps --status running --services | grep -qx dev
}

is_dev_created() {
  docker compose -f "${COMPOSE_FILE}" ps -a --services | grep -qx dev
}

ensure_image_exists() {
  if ! docker image inspect sse-320-zephyr:latest >/dev/null 2>&1; then
    docker compose -f "${COMPOSE_FILE}" build
  fi
}

cmd="${1:-run}"

case "${cmd}" in
  build)
    if is_dev_running || is_dev_created; then
      echo "Container 'dev' already exists. Skipping build."
    else
      ensure_image_exists
    fi
    ;;
  rebuild)
    docker compose -f "${COMPOSE_FILE}" up -d --build --force-recreate
    ;;
  run)
    if is_dev_running; then
      echo "Container 'dev' is already running. Skipping."
    else
      ensure_image_exists
      docker compose -f "${COMPOSE_FILE}" up -d
    fi
    ;;
  up)
    ensure_image_exists
    docker compose -f "${COMPOSE_FILE}" up -d
    ;;
  down)
    docker compose -f "${COMPOSE_FILE}" down
    ;;
  shell)
    if ! is_dev_running; then
      ensure_image_exists
      docker compose -f "${COMPOSE_FILE}" up -d
    fi
    docker exec -it -w "/home/${LOCAL_USER}/workspace/sse-320" sse-320-zephyr bash
    ;;
  logs)
    docker compose -f "${COMPOSE_FILE}" logs -f
    ;;
  *)
    usage
    exit 1
    ;;
esac
