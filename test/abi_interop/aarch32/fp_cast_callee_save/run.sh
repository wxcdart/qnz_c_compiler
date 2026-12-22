#!/bin/sh
# GCC caller with pinned r4-r6, independent GCC control and ZeroCC providers.
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
repo=$(CDPATH= cd -- "$here/../../../.." && pwd)
zc=${ZEROCC:-$repo/build/bin/zerocc}
cc=${A32_CC:-arm-linux-gnueabihf-gcc}
qemu=${AARCH32_QEMU:-qemu-arm-static}
flags='-march=armv7ve -mfpu=vfpv3-d16 -mfloat-abi=hard'
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
ulimit -c 0
[ "$#" -gt 0 ] || set -- 0 1 2 3
bad=0
for opt do
    "$cc" $flags -O"$opt" -c "$here/cases.c" -o "$tmp/caller.o"
    "$cc" $flags -O"$opt" -DPROVIDER -c "$here/cases.c" -o "$tmp/gcc.o"
    ZC_RAW_AOT=1 "$zc" --target aarch32 -O"$opt" -DPROVIDER -c "$here/cases.c" -o "$tmp/raw.o"
    ZC_RAW_AOT=0 "$zc" --target aarch32 -O"$opt" -DPROVIDER -S "$here/cases.c" -o "$tmp/text.s"
    "$cc" $flags -c "$tmp/text.s" -o "$tmp/text.o"
    for provider in gcc raw text; do
        "$cc" $flags -static -Wl,-z,noexecstack "$tmp/caller.o" "$tmp/$provider.o" -o "$tmp/check"
        rc=0
        timeout 5 "$qemu" "$tmp/check" || rc=$?
        printf 'AArch32 O%s GCC/%s rc=%s\n' "$opt" "$provider" "$rc"
        [ "$rc" -eq 0 ] || bad=1
    done
done
exit "$bad"
