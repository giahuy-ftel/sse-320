#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
COMPOSE_FILE="${ROOT_DIR}/docker/docker-compose.yml"
PROJECT_NAME="$(basename "${ROOT_DIR}")"

if [[ -n "${SUDO_USER:-}" && "${SUDO_USER}" != "root" ]]; then
  HOST_USER="${SUDO_USER}"
else
  HOST_USER="${USER:-$(id -un)}"
fi

export PROJECT_ROOT="${ROOT_DIR}"
export PROJECT_NAME="${PROJECT_NAME}"
export COMPOSE_PROJECT_NAME="$(echo "${PROJECT_NAME}" | tr '[:upper:]' '[:lower:]' | tr -c 'a-z0-9' '-')"-b mps4/corstone320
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

ensure_image_exists() {
  if ! docker image inspect sse-320-dev:latest >/dev/null 2>&1; then
    docker compose -f "${COMPOSE_FILE}" build
  fi
}

cmd="${1:-run}"

case "${cmd}" in
  build)
    docker compose -f "${COMPOSE_FILE}" build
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
