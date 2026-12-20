#!/bin/sh
# Reference: a GNU AArch64 compiler with a static sysroot.
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
repo=$(CDPATH= cd -- "$here/../../.." && pwd)
zc=${ZEROCC:-$repo/build/bin/zerocc}
cc=${AARCH64_GCC:-aarch64-linux-gnu-gcc}
qemu=${AARCH64_QEMU:-qemu-aarch64-static}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
for opt in 0 1 2 3; do
    for tu in caller callee; do
        "$cc" -O"$opt" -c "$here/$tu.c" -o "$tmp/gcc-$tu.o"
        "$zc" --target aarch64 -O"$opt" -c "$here/$tu.c" -o "$tmp/raw-$tu.o"
        "$zc" --target aarch64 -O"$opt" -S "$here/$tu.c" -o "$tmp/$tu.s"
        "$cc" -c "$tmp/$tu.s" -o "$tmp/text-$tu.o"
    done
    for pair in gcc:gcc gcc:raw raw:gcc raw:raw gcc:text text:gcc text:text; do
        "$cc" -static -Wl,-z,noexecstack "$tmp/${pair%:*}-caller.o" "$tmp/${pair#*:}-callee.o" -o "$tmp/check"
        timeout 5 "$qemu" "$tmp/check"
        printf 'O%s %s passes\n' "$opt" "$pair"
    done
done
