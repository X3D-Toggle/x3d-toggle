#!/bin/sh
## Shared setup for the developer lint tools (sourced, never executed)
## `lint-common.sh`
##
## Sourced by clang.sh, cppcheck.sh, shellcheck.sh, and valgrind.sh. The framework
## comes from the tree these scripts run from (the installed root when installed);
## lint targets and builds use the source checkout.

# Settings below are read by the tool scripts that source this file
# shellcheck disable=SC2034
_lint_tree="$(cd "$(dirname "$0")/../../.." && pwd)"

# Arguments from x3d-toggle linter (or a direct run): --report, --session=<epoch>
_lint_report=0
_lint_session=""
for _lint_arg in "$@"; do
    case "$_lint_arg" in
        --report) _lint_report=1 ;;
        --session=*) _lint_session="${_lint_arg#--session=}" ;;
    esac
done

. "$_lint_tree/framework/framework.sh"

ROOT_REPO="$_lint_tree"
if [ ! -f "$ROOT_REPO/Makefile" ] && [ -f "/etc/x3d-toggle.d/source_root" ]; then
    # Installed copy: lint the checkout recorded at install time
    _saved_repo="$(head -n 1 /etc/x3d-toggle.d/source_root 2>/dev/null)"
    if [ -n "$_saved_repo" ] && [ -f "$_saved_repo/Makefile" ]; then
        ROOT_REPO="$_saved_repo"
    fi
fi

if [ -f "/etc/x3d-toggle.d/settings.conf" ]; then
    . "/etc/x3d-toggle.d/settings.conf"
elif [ -f "$ROOT_REPO/config/settings.conf" ]; then
    . "$ROOT_REPO/config/settings.conf"
fi

# Safely parse LINT_* keys from runtime.conf without sourcing [GAMES_*] sections
load_runtime_lint_conf() {
    _conf="$1"
    [ -r "$_conf" ] || return 0
    _cr=$(printf '\r')
    while IFS= read -r _line || [ -n "$_line" ]; do
        case "$_line" in
            "[GAMES_"*) break ;;
            LINT_*=*)
                _key="${_line%%=*}"
                _val="${_line#*=}"
                _val="${_val%"$_cr"}"
                case "$_key" in
                    LINT_CLANG_DIAGNOSTIC) LINT_CLANG_DIAGNOSTIC="$_val" ;;
                    LINT_CLANG_BUGPRONE) LINT_CLANG_BUGPRONE="$_val" ;;
                    LINT_CLANG_MODERNIZE) LINT_CLANG_MODERNIZE="$_val" ;;
                    LINT_CLANG_READABILITY) LINT_CLANG_READABILITY="$_val" ;;
                    LINT_CLANG_PERFORMANCE) LINT_CLANG_PERFORMANCE="$_val" ;;
                    LINT_CLANG_PORTABILITY) LINT_CLANG_PORTABILITY="$_val" ;;
                    LINT_CLANG_ANALYZER) LINT_CLANG_ANALYZER="$_val" ;;
                    LINT_CPPCHECK_ALL) LINT_CPPCHECK_ALL="$_val" ;;
                    LINT_CPPCHECK_WARNING) LINT_CPPCHECK_WARNING="$_val" ;;
                    LINT_CPPCHECK_STYLE) LINT_CPPCHECK_STYLE="$_val" ;;
                    LINT_CPPCHECK_PERFORMANCE) LINT_CPPCHECK_PERFORMANCE="$_val" ;;
                    LINT_CPPCHECK_PORTABILITY) LINT_CPPCHECK_PORTABILITY="$_val" ;;
                    LINT_CPPCHECK_INFORMATION) LINT_CPPCHECK_INFORMATION="$_val" ;;
                    LINT_CPPCHECK_UNUSED) LINT_CPPCHECK_UNUSED="$_val" ;;
                    LINT_VALGRIND_MODE) LINT_VALGRIND_MODE="$_val" ;;
                    LINT_VALGRIND_KINDS) LINT_VALGRIND_KINDS="$_val" ;;
                    LINT_VALGRIND_ORIGINS) LINT_VALGRIND_ORIGINS="$_val" ;;
                esac
                ;;
        esac
    done < "$_conf"
}

if [ -n "${X3D_BUILD:-}" ] && [ -r "$X3D_BUILD/runtime.conf" ]; then
    load_runtime_lint_conf "$X3D_BUILD/runtime.conf"
elif [ -r "$ROOT_REPO/build/runtime.conf" ]; then
    load_runtime_lint_conf "$ROOT_REPO/build/runtime.conf"
