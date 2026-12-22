#!/bin/sh
## X3D Toggle service-owned developer observer.

umask 0002

if [ "$X3D_DEBUG_SERVICE" != "1" ]; then
    echo "X3D debug observer must be started through x3d-toggle-debug.service." >&2
    exit 1
fi

ROOT_REPO="$(cd "$(dirname "$0")/../../.." && pwd)"
. "$ROOT_REPO/framework/framework.sh"

AUDIT_FILE="$VAR_AUDITS/debug-current.audit"
: > "$AUDIT_FILE"
chmod 0664 "$AUDIT_FILE" 2>/dev/null || true

printf '[%s] X3D debug observer starting\n' "$(date -u +%s)" >> "$AUDIT_FILE"

/usr/bin/x3d-toggle watch --porcelain >> "$AUDIT_FILE" 2>&1 &
WATCH_PID=$!

cleanup() {
    [ -n "${WATCH_PID:-}" ] && kill "$WATCH_PID" 2>/dev/null
    [ -n "${WATCH_PID:-}" ] && wait "$WATCH_PID" 2>/dev/null
    printf '[%s] X3D debug observer stopped\n' "$(date -u +%s)" >> "$AUDIT_FILE"
    exit 0
}
trap cleanup INT TERM

TRACE_PIPE=""
if [ -r /sys/kernel/tracing/trace_pipe ]; then
    TRACE_PIPE=/sys/kernel/tracing/trace_pipe
elif [ -r /sys/kernel/debug/tracing/trace_pipe ]; then
    TRACE_PIPE=/sys/kernel/debug/tracing/trace_pipe
fi

if [ -n "$TRACE_PIPE" ]; then
    while IFS= read -r line; do
        case "$line" in
            *X3D*) printf '%s\n' "$line" >> "$AUDIT_FILE" ;;
        esac
    done < "$TRACE_PIPE"
else
    printf '[%s] trace pipe unavailable; runtime IPC stream remains active\n' \
        "$(date -u +%s)" >> "$AUDIT_FILE"
    wait "$WATCH_PID"
fi
