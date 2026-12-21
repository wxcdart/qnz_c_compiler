#!/bin/sh
set -eu

src=$(CDPATH='' cd "$(dirname "$0")" && pwd)
cc=${AARCH32_CC:-arm-linux-gnueabihf-gcc}
readelf=${AARCH32_READELF:-arm-linux-gnueabihf-readelf}
qemu=${AARCH32_QEMU:-qemu-arm-static}
zc=${ZEROCC:-./build/bin/zerocc}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

"$cc" -march=armv7ve -mfpu=vfpv3-d16 -mfloat-abi=hard -O2 -c "$src/caller.c" -o "$work/caller.o"
for opt in 0 1 2 3; do
    "$cc" -march=armv7ve -mfpu=vfpv3-d16 -mfloat-abi=hard -O"$opt" -c "$src/definitions.c" -o "$work/gcc.o"
    "$zc" --target aarch32 -O"$opt" -c "$src/definitions.c" -o "$work/raw.o"
    "$zc" --target aarch32 -O"$opt" -S "$src/definitions.c" -o "$work/text.s"
    "$cc" -march=armv7ve -mfpu=vfpv3-d16 -mfloat-abi=hard -c "$work/text.s" -o "$work/text.o"
    for mode in raw text; do
        test "$("$readelf" -Wr "$work/$mode.o" | grep -c 'R_ARM_ABS32')" -eq 2
        "$readelf" -Ws "$work/$mode.o" |
            awk '$4 == "FUNC" && $5 == "LOCAL" && $8 == "local_target" { found = 1 } END { exit !found }'
    done
    for mode in gcc raw text; do
        "$cc" -static "$work/caller.o" "$work/$mode.o" -o "$work/$mode"
        "$qemu" "$work/$mode"
        printf 'PASS -O%s %s\n' "$opt" "$mode"
    done
done
