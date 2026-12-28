#!/bin/sh
set -eu

test_dir=$(CDPATH='' cd "$(dirname "$0")/../../.." && pwd)
cc=${CROSS_CC:-arm-linux-gnueabihf-gcc}
qemu=${QEMU:-qemu-arm-static}
zc=${ZEROCC:-./build/bin/zerocc}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

for fixture in 155_a32_word_cas 156_a32_word_cas_forms 203_vla_thumb; do
    source=$test_dir/isa_qemu/$fixture.c
    for opt in 0 1 2 3; do
        "$cc" -mthumb -O"$opt" -static "$source" -o "$work/gcc"
        "$zc" --target aarch32 -mthumb -O"$opt" -S "$source" -o "$work/text.s"
        "$cc" -mthumb -static "$work/text.s" -o "$work/text"
        for mode in gcc text; do
            if "$qemu" "$work/$mode"; then
                printf 'PASS %s -O%s %s\n' "$fixture" "$opt" "$mode"
            else
                rc=$?
                printf 'FAIL %s -O%s %s: exit %s\n' "$fixture" "$opt" "$mode" "$rc" >&2
                exit "$rc"
            fi
        done
    done
done
