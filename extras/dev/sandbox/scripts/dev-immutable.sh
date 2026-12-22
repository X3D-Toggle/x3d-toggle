#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
SANDBOX_DIR="$(cd -- "${SCRIPT_DIR}/.." && pwd)"
SANDBOX_BUILD="${SANDBOX_DIR}/build"
UX_DIR="$(cd -- "${SANDBOX_DIR}/../../../src/frontend/ux" && pwd)"
UX_BUILD="${UX_DIR}/build"

BACKEND="qt6"
ALLOW_HW_WRITE=0
BWRAP_RO_ROOT=0
NO_BUILD=0
CHECK_MODE=0
CUSTOM_RUNTIME_DIR=""
CUSTOM_CONFIG_DIR=""
CUSTOM_PLUGIN_DIR=""

usage() {
  cat <<'EOF'
Usage: dev-immutable.sh [OPTIONS]
  --backend=qt6|gtk4     Select local UI backend plugin (default: qt6)
  --allow-hw-write       Permit live writes to amd_x3d_vcache (default: telemetry-only)
  --bwrap-ro-root        Wrap daemon in bwrap RO-root when --allow-hw-write is set
  --runtime-dir=PATH     Override IPC runtime directory (default: $XDG_RUNTIME_DIR/x3d-toggle-dev)
  --config-dir=PATH      Override dev config directory (default: $XDG_CACHE_HOME/x3d-toggle-dev/config)
  --plugin-dir=PATH      Override local plugin directory (default: <sandbox-build>/plugins)
  --no-build             Skip incremental CMake build verification
  --check                Run automated headless Phase 3 overlay + IPC gate check and exit
  -h, --help             Show this help message
EOF
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --backend=*)
      BACKEND="${1#--backend=}"
      shift
      ;;
    --backend)
      BACKEND="${2:-}"
      shift 2
      ;;
    --allow-hw-write)
      ALLOW_HW_WRITE=1
      shift
      ;;
    --bwrap-ro-root)
      BWRAP_RO_ROOT=1
      shift
      ;;
    --runtime-dir=*)
      CUSTOM_RUNTIME_DIR="${1#--runtime-dir=}"
      shift
      ;;
    --runtime-dir)
      CUSTOM_RUNTIME_DIR="${2:-}"
      shift 2
      ;;
    --config-dir=*)
      CUSTOM_CONFIG_DIR="${1#--config-dir=}"
      shift
      ;;
    --config-dir)
      CUSTOM_CONFIG_DIR="${2:-}"
      shift 2
      ;;
    --plugin-dir=*)
      CUSTOM_PLUGIN_DIR="${1#--plugin-dir=}"
      shift
      ;;
    --plugin-dir)
      CUSTOM_PLUGIN_DIR="${2:-}"
      shift 2
      ;;
    --no-build)
      NO_BUILD=1
      shift
      ;;
    --check)
      CHECK_MODE=1
      shift
      ;;
    -h|--help)
      usage
      exit 0
      ;;
    *)
      printf 'dev-immutable.sh: unknown option: %s\n' "$1" >&2
      usage >&2
      exit 2
      ;;
  esac
done

if [[ "$BACKEND" != "qt6" && "$BACKEND" != "gtk4" ]]; then
  printf 'dev-immutable.sh: unsupported backend "%s" (expected qt6 or gtk4)\n' "$BACKEND" >&2
  exit 2
fi

if [[ -n "$CUSTOM_RUNTIME_DIR" ]]; then
  RUNTIME_DIR="${CUSTOM_RUNTIME_DIR%/}"
elif [[ -n "${XDG_RUNTIME_DIR:-}" ]]; then
  RUNTIME_DIR="${XDG_RUNTIME_DIR%/}/x3d-toggle-dev"
else
  RUNTIME_DIR="/tmp/x3d-toggle-dev-$(id -u)"
fi

if [[ -n "$CUSTOM_CONFIG_DIR" ]]; then
  CONFIG_DIR="${CUSTOM_CONFIG_DIR%/}"
elif [[ -n "${XDG_CACHE_HOME:-}" ]]; then
  CONFIG_DIR="${XDG_CACHE_HOME%/}/x3d-toggle-dev/config"
elif [[ -n "${HOME:-}" ]]; then
  CONFIG_DIR="${HOME%/}/.cache/x3d-toggle-dev/config"
