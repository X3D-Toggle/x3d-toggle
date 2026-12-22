#!/bin/sh
## clang-tidy audit for the X3D Toggle Project
## `clang.sh`
## Usage: x3d-toggle linter clang
## Builds the compile database with bear, then runs clang-tidy over LINT_TARGETS_C.

. "$(dirname "$0")/lint-common.sh"
lint_begin
lint_require_source "clang-tidy" || exit 0

CLANG_TIDY_CHECKS=""
[ "${LINT_CLANG_DIAGNOSTIC:-disabled}" = "enabled" ] && CLANG_TIDY_CHECKS="${CLANG_TIDY_CHECKS}clang-diagnostic-*,"
[ "${LINT_CLANG_BUGPRONE:-disabled}" = "enabled" ] && CLANG_TIDY_CHECKS="${CLANG_TIDY_CHECKS}bugprone-*,"
[ "${LINT_CLANG_MODERNIZE:-disabled}" = "enabled" ] && CLANG_TIDY_CHECKS="${CLANG_TIDY_CHECKS}modernize-*,"
[ "${LINT_CLANG_READABILITY:-disabled}" = "enabled" ] && CLANG_TIDY_CHECKS="${CLANG_TIDY_CHECKS}readability-*,"
[ "${LINT_CLANG_PERFORMANCE:-disabled}" = "enabled" ] && CLANG_TIDY_CHECKS="${CLANG_TIDY_CHECKS}performance-*,"
[ "${LINT_CLANG_PORTABILITY:-disabled}" = "enabled" ] && CLANG_TIDY_CHECKS="${CLANG_TIDY_CHECKS}portability-*,"
[ "${LINT_CLANG_ANALYZER:-disabled}" = "enabled" ] && CLANG_TIDY_CHECKS="${CLANG_TIDY_CHECKS}clang-analyzer-*,"
# Filter C++-only and C11/-nostdlib structural noise so genuine bugs stand out
CLANG_TIDY_CHECKS="${CLANG_TIDY_CHECKS}-clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling,-bugprone-reserved-identifier,-bugprone-easily-swappable-parameters,-bugprone-unchecked-string-to-number-conversion,-bugprone-signed-bitwise,-bugprone-command-processor,-bugprone-random-generator-seed,-portability-no-assembler,-readability-magic-numbers,-readability-identifier-length,-readability-braces-around-statements,-readability-inconsistent-ifelse-braces,-readability-isolate-declaration,-readability-function-cognitive-complexity,-readability-redundant-declaration,-readability-trailing-comma,-readability-else-after-return,-readability-redundant-nested-if,-readability-redundant-parentheses,-readability-redundant-casting,-readability-implicit-bool-conversion,-readability-avoid-nested-conditional-operator,-readability-non-const-parameter,-modernize-macro-to-enum,-modernize-avoid-c-style-cast"

printf_step "${HAMMER} Building Project (Silent Build) via bear for clang-tidy..."
make -s framework \
    DIR_BUILD="${X3D_BUILD:-$ROOT_REPO/build}" \
    BIN_DIR="${X3D_BIN:-$ROOT_REPO/bin}" \
    > "$JOURNAL_AUDIT/build.log" 2>&1 ||
    journal_write -audit "Build" "$JOURNAL_AUDIT/build.log" "$?"
mkdir -p "${X3D_BUILD:-$ROOT_REPO/build}"
bear --output "${X3D_BUILD:-$ROOT_REPO/build}/compile_commands.json" -- \
    make -s -B build SKIP_FRAMEWORK=1 \
    DIR_BUILD="${X3D_BUILD:-$ROOT_REPO/build}" \
    BIN_DIR="${X3D_BIN:-$ROOT_REPO/bin}" \
    >> "$JOURNAL_AUDIT/build.log" 2>&1 || {
        _build_rc=$?
        journal_write -audit "Build" "$JOURNAL_AUDIT/build.log" "$_build_rc"
        exit "$_build_rc"
    }

printf_step "${GEAR} Running clang-tidy (Advanced Audit)..."
# shellcheck disable=SC2086
clang-tidy -p "${X3D_BUILD:-$ROOT_REPO/build}" \
    -checks="${CLANG_TIDY_CHECKS:-clang-diagnostic-*,clang-analyzer-*}" \
    $LINT_TARGETS_C > "$JOURNAL_AUDIT/clang-tidy.txt" 2>&1 || {
        _clang_rc=$?
        journal_write -audit "clang-tidy" \
            "$JOURNAL_AUDIT/clang-tidy.txt" "$_clang_rc"
        exit "$_clang_rc"
    }

lint_report "clang-tidy" "$JOURNAL_AUDIT/clang-tidy.txt"
exit 0
