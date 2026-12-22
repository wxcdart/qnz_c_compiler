#!/bin/sh
# Sprint 993: split-TU GCC<->ZeroCC interop for the 971 ll-count shift
# result on AArch32 and RISC-V32. ISA=aarch32|riscv32 (default aarch32).
# Matrix: O0-O3 x {gcc/gcc, gcc/raw, raw/gcc, gcc/text, text/gcc,
# raw/raw, text/text} for caller/callee; main always GCC.
set -eu

src=$(CDPATH='' cd "$(dirname "$0")" && pwd)
root=$(CDPATH='' cd "$src/../../../.." && pwd)
isa=${ISA:-aarch32}
case "$isa" in
    aarch32)
        cc=${CROSS_CC:-arm-linux-gnueabihf-gcc}
        qemu=${QEMU:-qemu-arm-static}
        ccflags=""
        ;;
    riscv32)
        cc=${CROSS_CC:-riscv64-linux-gnu-gcc}
        qemu=${QEMU:-qemu-riscv32-static}
        # ilp32d GCC side linked to soft musl crt with --no-warn-mismatch;
        # cases are integer-only, integer ABI identical (probe 971).
        ccflags="-march=rv32gc -mabi=ilp32d"
        ;;
    *) printf 'Unsupported ISA: %s\n' "$isa" >&2; exit 2 ;;
esac
zc=${ZEROCC:-$root/build/bin/zerocc}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
status=0
for opt in 0 1 2 3; do
    # shellcheck disable=SC2086
    "$cc" $ccflags -O"$opt" -c "$src/main.c" -o "$work/main.o"
    for tu in caller callee; do
        # shellcheck disable=SC2086
        "$cc" $ccflags -O"$opt" -c "$src/$tu.c" -o "$work/$tu.gcc.o"
        ZC_RAW_AOT=1 "$zc" --target "$isa" -O"$opt" -c "$src/$tu.c" \
            -o "$work/$tu.raw.o"
        ZC_RAW_AOT=0 "$zc" --target "$isa" -O"$opt" -S "$src/$tu.c" \
            -o "$work/$tu.s"
        # shellcheck disable=SC2086
        "$cc" $ccflags -c "$work/$tu.s" -o "$work/$tu.text.o"
    done
    for pair in gcc/gcc gcc/raw raw/gcc gcc/text text/gcc raw/raw text/text; do
        c=${pair%/*}; d=${pair#*/}
        if [ "$isa" = riscv32 ]; then
            musl=${ZC_RV32_MUSL:-$root/third_party/vendor/musl-cross/riscv32}
            # shellcheck disable=SC2086
            "$cc" $ccflags -static -no-pie -Wl,-m,elf32lriscv -Wl,--no-warn-mismatch -nostdlib \
                "$musl/lib/Scrt1.o" "$musl/lib/crti.o" \
                "$work/main.o" "$work/caller.$c.o" "$work/callee.$d.o" \
                "$musl/lib/libc.a" "$musl/lib/crtn.o" \
                -o "$work/probe"
        else
            "$cc" -static "$work/main.o" "$work/caller.$c.o" \
                "$work/callee.$d.o" -o "$work/probe"
        fi
        rc=0
        timeout 15 "$qemu" "$work/probe" || rc=$?
        if [ "$rc" -eq 0 ]; then
            printf 'PASS %s -O%s %s bits=15\n' "$isa" "$opt" "$pair"
        else
            printf 'FAIL %s -O%s %s rc=%s (want 0, bits=15)\n' \
                "$isa" "$opt" "$pair" "$rc"
            status=1
        fi
    done
done
exit "$status"
