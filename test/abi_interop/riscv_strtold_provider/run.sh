#!/bin/sh
set -eu

# Compile through each header route, then link with the same musl provider.
root=$(CDPATH='' cd -- "$(dirname -- "$0")/../../.." && pwd)
case "${1:?usage: run.sh riscv32|riscv64 packaged-musl-sysroot}" in
    riscv32|riscv64) isa=$1 ;;
    *) echo "unsupported target: $1" >&2; exit 2 ;;
esac
sysroot=$(CDPATH='' cd -- "${2:?packaged musl sysroot required}" && pwd)
zerocc=${ZEROCC:-$root/build/bin/zerocc}
qemu=${QEMU:-qemu-$isa-static}
src=$root/test/abi_interop/riscv_strtold_provider/parse.c
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
ulimit -c 0
mkdir "$work/empty"
test -r "$sysroot/include/stdlib.h"
test -r "$sysroot/lib/libc.a"
test -r "$sysroot/lib/libzerort.a"
test ! -e "$sysroot/lib/libgcc.a"
unset ZC_SYSROOT

for opt in 0 1 2 3; do
    for route in virtual configured; do
        case "$route" in
            virtual) set -- ;;
            configured) set -- "--sysroot=$sysroot" ;;
        esac
        PATH="$work/empty" "$zerocc" --target "$isa" "$@" -std=c11 -O"$opt" \
            -MD -MF "$work/parse.d" -c "$src" -o "$work/parse.o"
        if [ "$route" = configured ]; then
            grep -qF "$sysroot/include/stdlib.h" "$work/parse.d"
        else
            ! grep -qF '/stdlib.h' "$work/parse.d" || exit 1
        fi
        PATH="$work/empty" "$zerocc" --target "$isa" --sysroot="$sysroot" --zerocc-link \
            "$work/parse.o" -o "$work/parse.elf"
        timeout 10s "$qemu" "$work/parse.elf"
        printf '%s %s O%s PASS\n' "$isa" "$route" "$opt"
    done
done
