#!/bin/sh
# Sprint 974: split-TU _Complex ABI differential vs cross GCC.
# AArch64 (AAPCS64 HFA lanes) and RISC-V64 (psABI GP-stream variadic,
# by-reference/sret long double) caller/callee pairings, raw and text
# emitters, -O0/-O2. Every cell must print "0 0 0 0" and exit 0.
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
repo=$(CDPATH= cd -- "$here/../../.." && pwd)
zc=${ZEROCC:-$repo/build/bin/zerocc}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
ulimit -c 0
bad=0
n=0
for tgt in aarch64 riscv64; do
    case $tgt in
        aarch64) cc=${AARCH64_GCC:-aarch64-linux-gnu-gcc}; qemu=${AARCH64_QEMU:-qemu-aarch64-static} ;;
        riscv64) cc=${RISCV64_GCC:-riscv64-linux-gnu-gcc}; qemu=${RISCV64_QEMU:-qemu-riscv64-static} ;;
    esac
    for opt in 0 2; do
        for tu in main caller callee; do
            src=$here/$tu.c
            "$cc" -fno-stack-protector -O"$opt" -c "$src" -o "$tmp/${tu}_gcc.o"
            ZC_RAW_AOT=1 "$zc" --target "$tgt" -O"$opt" -c "$src" -o "$tmp/${tu}_raw.o"
            ZC_RAW_AOT=0 "$zc" --target "$tgt" -O"$opt" -S "$src" -o "$tmp/$tu.s"
            "$cc" -c "$tmp/$tu.s" -o "$tmp/${tu}_text.o"
        done
        for pair in gcc:gcc gcc:raw raw:gcc raw:raw gcc:text text:gcc text:text; do
            caller=${pair%:*}; callee=${pair#*:}
            "$cc" -static "$tmp/main_gcc.o" "$tmp/caller_$caller.o" "$tmp/callee_$callee.o" \
                -lm -lgcc -o "$tmp/check"
            rc=0
            out=$(timeout 5 "$qemu" "$tmp/check") || rc=$?
            printf '%s O%s caller/callee=%s rc=%s out=%s\n' "$tgt" "$opt" "$pair" "$rc" "$out"
            n=$((n + 1))
            if [ "$rc" -ne 0 ] || [ "$out" != "0 0 0 0" ]; then bad=$((bad + 1)); fi
        done
    done
done
printf '%s cells, %s failures\n' "$n" "$bad"
[ "$bad" -eq 0 ]
