#!/bin/sh
# Mixed GCC/ZeroCC Linux AArch32 hard-float caller/callee ABI check.
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
repo=$(CDPATH= cd -- "$here/../../.." && pwd)
zc=${ZEROCC:-$repo/build/bin/zerocc}
cc=${AARCH32_GCC:-arm-linux-gnueabihf-gcc}
qemu=${AARCH32_QEMU:-qemu-arm-static}
src=$repo/test/isa_qemu/150_a32_fixed_vec128_ret.c
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
ulimit -c 0
for opt in 0 1 2 3; do
    for side in CALLER PROVIDER; do
        "$cc" -O"$opt" -DA32_VECTOR_"$side" -c "$src" -o "$tmp/$side.gcc.o"
        ZC_RAW_AOT=1 "$zc" --target aarch32 -O"$opt" -DA32_VECTOR_"$side" -c "$src" -o "$tmp/$side.raw.o"
        "$zc" --target aarch32 -O"$opt" -DA32_VECTOR_"$side" -S "$src" -o "$tmp/$side.s"
        "$cc" -c "$tmp/$side.s" -o "$tmp/$side.text.o"
    done
    for pair in gcc:gcc raw:gcc gcc:raw raw:raw text:gcc gcc:text text:text; do
        "$cc" -static -Wl,-z,noexecstack "$tmp/CALLER.${pair%:*}.o" "$tmp/PROVIDER.${pair#*:}.o" -o "$tmp/check"
        timeout 5 "$qemu" "$tmp/check"
        printf 'O%s %s passes\n' "$opt" "$pair"
    done
done
