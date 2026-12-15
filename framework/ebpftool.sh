#!/bin/sh
## Generates the necessary eBPF files for the X3D Toggle Project.
## `ebpftool.sh`
## Modular eBPF artifact generator for the X3D Toggle Project.
## Synchronized with the framework and error registry.

_l_dir_lib="$(cd "$(dirname "$0")" && pwd)"
. "$_l_dir_lib/framework.sh"

if [ "$X3D_EXEC" != "1" ]; then
    journal_write -37
fi

GEN_EBPF=0
for arg in "$@"; do
    case "$arg" in
        --verify|-verify) ;;
        --gen-ebpf) GEN_EBPF=1 ;;
        --update|-update) ;;
    esac
done

if [ "$GEN_EBPF" -eq 1 ]; then
    if ! command -v clang >/dev/null 2>&1; then
        journal_write -27 "clang is required to generate the embedded eBPF object"
    fi
    if ! command -v bpftool >/dev/null 2>&1; then
        journal_write -27 "bpftool is required to generate bpf.skel.h"
    fi
    if [ ! -r /sys/kernel/btf/vmlinux ]; then
        journal_write -27 "/sys/kernel/btf/vmlinux is unavailable"
    fi

    if ! mkdir -p "$X3D_BUILD"; then
        journal_write -27 "$X3D_BUILD"
    fi
    _ebpf_tmp=$(mktemp -d "$X3D_BUILD/.ebpf.XXXXXX") ||
        journal_write -27 "$X3D_BUILD temporary directory"
    cleanup_ebpf() {
        rm -f "$_ebpf_tmp/vmlinux.h" \
            "$_ebpf_tmp/bpf.o" \
            "$_ebpf_tmp/bpf.skel.h"
        rmdir "$_ebpf_tmp" 2>/dev/null || true
    }
    trap cleanup_ebpf EXIT INT TERM HUP

    printf_step "3,${HAMMER} Exporting kernel BTF: $X3D_BUILD/vmlinux.h"
    if ! bpftool btf dump file /sys/kernel/btf/vmlinux format c \
        > "$_ebpf_tmp/vmlinux.h"; then
        journal_write -32 "$X3D_BUILD/vmlinux.h"
    fi

    printf_step "3,${HAMMER} Compiling embedded eBPF object: $X3D_BUILD/bpf.o"
    if ! clang -g -O2 -target bpf -D__TARGET_ARCH_x86 \
        -I"$_ebpf_tmp" \
        -Wno-compare-distinct-pointer-types \
        -c "$X3D_TOGGLE/src/runtime/engine/bpf/bpf.c" \
        -o "$_ebpf_tmp/bpf.o"; then
        journal_write -27 "$X3D_BUILD/bpf.o"
    fi

    if [ ! -s "$_ebpf_tmp/bpf.o" ]; then
        journal_write -27 "$X3D_BUILD/bpf.o is empty"
    fi
    if ! bpftool btf dump file "$_ebpf_tmp/bpf.o" format raw \
        >/dev/null; then
        journal_write -27 "bpf.o does not contain usable BTF"
    fi

    printf_step "3,${HAMMER} Generating embedded skeleton: $X3D_BUILD/bpf.skel.h"
    if ! bpftool gen skeleton "$_ebpf_tmp/bpf.o" \
        > "$_ebpf_tmp/bpf.skel.h"; then
        journal_write -27 "$X3D_BUILD/bpf.skel.h"
    fi
    if [ ! -s "$_ebpf_tmp/bpf.skel.h" ] ||
       ! grep -q 'static inline struct bpf \*' "$_ebpf_tmp/bpf.skel.h" ||
       ! grep -q 'struct bpf_program \*handle_exec;' \
            "$_ebpf_tmp/bpf.skel.h" ||
       ! grep -q 'struct bpf_program \*handle_exit;' \
            "$_ebpf_tmp/bpf.skel.h" ||
       ! grep -q 'struct bpf_map \*events;' "$_ebpf_tmp/bpf.skel.h"; then
        journal_write -27 "$X3D_BUILD/bpf.skel.h is incomplete"
    fi

    mv -f "$_ebpf_tmp/vmlinux.h" "$X3D_BUILD/vmlinux.h"
    mv -f "$_ebpf_tmp/bpf.o" "$X3D_BUILD/bpf.o"
    mv -f "$_ebpf_tmp/bpf.skel.h" "$X3D_BUILD/bpf.skel.h"
    rm -f "$X3D_BUILD/bpf.h"
fi

## end of EBPFTOOL.SH
