#!/bin/sh
## cppcheck scan for the X3D Toggle Project
## `cppcheck.sh`
## Usage: x3d-toggle linter cppc
## C11/POSIX scan of src/ with the LINT_CPPCHECK_* checks enabled.

. "$(dirname "$0")/lint-common.sh"
lint_begin
lint_require_source "cppcheck" || exit 0

CPPCHECK_FLAGS="--error-exitcode=1 --std=c11 --library=posix --platform=unix64 --suppress=missingIncludeSystem --suppress=missingInclude --suppress=normalCheckLevelMaxBranches --suppress=checkLevelNormal --suppress=checkersReport --suppress=unusedFunction --suppress=staticFunction --suppress=constParameter --suppress=constParameterCallback"
CPP_EN=""
[ "${LINT_CPPCHECK_ALL:-disabled}" = "enabled" ] && CPP_EN="${CPP_EN}all,"
[ "${LINT_CPPCHECK_WARNING:-disabled}" = "enabled" ] && CPP_EN="${CPP_EN}warning,"
[ "${LINT_CPPCHECK_STYLE:-disabled}" = "enabled" ] && CPP_EN="${CPP_EN}style,"
[ "${LINT_CPPCHECK_PERFORMANCE:-disabled}" = "enabled" ] && CPP_EN="${CPP_EN}performance,"
[ "${LINT_CPPCHECK_PORTABILITY:-disabled}" = "enabled" ] && CPP_EN="${CPP_EN}portability,"
[ "${LINT_CPPCHECK_INFORMATION:-disabled}" = "enabled" ] && CPP_EN="${CPP_EN}information,"
[ "${LINT_CPPCHECK_UNUSED:-disabled}" = "enabled" ] && CPP_EN="${CPP_EN}unusedFunction,"
CPP_EN="${CPP_EN%,}"
[ -n "$CPP_EN" ] && CPPCHECK_FLAGS="${CPPCHECK_FLAGS} --enable=${CPP_EN}"

printf_step "${SEARCH} Running cppcheck (C11/POSIX Scan) for bugs..."
make -s framework >/dev/null 2>&1 || true
# shellcheck disable=SC2086
cppcheck --inline-suppr --suppress=unmatchedSuppression $CPPCHECK_FLAGS --library=gtk -Ibuild -Iinclude -Isrc/frontend/gtk4 -Isrc/frontend/gtk4/pages -Isrc/frontend/gtk4/popups -D__asm__\(x\)= -ibuild -isrc/core/libc.c -isrc/runtime/engine/bpf/bpf.c src > "$JOURNAL_AUDIT/cppcheck.txt" 2>&1 || journal_write -audit "cppcheck" "$JOURNAL_AUDIT/cppcheck.txt" "$?"

lint_report "cppcheck" "$JOURNAL_AUDIT/cppcheck.txt"
exit 0