elif [ -r "/etc/x3d-toggle.d/runtime.conf" ]; then
    load_runtime_lint_conf "/etc/x3d-toggle.d/runtime.conf"
fi

# C auditing targets (relative to project root)
LINT_TARGETS_C="src/cli/toggle.c \
                src/cli/run.c \
                src/core/affinity.c \
                src/core/error.c \
                src/core/games.c \
                src/core/irq.c \
                src/core/libc.c \
                src/core/scheduler.c \
                src/ipc/socket.c \
                src/core/status.c \
                src/core/stress.c \
                src/core/systemd.c \
                src/ipc/worker.c \
                src/cli/*.c \
                src/runtime/*.c src/runtime/engine/*.c \
                src/runtime/engine/polling/*.c \
                src/runtime/engine/bpf/bpf-user.c"

LINT_TARGETS_SH="*.sh \
                 framework/*.sh \
                 extras/toolsets/*.sh \
                 extras/dev/dev-toolsets/*.sh \
                 extras/dev/*.sh"

# Enter the repository and create the audit journal for this run
lint_begin() {
    cd "$ROOT_REPO" || exit 1
    _lint_stamp="$(date -d "@${_lint_session:-$(date +%s)}" +"%Y-%m-%d_%H-%M-%S")"
    if framework_is_service_identity; then
        JOURNAL_AUDIT="$VAR_AUDITS/linter_$_lint_stamp"
        if [ "$(id -u)" -eq 0 ] && id -u x3d-toggle >/dev/null 2>&1 && getent group x3d-toggle >/dev/null 2>&1; then
            install -d -m 2775 -o x3d-toggle -g x3d-toggle "$JOURNAL_AUDIT" 2>/dev/null || true
        else
            mkdir -p "$JOURNAL_AUDIT" 2>/dev/null && chmod 2775 "$JOURNAL_AUDIT" 2>/dev/null || true
        fi
    else
        JOURNAL_AUDIT="$(framework_user_state_dir audits)/linter_$_lint_stamp"
        mkdir -p "$JOURNAL_AUDIT" 2>/dev/null || true
    fi
    if [ ! -d "$JOURNAL_AUDIT" ] || [ ! -w "$JOURNAL_AUDIT" ]; then
        JOURNAL_AUDIT="$ROOT_REPO/extras/dev/logging/audits/linter_$_lint_stamp"
        if ! mkdir -p "$JOURNAL_AUDIT" 2>/dev/null || [ ! -w "$JOURNAL_AUDIT" ]; then
            JOURNAL_AUDIT="${TMPDIR:-/tmp}/x3d-toggle-audits/linter_$_lint_stamp"
            mkdir -p "$JOURNAL_AUDIT"
        fi
    fi
}

# Source-tree tools need a checkout; without one, skip with a notice
lint_require_source() {
    if [ ! -f "$ROOT_REPO/Makefile" ]; then
        printf_step "2,${WARN} Source tree not found at $ROOT_REPO; run from source checkout for $1."
        return 1
    fi
}

# Print where results went; single-tool runs also print the report
lint_report() {
    if [ "$(id -u)" -eq 0 ]; then
        case "$JOURNAL_AUDIT" in
            "$VAR_LOG"/*)
                if id -u x3d-toggle >/dev/null 2>&1 && getent group x3d-toggle >/dev/null 2>&1; then
                    chown -Rh x3d-toggle:x3d-toggle "$JOURNAL_AUDIT" 2>/dev/null || true
                fi
                find "$JOURNAL_AUDIT" -type d ! -type l -exec chmod 2775 {} + 2>/dev/null || true
                find "$JOURNAL_AUDIT" -type f ! -type l -exec chmod 0664 {} + 2>/dev/null || true
                ;;
        esac
    fi
    printf_step "${ALRIGHT} $1 results saved in $JOURNAL_AUDIT"
    [ "$_lint_report" = "1" ] || return 0
    printf_br
    printf_step "📜 Analysis Report for $1:"
    if [ ! -f "$2" ]; then
        printf "    Report file not found or check skipped.\n"
    elif [ ! -s "$2" ]; then
        printf "    No issues found!\n"
    else
        while IFS= read -r _l_line || [ -n "$_l_line" ]; do
            echo "$_l_line"
        done < "$2"
    fi
    printf_br
    if [ "${X3D_GUI_TERM:-0}" = "1" ] && [ -t 0 ]; then
        printf "    Press [ENTER] to close window..."
        read -r _unused
    fi
}
