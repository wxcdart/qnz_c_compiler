#!/bin/sh
set -eu

src=$(CDPATH='' cd "$(dirname "$0")" && pwd)
zc=${ZEROCC:-./build/bin/zerocc}
case ${1:-} in
    aarch32)
        target=aarch32; cc=${CROSS_CC:-arm-linux-gnueabihf-gcc}; qemu=${QEMU:-qemu-arm-static}
        ;;
    riscv32)
        target=riscv32; cc=${CROSS_CC:-riscv32-linux-gcc}; qemu=${QEMU:-qemu-riscv32-static}
        ;;
    *) echo "usage: $0 aarch32|riscv32" >&2; exit 2 ;;
esac
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

for opt in 0 1 2 3; do
    for unit in caller definitions; do
        "$cc" -O"$opt" -c "$src/$unit.c" -o "$work/$unit-gcc.o"
        "$zc" --target "$target" -O"$opt" -c "$src/$unit.c" -o "$work/$unit-raw.o"
        if [ "$target" = aarch32 ]; then
            "$zc" --target "$target" -O"$opt" -S "$src/$unit.c" -o "$work/$unit.s"
            "$cc" -c "$work/$unit.s" -o "$work/$unit-text.o"
        fi
    done
    "$cc" -static "$work/caller-gcc.o" "$work/definitions-gcc.o" -o "$work/control"
    "$qemu" "$work/control"
    if [ "$target" = aarch32 ]; then set -- raw text; else set -- raw; fi
    for mode do
        "$cc" -static "$work/caller-gcc.o" "$work/definitions-$mode.o" -o "$work/gcc-caller"
        "$qemu" "$work/gcc-caller"
        echo "PASS $target -O$opt $mode definitions"
        "$cc" -static "$work/caller-$mode.o" "$work/definitions-gcc.o" -o "$work/gcc-definitions"
        "$qemu" "$work/gcc-definitions"
        echo "PASS $target -O$opt $mode caller"
    done
done
