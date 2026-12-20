#!/bin/sh
# Run from any directory. The reference compiler must target hard-float AArch32.
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
repo=$(CDPATH= cd -- "$here/../../.." && pwd)
zc=${ZEROCC:-$repo/build/bin/zerocc}
cc=${AARCH32_GCC:-arm-linux-gnueabihf-gcc}
qemu=${AARCH32_QEMU:-qemu-arm-static}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
for opt in 0 1 2 3; do
    "$cc" -marm -mfpu=vfpv3-d16 -mfloat-abi=hard -O"$opt" -c "$here/caller.c" -o "$tmp/caller.o"
    "$cc" -marm -mfpu=vfpv3-d16 -mfloat-abi=hard -O"$opt" -c "$here/callee.c" -o "$tmp/gcc.o"
    "$zc" --target aarch32 -O"$opt" -c "$here/callee.c" -o "$tmp/raw.o"
    "$zc" --target aarch32 -O"$opt" -S "$here/callee.c" -o "$tmp/callee.s"
    "$cc" -marm -mfpu=vfpv3-d16 -mfloat-abi=hard -c "$tmp/callee.s" -o "$tmp/text.o"
    for variant in gcc raw text; do
        "$cc" -static -Wl,-z,noexecstack "$tmp/caller.o" "$tmp/$variant.o" -o "$tmp/check"
        timeout 5 "$qemu" "$tmp/check"
        printf 'O%s GCC/%s passes\n' "$opt" "$variant"
    done
done
