#!/bin/sh
## shellcheck audit for the X3D Toggle Project
## `shellcheck.sh`
## Usage: x3d-toggle linter shell
## Runs shellcheck over LINT_TARGETS_SH.

. "$(dirname "$0")/lint-common.sh"
lint_begin
lint_require_source "shellcheck" || exit 0

printf_step "${SHIELD} Running shellcheck for syntax errors..."
# shellcheck disable=SC2086
shellcheck -e SC1090,SC1091 $LINT_TARGETS_SH \
    > "$JOURNAL_AUDIT/shellcheck.txt" 2>&1 || {
        _shell_rc=$?
        journal_write -audit "shellcheck" \
            "$JOURNAL_AUDIT/shellcheck.txt" "$_shell_rc"
        exit "$_shell_rc"
    }

lint_report "shellcheck" "$JOURNAL_AUDIT/shellcheck.txt"
exit 0