else
  CONFIG_DIR="${RUNTIME_DIR}/config"
fi

if [[ -n "$CUSTOM_PLUGIN_DIR" ]]; then
  PLUGIN_DIR="${CUSTOM_PLUGIN_DIR%/}"
else
  PLUGIN_DIR="${SANDBOX_BUILD}/plugins"
fi

if [[ "$NO_BUILD" -eq 0 ]]; then
  if [[ ! -f "${SANDBOX_BUILD}/CMakeCache.txt" ]]; then
    cmake -S "$SANDBOX_DIR" -B "$SANDBOX_BUILD" \
      -DX3D_ENABLE_WORKBENCH=ON -DX3D_ENABLE_LANDLOCK=ON -DBUILD_TESTING=ON
  fi
  cmake --build "$SANDBOX_BUILD" -j

  if [[ ! -f "${UX_BUILD}/CMakeCache.txt" ]]; then
    cmake -S "$UX_DIR" -B "$UX_BUILD" -DBUILD_TESTING=ON
  fi
  cmake --build "$UX_BUILD" -j
fi

DAEMON_BIN="${SANDBOX_BUILD}/x3d-toggled"
UX_BIN="${UX_BUILD}/x3d-toggle-ux"

if [[ ! -x "$DAEMON_BIN" ]]; then
  printf 'dev-immutable.sh: missing daemon binary: %s\n' "$DAEMON_BIN" >&2
  exit 1
fi
if [[ ! -x "$UX_BIN" ]]; then
  printf 'dev-immutable.sh: missing UI host binary: %s\n' "$UX_BIN" >&2
  exit 1
fi

mkdir -p "$RUNTIME_DIR" "$CONFIG_DIR"

if [[ -z "$CUSTOM_PLUGIN_DIR" ]]; then
  mkdir -p "$PLUGIN_DIR"
  for so_name in libui_backend_qt6.so libui_backend_gtk4.so; do
    if [[ -f "${UX_BUILD}/${so_name}" ]]; then
      ln -sf "${UX_BUILD}/${so_name}" "${PLUGIN_DIR}/${so_name}"
    fi
  done
fi

DAEMON_PID=""
BROADWAY_PID=""
BROADWAY_TMP=""

cleanup() {
  if [[ -n "$BROADWAY_PID" ]] && kill -0 "$BROADWAY_PID" 2>/dev/null; then
    kill -TERM "$BROADWAY_PID" 2>/dev/null || true
    wait "$BROADWAY_PID" 2>/dev/null || true
  fi
  if [[ -n "$BROADWAY_TMP" && -d "$BROADWAY_TMP" ]]; then
    rm -rf "$BROADWAY_TMP"
  fi
  if [[ -n "$DAEMON_PID" ]] && kill -0 "$DAEMON_PID" 2>/dev/null; then
    kill -TERM "$DAEMON_PID" 2>/dev/null || true
    wait "$DAEMON_PID" 2>/dev/null || true
  fi
}
trap cleanup EXIT INT TERM

SOCKET_PATH="${RUNTIME_DIR}/daemon.sock"
rm -f "$SOCKET_PATH"

DAEMON_ARGS=(
  "$DAEMON_BIN"
  "--env=immutable"
  "--runtime-dir=${RUNTIME_DIR}"
  "--plugin-dir=${PLUGIN_DIR}"
  "--config-dir=${CONFIG_DIR}"
)
if [[ "$ALLOW_HW_WRITE" -eq 1 ]]; then
  DAEMON_ARGS+=("--allow-hw-write")
fi

LAUNCH_CMD=("${DAEMON_ARGS[@]}")
if [[ "$ALLOW_HW_WRITE" -eq 1 && "$BWRAP_RO_ROOT" -eq 1 ]]; then
  if command -v bwrap >/dev/null 2>&1; then
    BWRAP_CMD=(
      bwrap
      --die-with-parent
      --ro-bind / /
      --dev /dev
      --proc /proc
      --bind "$RUNTIME_DIR" "$RUNTIME_DIR"
      --bind "$CONFIG_DIR" "$CONFIG_DIR"
      --bind "$SANDBOX_BUILD" "$SANDBOX_BUILD"
    )
    if [[ -d /sys/bus/platform/drivers/amd_x3d_vcache ]]; then
      BWRAP_CMD+=(--bind /sys/bus/platform/drivers/amd_x3d_vcache /sys/bus/platform/drivers/amd_x3d_vcache)
    fi
    LAUNCH_CMD=("${BWRAP_CMD[@]}" -- "${DAEMON_ARGS[@]}")
  else
    printf 'dev-immutable.sh: warning: bwrap not found; launching without RO-root wrapper\n' >&2
  fi
