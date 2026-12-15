#!/bin/sh
## Install-Time y-cruncher Discovery Probe for X3D Toggle
## `ycruncher.sh`
## Scans $PATH and standard FHS locations ONCE during installation/upgrade and
## persists ycruncher_binary_path + ycruncher_available to system state so normal
## GUI launches perform an O(1) file read with zero runtime directory scans.

set -eu

STATE_OUT="${DIR_ETC:-/etc/x3d-toggle.d}/ycruncher.conf"
MODE="probe"

while [ "$#" -gt 0 ]; do
    case "$1" in
        --probe-install)
            MODE="probe"
            shift
            ;;
        --output)
            if [ "$#" -lt 2 ]; then
                echo "Missing path for --output" >&2
                exit 2
            fi
            STATE_OUT="$2"
            shift 2
            ;;
        *)
            echo "Unknown option: $1" >&2
            exit 2
            ;;
    esac
done

validate_candidate() {
    _cand="$1"
    [ -n "$_cand" ] || return 1
    [ -e "$_cand" ] || return 1
    _resolved="$(readlink -f "$_cand" 2>/dev/null || printf '%s' "$_cand")"
    [ -f "$_resolved" ] || return 1
    [ -x "$_resolved" ] || return 1

    if command -v timeout >/dev/null 2>&1; then
        _out="$(timeout 4 "$_resolved" skip-warnings pause:-2 colors:0 status:none sysinfo </dev/null 2>&1 || true)"
    else
        _out="$("$_resolved" skip-warnings pause:-2 colors:0 status:none sysinfo </dev/null 2>&1 || true)"
    fi

    case "$_out" in
        *"y-cruncher"*) ;;
        *) return 1 ;;
    esac
    case "$_out" in
        *"CPU does not support"*|*"No compatible binary"*) return 1 ;;
    esac

    _ver="$(printf '%s\n' "$_out" | sed -n 's/.*y-cruncher \(v[^[:cntrl:]]*\).*/\1/p' | head -n 1)"
    [ -n "$_ver" ] || _ver="detected"
    _isa="$(printf '%s\n' "$_out" | sed -n 's/^Auto-Selecting:[[:space:]]*//p' | head -n 1)"

    FOUND_PATH="$_resolved"
    FOUND_VERSION="$_ver"
    FOUND_ISA="$_isa"
    return 0
}

probe_install() {
    FOUND_PATH=""
    FOUND_VERSION=""
    FOUND_ISA=""
    FOUND_OK="false"
    FOUND_STATUS="y-cruncher not detected — configure in Extras"

    # 1. Search $PATH entries dynamically
    _old_ifs="$IFS"
    IFS=":"
    for _dir in ${PATH:-}; do
        [ -n "$_dir" ] || continue
        if validate_candidate "$_dir/y-cruncher"; then
            FOUND_OK="true"
            FOUND_STATUS="Valid ($FOUND_VERSION)"
            break
        fi
    done
    IFS="$_old_ifs"

    # 2. Standard FHS fallback locations (no local/user hardcoding)
    if [ "$FOUND_OK" != "true" ]; then
        for _cand in /usr/local/bin/y-cruncher /usr/bin/y-cruncher /opt/y-cruncher/y-cruncher; do
            if validate_candidate "$_cand"; then
                FOUND_OK="true"
                FOUND_STATUS="Valid ($FOUND_VERSION)"
                break
            fi
        done
    fi

    _out_dir="$(dirname "$STATE_OUT")"
    mkdir -p "$_out_dir"
    _tmp="${STATE_OUT}.tmp.$$"
    cat > "$_tmp" << EOF
# Persisted install-time y-cruncher discovery state (read O(1) at startup)
ycruncher_binary_path=${FOUND_PATH}
ycruncher_available=${FOUND_OK}
ycruncher_version=${FOUND_VERSION}
ycruncher_isa=${FOUND_ISA}
ycruncher_override=false
ycruncher_status=${FOUND_STATUS}
EOF
    chmod 644 "$_tmp"
    mv -f "$_tmp" "$STATE_OUT"
}

if [ "$MODE" = "probe" ]; then
    probe_install
fi
