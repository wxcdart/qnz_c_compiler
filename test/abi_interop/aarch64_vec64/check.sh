#!/bin/sh
# Mixed GCC/ZeroCC Linux AArch64 caller/callee ABI check.
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
repo=$(CDPATH= cd -- "$here/../../.." && pwd)
zc=${ZEROCC:-$repo/build/bin/zerocc}
cc=${AARCH64_GCC:-aarch64-linux-gnu-gcc}
qemu=${AARCH64_QEMU:-qemu-aarch64-static}
src=$repo/test/isa_qemu/151_a64_fixed_vec64.c
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
ulimit -c 0
for opt in 0 1 2 3; do
    for side in CALLER PROVIDER; do
        "$cc" -O"$opt" -DA64_VEC64_"$side" -c "$src" -o "$tmp/$side.gcc.o"
        ZC_RAW_AOT=1 "$zc" --target aarch64 -O"$opt" -DA64_VEC64_"$side" -c "$src" -o "$tmp/$side.raw.o"
        "$zc" --target aarch64 -O"$opt" -DA64_VEC64_"$side" -S "$src" -o "$tmp/$side.s"
        "$cc" -c "$tmp/$side.s" -o "$tmp/$side.text.o"
    done
    for pair in gcc:gcc raw:gcc gcc:raw raw:raw text:gcc gcc:text text:text; do
        "$cc" -static -Wl,-z,noexecstack "$tmp/CALLER.${pair%:*}.o" "$tmp/PROVIDER.${pair#*:}.o" -o "$tmp/check"
        timeout 5 "$qemu" "$tmp/check"
        printf 'O%s %s passes\n' "$opt" "$pair"
    done
done