fi

"${LAUNCH_CMD[@]}" &
DAEMON_PID=$!

READY=0
for _ in $(seq 1 100); do
  if [[ -S "$SOCKET_PATH" ]]; then
    READY=1
    break
  fi
  if ! kill -0 "$DAEMON_PID" 2>/dev/null; then
    printf 'dev-immutable.sh: daemon exited prematurely\n' >&2
    exit 1
  fi
  sleep 0.03
done

if [[ "$READY" -ne 1 ]]; then
  printf 'dev-immutable.sh: timed out waiting for %s\n' "$SOCKET_PATH" >&2
  exit 1
fi

export X3D_TOGGLE_ENV="immutable"
export X3D_TOGGLE_RUNTIME_DIR="$RUNTIME_DIR"
export X3D_TOGGLE_PLUGIN_DIR="$PLUGIN_DIR"
export X3D_TOGGLE_CONFIG_DIR="$CONFIG_DIR"

UX_ARGS=(
  "$UX_BIN"
  "--env=immutable"
  "--backend=${BACKEND}"
  "--runtime-dir=${RUNTIME_DIR}"
  "--plugin-dir=${PLUGIN_DIR}"
  "--config-dir=${CONFIG_DIR}"
)

if [[ "$CHECK_MODE" -eq 1 ]]; then
  UX_ARGS+=("--ipc-probe")
  if [[ "$BACKEND" == "qt6" ]]; then
    export QT_QPA_PLATFORM="offscreen"
  else
    if command -v gtk4-broadwayd >/dev/null 2>&1; then
      BROADWAY_TMP="$(mktemp -d /tmp/x3d-bwd-XXXXXX)"
      BWD_PORT=$(( 50 + ($$ % 40) ))
      gtk4-broadwayd -u "${BROADWAY_TMP}/httpd.sock" ":${BWD_PORT}" >/dev/null 2>&1 &
      BROADWAY_PID=$!
      sleep 0.1
      export GDK_BACKEND="broadway"
      export BROADWAY_DISPLAY=":${BWD_PORT}"
    fi
    if [[ -f "${UX_BUILD}/lsan_thirdparty.supp" ]]; then
      export LSAN_OPTIONS="suppressions=${UX_BUILD}/lsan_thirdparty.supp"
    fi
  fi

  PROBE_OUT="$("${UX_ARGS[@]}")"
  printf '%s\n' "$PROBE_OUT"

  LOADED_LINE="$(printf '%s\n' "$PROBE_OUT" | grep '^UX_LOADED_PLUGIN=' || true)"
  SOCKET_LINE="$(printf '%s\n' "$PROBE_OUT" | grep '^UX_IPC_SOCKET=' || true)"
  STATUS_LINE="$(printf '%s\n' "$PROBE_OUT" | grep '^UX_IPC_STATUS=' || true)"

  if [[ "$LOADED_LINE" != "UX_LOADED_PLUGIN=${PLUGIN_DIR}/libui_backend_${BACKEND}.so" ]]; then
    printf 'dev-immutable.sh: unexpected plugin path: %s\n' "$LOADED_LINE" >&2
    exit 1
  fi
  if [[ "$LOADED_LINE" == *"/usr/lib/"* ]]; then
    printf 'dev-immutable.sh: plugin resolved from /usr/lib instead of dev overlay!\n' >&2
    exit 1
  fi
  if [[ "$SOCKET_LINE" != "UX_IPC_SOCKET=${SOCKET_PATH}" ]]; then
    printf 'dev-immutable.sh: unexpected IPC socket: %s\n' "$SOCKET_LINE" >&2
    exit 1
  fi
  if [[ "$STATUS_LINE" != *"OK env=immutable"* ]]; then
    printf 'dev-immutable.sh: unexpected daemon status: %s\n' "$STATUS_LINE" >&2
    exit 1
  fi
  printf '[dev-immutable] check PASS (backend=%s socket=%s)\n' "$BACKEND" "$SOCKET_PATH"
  exit 0
fi

"${UX_ARGS[@]}"
