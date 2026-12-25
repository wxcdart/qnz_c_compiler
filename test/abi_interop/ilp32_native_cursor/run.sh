#!/bin/sh
# Mixed GCC / ZeroCC native va_list checks for one Linux ILP32 target.
set -eu
src=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
root=$(CDPATH='' cd -- "$src/../../.." && pwd)
isa=${1:?usage: run.sh aarch32|riscv32 musl-prefix}
sysroot=$(CDPATH='' cd -- "${2:?musl prefix required}" && pwd)
zc=${ZEROCC:-$root/build/bin/zerocc}
case "$isa" in
    aarch32)
        cc=${CROSS_CC:-arm-linux-gnueabihf-gcc}
        qemu=${QEMU:-qemu-arm-static}
        set -- -march=armv7ve -mfpu=vfpv3-d16 -mfloat-abi=hard
        ;;
    riscv32)
        cc=${CROSS_CC:-riscv64-linux-gnu-gcc}
        qemu=${QEMU:-qemu-riscv32-static}
        # The mixed objects use ilp32d, even when CI's musl is ilp32.
        # None of the libc calls in this fixture takes a named FP argument.
        set -- -march=rv32gc -mabi=ilp32d
        ;;
    *) echo "unsupported target: $isa" >&2; exit 2 ;;
esac
muslcc=${MUSL_CC:-musl-gcc-$isa}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
ulimit -c 0
ccinclude=$("$cc" -print-file-name=include)
for opt in 0 1 2 3; do
    for tu in main produce consume; do
        "$cc" "$@" -std=c11 -O"$opt" -nostdinc -isystem "$sysroot/include" -isystem "$ccinclude" \
            -c "$src/$tu.c" -o "$work/$tu.gcc.o"
        ZC_RAW_AOT=1 "$zc" --target "$isa" --sysroot="$sysroot" -std=c11 -O"$opt" \
            -c "$src/$tu.c" -o "$work/$tu.raw.o"
        "$zc" --target "$isa" --sysroot="$sysroot" -std=c11 -O"$opt" -S "$src/$tu.c" -o "$work/$tu.s"
        "$cc" "$@" -c "$work/$tu.s" -o "$work/$tu.text.o"
    done
    for mix in gcc/gcc/gcc gcc/raw/gcc raw/gcc/raw gcc/text/gcc text/gcc/text raw/raw/raw text/text/text; do
        main=${mix%%/*}
        rest=${mix#*/}; produce=${rest%/*}; consume=${rest#*/}
        obj_main=$work/main.$main.o
        obj_produce=$work/produce.$produce.o
        obj_consume=$work/consume.$consume.o
        if [ "$isa" = riscv32 ] && [ -f "$sysroot/lib/libgcc.a" ]; then
            # The CI wrapper takes C source only. Use its explicit soft-musl
            # startup/archive link, accepting the hard-float fixture objects.
            lib=$sysroot/lib
            "$cc" -march=rv32gc -mabi=ilp32 -static -no-pie -nostdlib \
                -Wl,-m,elf32lriscv,--no-warn-mismatch "$lib/Scrt1.o" "$lib/crti.o" \
                "$obj_main" "$obj_produce" "$obj_consume" "$lib/libc.a" \
                "$lib/libgcc.a" "$lib/crtn.o" -o "$work/probe"
        else
            "$muslcc" -static "$obj_main" "$obj_produce" "$obj_consume" -o "$work/probe"
        fi
        rc=0
        timeout 10s "$qemu" "$work/probe" || rc=$?
        if [ "$rc" -ne 0 ]; then
            printf 'FAIL %s O%s %s exit=%s\n' "$isa" "$opt" "$mix" "$rc" >&2
            exit 1
        fi
        printf 'PASS %s O%s %s\n' "$isa" "$opt" "$mix"
    done
done
