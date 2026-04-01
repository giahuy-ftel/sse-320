#!/usr/bin/env bash
set -euo pipefail

is_container() {
  [[ -f /.dockerenv ]] && return 0
  grep -qaE '(docker|containerd|kubepods)' /proc/1/cgroup 2>/dev/null && return 0
  return 1
}

if is_container; then
  echo "Error: scripts/host-sse-320-fvp-install.sh must be run on host, not inside container." >&2
  exit 1
fi

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
VP_DIR="${ROOT_DIR}/vp"

ARCHIVE=""
INSTALL_DIR="${HOME}/FVP_Corstone_SSE-320"
ACCEPT_EULA=0

usage() {
  cat <<USAGE
Usage: $(basename "$0") [--archive <path>] [--install-dir <path>] --accept-eula

Options:
  --archive      Path to FVP archive (.tgz).
                 Default: first match in ./vp/FVP_Corstone_SSE-320*_Linux64.tgz
  --install-dir  Installation directory.
                 Default: ${HOME}/FVP_Corstone_SSE-320
  --accept-eula  Required. Confirms EULA acceptance for non-interactive install.
  -h, --help     Show help.
USAGE
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --archive)
      ARCHIVE="$2"
      shift 2
      ;;
    --install-dir)
      INSTALL_DIR="$2"
      shift 2
      ;;
    --accept-eula)
      ACCEPT_EULA=1
      shift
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

if [[ "${ACCEPT_EULA}" -ne 1 ]]; then
  echo "Error: --accept-eula is required." >&2
  usage
  exit 1
fi

if [[ -z "${ARCHIVE}" ]]; then
  ARCHIVE="$(find "${VP_DIR}" -maxdepth 1 -type f -name 'FVP_Corstone_SSE-320*_Linux64.tgz' | head -n 1 || true)"
fi

if [[ -z "${ARCHIVE}" || ! -f "${ARCHIVE}" ]]; then
  echo "Error: FVP archive not found. Expected in ${VP_DIR} or pass --archive <path>." >&2
  exit 1
fi

if head -n 1 "${ARCHIVE}" | grep -q '^version https://git-lfs.github.com/spec/v1$'; then
  echo "Error: ${ARCHIVE} is a Git LFS pointer, not the real .tgz archive." >&2
  echo "Run these commands on host, then retry:" >&2
  echo "  git lfs install" >&2
  echo "  git lfs pull --include \"vp/FVP_Corstone_SSE-320*_Linux64.tgz\"" >&2
  exit 1
fi

if ! tar -tzf "${ARCHIVE}" >/dev/null 2>&1; then
  echo "Error: ${ARCHIVE} is not a valid gzip-compressed tar archive." >&2
  echo "Re-download or re-fetch the FVP archive, then retry." >&2
  exit 1
fi

INSTALLER="${VP_DIR}/FVP_Corstone_SSE-320.sh"

echo "Using archive: ${ARCHIVE}"
echo "Install dir:  ${INSTALL_DIR}"

if [[ ! -f "${INSTALLER}" ]]; then
  echo "Extracting installer to ${VP_DIR} ..."
  tar -xzf "${ARCHIVE}" -C "${VP_DIR}" FVP_Corstone_SSE-320.sh
fi

chmod +x "${INSTALLER}"

"${INSTALLER}" \
  --i-agree-to-the-contained-eula \
  --no-interactive \
  --force \
  --destination "${INSTALL_DIR}"

echo ""
echo "FVP installation complete."
echo "Installed at: ${INSTALL_DIR}"
