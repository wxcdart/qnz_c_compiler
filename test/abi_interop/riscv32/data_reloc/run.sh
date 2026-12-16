#!/bin/sh
set -eu

src=$(CDPATH='' cd "$(dirname "$0")" && pwd)
cc=${CROSS_CC:-riscv32-linux-gcc}
readelf=${CROSS_READELF:-readelf}
qemu=${QEMU:-qemu-riscv32-static}
zc=${ZEROCC:-./build/bin/zerocc}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

"$cc" -O2 -c "$src/caller.c" -o "$work/caller.o"
for opt in 0 1 2 3; do
    "$cc" -O"$opt" -c "$src/definitions.c" -o "$work/gcc.o"
    "$zc" --target riscv32 -O"$opt" -c "$src/definitions.c" -o "$work/raw.o"
    "$zc" --target riscv32 -O"$opt" -S "$src/definitions.c" -o "$work/text.s"
    "$cc" -c "$work/text.s" -o "$work/text.o"
    for mode in raw text; do
        "$readelf" -Wr "$work/$mode.o" > "$work/$mode.relocs"
        if [ "$(grep -c ' R_RISCV_32 ' "$work/$mode.relocs")" -ne 4 ] ||
           grep -q ' R_RISCV_64 ' "$work/$mode.relocs"; then
            printf 'FAIL -O%s %s: expected four R_RISCV_32 relocations\n' "$opt" "$mode" >&2
            cat "$work/$mode.relocs" >&2
            exit 1
        fi
    done
    for mode in gcc raw text; do
        "$cc" -static "$work/caller.o" "$work/$mode.o" -o "$work/$mode"
        "$qemu" "$work/$mode"
        printf 'PASS -O%s %s\n' "$opt" "$mode"
    done
done

"$zc" --target riscv32 -O0 -S "$src/label_difference.c" -o "$work/label_difference.s"
test "$(grep -Ec '^[[:space:]]*\.long[[:space:]].* - ' "$work/label_difference.s")" -eq 2
test "$(grep -Ec '^[[:space:]]*\.quad[[:space:]].* - ' "$work/label_difference.s")" -eq 2
"$cc" -c "$work/label_difference.s" -o "$work/label_difference.o"
printf 'PASS label-difference widths\n'
