#!/bin/sh
# Split-TU AAPCS-VFP check in both directions: GCC with ZeroCC raw and text.
set -eu

src=$(CDPATH='' cd "$(dirname "$0")" && pwd)
cc=${CROSS_CC:-arm-linux-gnueabihf-gcc}
qemu=${QEMU:-qemu-arm-static}
zc=${ZEROCC:-./build/bin/zerocc}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

for opt in 0 1 2 3; do
    for tu in caller provider; do
        "$cc" -O"$opt" -c "$src/$tu.c" -o "$work/$tu.gcc.o"
        "$zc" --target aarch32 -O"$opt" -c "$src/$tu.c" -o "$work/$tu.raw.o"
        "$zc" --target aarch32 -O"$opt" -S "$src/$tu.c" -o "$work/$tu.s"
        "$cc" -c "$work/$tu.s" -o "$work/$tu.text.o"
    done
    for pair in gcc:raw raw:gcc gcc:text text:gcc; do
        "$cc" -static "$work/caller.${pair%:*}.o" "$work/provider.${pair#*:}.o" -o "$work/t"
        if "$qemu" "$work/t"; then
            printf 'PASS -O%s %s\n' "$opt" "$pair"
        else
            rc=$?
            printf 'FAIL -O%s %s: case %s\n' "$opt" "$pair" "$rc" >&2
            exit "$rc"
        fi
    done
done
