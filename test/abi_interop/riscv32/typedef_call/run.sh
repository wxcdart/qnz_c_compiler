#!/bin/sh
set -eu

src=$(CDPATH='' cd "$(dirname "$0")" && pwd)
cc=${CROSS_CC:-riscv32-linux-gcc}
qemu=${QEMU:-qemu-riscv32-static}
zc=${ZEROCC:-./build/bin/zerocc}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

"$cc" -O2 -c "$src/callee.c" -o "$work/callee.o"
for opt in 0 1 2 3; do
    "$cc" -O"$opt" -c "$src/caller.c" -o "$work/gcc.o"
    ZC_RAW_AOT=1 "$zc" --target riscv32 -O"$opt" -c "$src/caller.c" -o "$work/raw.o"
    "$zc" --target riscv32 -O"$opt" -S "$src/caller.c" -o "$work/text.s"
    "$cc" -c "$work/text.s" -o "$work/text.o"
    for mode in gcc raw text; do
        "$cc" -static "$work/$mode.o" "$work/callee.o" -o "$work/callback"
        if "$qemu" "$work/callback"; then
            printf 'PASS -O%s %s\n' "$opt" "$mode"
        else
            rc=$?
            printf 'FAIL -O%s %s: callback check exit %s\n' "$opt" "$mode" "$rc" >&2
            exit "$rc"
        fi
    done
done
