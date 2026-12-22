#!/bin/sh
## cppcheck scan for the X3D Toggle Project
## `cppcheck.sh`
## Usage: x3d-toggle linter cppc
## C11/POSIX scan of src/ with the LINT_CPPCHECK_* checks enabled.

. "$(dirname "$0")/lint-common.sh"
lint_begin
lint_require_source "cppcheck" || exit 0

CPPCHECK_FLAGS="--error-exitcode=1 --std=c11 --library=posix --platform=unix64 --suppress=missingIncludeSystem --suppress=missingInclude --suppress=normalCheckLevelMaxBranches --suppress=checkLevelNormal --suppress=checkersReport --suppress=unusedFunction --suppress=staticFunction --suppress=constParameter --suppress=constParameterCallback --suppress=style --suppress=memleak:src/frontend/gtk4/api/api_widgets.c"
CPP_EN=""
[ "${LINT_CPPCHECK_ALL:-disabled}" = "enabled" ] && \
    CPP_EN="${CPP_EN}warning,performance,portability,information,"
[ "${LINT_CPPCHECK_WARNING:-disabled}" = "enabled" ] && CPP_EN="${CPP_EN}warning,"
[ "${LINT_CPPCHECK_PERFORMANCE:-disabled}" = "enabled" ] && CPP_EN="${CPP_EN}performance,"
[ "${LINT_CPPCHECK_PORTABILITY:-disabled}" = "enabled" ] && CPP_EN="${CPP_EN}portability,"
[ "${LINT_CPPCHECK_INFORMATION:-disabled}" = "enabled" ] && CPP_EN="${CPP_EN}information,"
[ "${LINT_CPPCHECK_UNUSED:-disabled}" = "enabled" ] && CPP_EN="${CPP_EN}unusedFunction,"
CPP_EN="${CPP_EN%,}"
[ -n "$CPP_EN" ] && CPPCHECK_FLAGS="${CPPCHECK_FLAGS} --enable=${CPP_EN}"

printf_step "${SEARCH} Running cppcheck (C11/POSIX Scan) for bugs..."
make -s framework \
    DIR_BUILD="${X3D_BUILD:-$ROOT_REPO/build}" \
    BIN_DIR="${X3D_BIN:-$ROOT_REPO/bin}" >/dev/null 2>&1 || true
# shellcheck disable=SC2086
cppcheck --inline-suppr --suppress=unmatchedSuppression \
    $CPPCHECK_FLAGS --library=gtk \
    -I"${X3D_BUILD:-$ROOT_REPO/build}" -Iinclude \
    -Isrc/frontend/gtk4 -Isrc/frontend/gtk4/pages \
    -Isrc/frontend/gtk4/popups -Isrc/frontend/gtk4/sni -D__asm__\(x\)= \
    -i"${X3D_BUILD:-$ROOT_REPO/build}" \
    -isrc/core/libc.c -isrc/runtime/engine/bpf/bpf.c \
    -isrc/frontend/qt6 -isrc/frontend/kdialog \
    src > "$JOURNAL_AUDIT/cppcheck.txt" 2>&1 || {
        _cppcheck_rc=$?
        journal_write -audit "cppcheck" \
            "$JOURNAL_AUDIT/cppcheck.txt" "$_cppcheck_rc"
        exit "$_cppcheck_rc"
    }

lint_report "cppcheck" "$JOURNAL_AUDIT/cppcheck.txt"
exit 0
