#!/bin/sh
set -eu

src=$(CDPATH='' cd "$(dirname "$0")" && pwd)
root=$(CDPATH='' cd "$src/../../../.." && pwd)
cc=${CROSS_CC:-arm-linux-gnueabihf-gcc}
qemu=${QEMU:-qemu-arm-static}
zc=${ZEROCC:-$root/build/bin/zerocc}
rt=${AARCH32_RT:-$root/build/lib/zero_rt_aarch32.a}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
status=0
expected='first=0 split=0 spill=0 fixed=0 real=0 padded=0 indirect=0'
for opt in 0 1 2 3; do
    "$cc" -O"$opt" -c "$src/main.c" -o "$work/main.o"
    for tu in caller callee; do
        "$cc" -O"$opt" -c "$src/$tu.c" -o "$work/$tu.gcc.o"
        ZC_RAW_AOT=1 "$zc" --target aarch32 -O"$opt" -c "$src/$tu.c" -o "$work/$tu.raw.o"
        ZC_RAW_AOT=0 "$zc" --target aarch32 -O"$opt" -S "$src/$tu.c" -o "$work/$tu.s"
        "$cc" -c "$work/$tu.s" -o "$work/$tu.text.o"
    done
    for pair in gcc/gcc gcc/raw raw/gcc gcc/text text/gcc raw/raw text/text; do
        c=${pair%/*}; d=${pair#*/}
        "$cc" -static "$work/main.o" "$work/caller.$c.o" "$work/callee.$d.o" "$rt" -o "$work/probe"
        rc=0
        out=$(timeout 15 "$qemu" "$work/probe") || rc=$?
        if [ "$rc" -eq 0 ] && [ "$out" = "$expected" ]; then
            printf 'PASS -O%s %s %s\n' "$opt" "$pair" "$out"
        else
            printf 'FAIL -O%s %s rc=%s %s\n' "$opt" "$pair" "$rc" "$out"
            status=1
        fi
    done
done
exit "$status"
