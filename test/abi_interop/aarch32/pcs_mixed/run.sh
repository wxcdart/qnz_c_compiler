#!/bin/sh
# Split-TU pcs("aapcs")/pcs("aapcs-vfp") check in both directions:
# GCC with ZeroCC raw and text, -O0..-O3.  A zerocc-only link cannot
# catch this bug class (both sides agree on the wrong placement).
set -eu

src=$(CDPATH='' cd "$(dirname "$0")" && pwd)
root=$(CDPATH='' cd "$src/../../../.." && pwd)
cc=${CROSS_CC:-arm-linux-gnueabihf-gcc}
qemu=${QEMU:-qemu-arm-static}
zc=${ZEROCC:-$root/build/bin/zerocc}
rt=${ZERO_RT_AARCH32:-$root/build/lib/zero_rt_aarch32.a}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

for opt in 0 1 2 3; do
    for tu in caller callee; do
        "$cc" -mfp16-format=ieee -O"$opt" -c "$src/$tu.c" -o "$work/$tu.gcc.o"
        "$zc" --target aarch32 -O"$opt" -c "$src/$tu.c" -o "$work/$tu.raw.o"
        "$zc" --target aarch32 -O"$opt" -S "$src/$tu.c" -o "$work/$tu.s"
        "$cc" -c "$work/$tu.s" -o "$work/$tu.text.o"
    done
    for pair in gcc:raw raw:gcc gcc:text text:gcc raw:raw; do
        "$cc" -static -Wl,--allow-multiple-definition \
            "$work/caller.${pair%:*}.o" "$work/callee.${pair#*:}.o" \
            "$rt" -o "$work/t"
        if "$qemu" "$work/t" > "$work/out"; then
            printf 'PASS -O%s %s %s\n' "$opt" "$pair" "$(cat "$work/out")"
        else
            rc=$?
            printf 'FAIL -O%s %s: rc %s %s\n' "$opt" "$pair" "$rc" "$(cat "$work/out")" >&2
            exit "$rc"
        fi
    done
done
