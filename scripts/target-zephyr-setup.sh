#!/usr/bin/env bash
set -euo pipefail

is_container() {
  [[ -f /.dockerenv ]] && return 0
  grep -qaE '(docker|containerd|kubepods)' /proc/1/cgroup 2>/dev/null && return 0
  return 1
}

if ! is_container; then
  echo "Error: scripts/target-zephyr-setup.sh must be run inside the Docker target container." >&2
  echo "From host, use:" >&2
  echo "  ./scripts/host-docker-dev.sh run" >&2
  echo "  ./scripts/host-docker-dev.sh shell" >&2
  echo "Then run inside container:" >&2
  echo "  ./scripts/target-zephyr-setup.sh" >&2
  exit 1
fi

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"

DEFAULT_WORKSPACE="${ROOT_DIR}/sw/zephyrproject"
DEFAULT_REF="main"
DEFAULT_REMOTE="https://github.com/zephyrproject-rtos/zephyr"

WORKSPACE="${DEFAULT_WORKSPACE}"
ZEPHYR_REF="${DEFAULT_REF}"
ZEPHYR_REMOTE="${DEFAULT_REMOTE}"

usage() {
  cat <<USAGE
Usage: $(basename "$0") [--workspace <path>] [--ref <tag-or-branch>] [--remote <git-url>]

Options:
  --workspace  Target Zephyr workspace path (default: ${DEFAULT_WORKSPACE})
  --ref        Zephyr ref to initialize/sync with (default: ${DEFAULT_REF})
  --remote     Zephyr manifest remote URL (default: ${DEFAULT_REMOTE})
  -h, --help   Show this help
USAGE
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --workspace)
      WORKSPACE="$2"
      shift 2
      ;;
    --ref)
      ZEPHYR_REF="$2"
      shift 2
      ;;
    --remote)
      ZEPHYR_REMOTE="$2"
      shift 2
      ;;
    -h|--help)
      usage
      exit 0
      ;;
    *)
      echo "Unknown argument: $1" >&2
      usage
      exit 1
      ;;
  esac
done

need_install=0
for cmd in git python3 cmake ninja; do
  if ! command -v "${cmd}" >/dev/null 2>&1; then
    need_install=1
    break
  fi
done

if [[ "${need_install}" -eq 1 ]] || ! python3 -m venv --help >/dev/null 2>&1; then
  echo "Installing Zephyr host dependencies in container..."
  sudo apt-get update
  sudo apt-get install -y \
    git \
    python3 \
    python3-venv \
    python3-pip \
    cmake \
    ninja-build \
    gperf \
    ccache \
    dfu-util \
    device-tree-compiler \
    wget \
    xz-utils \
    file \
    make \
    gcc \
    gcc-multilib
fi

mkdir -p "${WORKSPACE}"

if [[ ! -d "${WORKSPACE}/.venv" ]]; then
  python3 -m venv "${WORKSPACE}/.venv"
fi

# shellcheck disable=SC1091
source "${WORKSPACE}/.venv/bin/activate"

python -m pip install --upgrade pip
python -m pip install --upgrade west

if [[ ! -d "${WORKSPACE}/.west" ]]; then
  west init -m "${ZEPHYR_REMOTE}" --mr "${ZEPHYR_REF}" "${WORKSPACE}"
fi

cd "${WORKSPACE}"

# Keep existing workspaces aligned with requested Zephyr ref (default: latest main).
if [[ -d zephyr/.git ]]; then
  git -C zephyr fetch --tags origin
  git -C zephyr checkout "${ZEPHYR_REF}"
fi

west update
west zephyr-export
python -m pip install -r zephyr/scripts/requirements.txt

cat <<DONE

Target Zephyr setup complete.

Workspace: ${WORKSPACE}
Virtual env: ${WORKSPACE}/.venv
Zephyr path: ${WORKSPACE}/zephyr
Zephyr ref: ${ZEPHYR_REF}

Inside container, activate when needed:
  source "${WORKSPACE}/.venv/bin/activate"

DONE
