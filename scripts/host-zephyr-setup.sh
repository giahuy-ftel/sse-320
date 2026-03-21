#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"

DEFAULT_WORKSPACE="${ROOT_DIR}/sw/zephyrproject"
DEFAULT_REF="v3.7.0"
DEFAULT_REMOTE="https://github.com/zephyrproject-rtos/zephyr"

WORKSPACE="${DEFAULT_WORKSPACE}"
ZEPHYR_REF="${DEFAULT_REF}"
ZEPHYR_REMOTE="${DEFAULT_REMOTE}"

usage() {
  cat <<USAGE
Usage: $(basename "$0") [--workspace <path>] [--ref <tag-or-branch>] [--remote <git-url>]

Options:
  --workspace  Target Zephyr workspace path (default: ${DEFAULT_WORKSPACE})
  --ref        Zephyr ref to initialize with (default: ${DEFAULT_REF})
  --remote     Zephyr manifest remote URL (default: ${DEFAULT_REMOTE})
  -h, --help   Show this help

What it does:
  1) Creates a Python virtual environment at <workspace>/.venv
  2) Installs/updates west in that venv
  3) Runs west init (first run only)
  4) Runs west update
  5) Runs west zephyr-export
  6) Installs Zephyr Python requirements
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

for cmd in git python3; do
  if ! command -v "${cmd}" >/dev/null 2>&1; then
    echo "Missing required command: ${cmd}" >&2
    exit 1
  fi
done

if ! python3 -m venv --help >/dev/null 2>&1; then
  echo "python3-venv is required. Please install it (e.g. sudo apt install python3-venv)." >&2
  exit 1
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
west update
west zephyr-export
python -m pip install -r zephyr/scripts/requirements.txt

cat <<DONE

Zephyr setup complete.

Workspace: ${WORKSPACE}
Virtual env: ${WORKSPACE}/.venv
Zephyr path: ${WORKSPACE}/zephyr

To use this environment in a shell:
  source "${WORKSPACE}/.venv/bin/activate"

DONE
