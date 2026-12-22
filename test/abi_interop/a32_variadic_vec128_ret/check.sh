#!/bin/sh
# AArch32 true-variadic vector result, by-call direction with GCC controls.
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
repo=$(CDPATH= cd -- "$here/../../.." && pwd)
zc=${ZEROCC:-$repo/build/bin/zerocc}
cc=${AARCH32_GCC:-arm-linux-gnueabihf-gcc}
qemu=${AARCH32_QEMU:-qemu-arm-static}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
ulimit -c 0
failed=0
for opt in 0 1 2 3; do
    for side in CALLER PROVIDER; do
        "$cc" -O"$opt" -D"$side" -c "$here/cases.c" -o "$tmp/$side.gcc.o"
        ZC_RAW_AOT=1 "$zc" --target aarch32 -O"$opt" -D"$side" -c "$here/cases.c" -o "$tmp/$side.raw.o"
        "$zc" --target aarch32 -O"$opt" -D"$side" -S "$here/cases.c" -o "$tmp/$side.s"
        "$cc" -c "$tmp/$side.s" -o "$tmp/$side.text.o"
    done
    for pair in gcc:gcc gcc:raw raw:gcc gcc:text text:gcc raw:raw text:text; do
        "$cc" -static -Wl,-z,noexecstack "$tmp/CALLER.${pair%:*}.o" "$tmp/PROVIDER.${pair#*:}.o" -o "$tmp/check"
        for case_id in f i v j s; do
            rc=0
            timeout 5 "$qemu" "$tmp/check" "$case_id" || rc=$?
            printf 'O%s %s %s rc=%s\n' "$opt" "$pair" "$case_id" "$rc"
            if [ "$rc" -ne 0 ]; then failed=1; fi
        done
    done
done
exit "$failed"
