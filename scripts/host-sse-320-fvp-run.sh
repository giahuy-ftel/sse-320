#!/usr/bin/env bash
set -euo pipefail

is_container() {
  [[ -f /.dockerenv ]] && return 0
  grep -qaE '(docker|containerd|kubepods)' /proc/1/cgroup 2>/dev/null && return 0
  return 1
}

if is_container; then
  echo "Error: scripts/host-sse-320-fvp-run.sh must be run on host, not inside container." >&2
  exit 1
fi

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"

# Repo-specific defaults for this project.
INSTALL_DIR="${ROOT_DIR}/vp/FVP_Corstone_SSE-320"
MODEL_BIN="${INSTALL_DIR}/models/Linux64_GCC-9.3/FVP_Corstone_SSE-320"
ZEPHYR_ELF="${ROOT_DIR}/sw/build/zephyr/zephyr.elf"

PRINT_MODEL_HELP=0
ENABLE_GUI=0

cleanup_stale_telnet_ports() {
  # Old FVP telnetterminal/xterm helpers can survive and keep 5000-5003 busy.
  local pids
  pids="$(lsof -tiTCP:5000-5003 -sTCP:LISTEN 2>/dev/null || true)"
  if [[ -n "${pids}" ]]; then
    echo "Info: cleaning stale listeners on TCP 5000-5003: ${pids}" >&2
    kill ${pids} 2>/dev/null || true
    sleep 0.2
    kill -9 ${pids} 2>/dev/null || true
  fi
}

add_headless_args() {
  RUN_ARGS+=(
    -C mps4_board.visualisation.disable-visualisation=1
    -C vis_hdlcd.disable_visualisation=1
    -C mps4_board.telnetterminal0.start_telnet=0
    -C mps4_board.telnetterminal1.start_telnet=0
    -C mps4_board.telnetterminal2.start_telnet=0
    -C mps4_board.telnetterminal5.start_telnet=0
  )
}

usage() {
  cat <<USAGE
Usage: $(basename "$0") [--gui] [--help-model]

Options:
  --gui         Enable FVP visualisation window (uses DISPLAY, or SCREEN as fallback).
  --help-model  Print FVP model help and exit.
  -h, --help    Show this help and exit.
USAGE
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --gui)
      ENABLE_GUI=1
      shift
      ;;
    --help-model)
      PRINT_MODEL_HELP=1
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

if [[ ! -x "${MODEL_BIN}" ]]; then
  echo "Error: FVP executable not found or not executable:" >&2
  echo "  ${MODEL_BIN}" >&2
  echo "Install first with:" >&2
  echo "  ./scripts/host-sse-320-fvp-install.sh --accept-eula --install-dir ./vp/FVP_Corstone_SSE-320" >&2
  exit 1
fi

if [[ "${PRINT_MODEL_HELP}" -eq 1 ]]; then
  exec "${MODEL_BIN}" --help
fi

# Minimal runtime env for bundled Python shared libs used by FVP.
export PYTHONHOME="${INSTALL_DIR}/python"
if [[ "${ENABLE_GUI}" -eq 1 ]]; then
  # GUI mode: keep system GL libs first, then FVP python libs.
  export LD_LIBRARY_PATH="/usr/lib/x86_64-linux-gnu:/lib/x86_64-linux-gnu:${INSTALL_DIR}/python/lib:${LD_LIBRARY_PATH:-}"
  export LIBGL_DRIVERS_PATH="/usr/lib/x86_64-linux-gnu/dri"
  # Remote/SSH sessions are more stable with software GL.
  export LIBGL_ALWAYS_SOFTWARE=1
  export MESA_LOADER_DRIVER_OVERRIDE=llvmpipe
else
  export LD_LIBRARY_PATH="${INSTALL_DIR}/python/lib:${LD_LIBRARY_PATH:-}"
fi

RUN_ARGS=(
  # Keep exactly aligned with Zephyr mps4 board.cmake / run_armfvp defaults.
  # Match board overlay: SRAM=16 MiB, ISRAM(QSPI SRAM backing)=18 MiB.
  -C mps4_board.FPGA_SRAM_SIZE=16 #Allowed 1..16
  -C mps4_board.QSPI_SRAM_SIZE=18
  -C mps4_board.subsystem.iotss3_systemcontrol.INITSVTOR_RST=0
  -C mps4_board.subsystem.cpu0.MPU_S=16
  -C mps4_board.subsystem.ethosu.num_macs=2048
  -C mps4_board.uart0.out_file=-
  -C mps4_board.uart0.unbuffered_output=1
  -C mps4_board.uart1.out_file=-
  -C mps4_board.uart1.unbuffered_output=1
  -C mps4_board.uart2.out_file=-
  -C mps4_board.uart2.unbuffered_output=1
  -C core_clk.mul=540000000
  # -C mps4_board.subsystem.ethosu.extra_args="--fast"
  -C mps4_board.v_path="${ROOT_DIR}/sw/IPC-SSE-320/projects/ipc/sources/vsi-interface/video/python"
)

if [[ "${ENABLE_GUI}" -eq 0 ]]; then
  add_headless_args
else
  if [[ -z "${DISPLAY:-}" ]]; then
    if [[ -n "${SCREEN:-}" ]]; then
      export DISPLAY="${SCREEN}"
      echo "Info: --gui requested, DISPLAY was unset, using SCREEN=${SCREEN}." >&2
    else
      echo "Warning: --gui requested but neither DISPLAY nor SCREEN is set. Falling back to headless mode." >&2
      add_headless_args
    fi
  fi
fi

if [[ -f "${ZEPHYR_ELF}" ]]; then
  cleanup_stale_telnet_ports
  echo "Using Zephyr ELF: ${ZEPHYR_ELF}"
  RUN_ARGS+=( -a "${ZEPHYR_ELF}" )
else
  echo "Error: Zephyr ELF not found at ${ZEPHYR_ELF}" >&2
  echo "Build first, then re-run this script." >&2
  exit 1
fi

exec "${MODEL_BIN}" "${RUN_ARGS[@]}"
