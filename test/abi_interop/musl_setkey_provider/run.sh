#!/bin/sh
set -eu

# Both header routes link with the existing static musl provider.
root=$(CDPATH='' cd -- "$(dirname -- "$0")/../../.." && pwd)
isa=${1:?usage: run.sh ISA packaged-musl-sysroot}
case "$isa" in
    x86-64) arch=x86_64 ;;
    aarch32) arch=arm ;;
    aarch64|riscv32|riscv64) arch=$isa ;;
    *) echo "unsupported target: $isa" >&2; exit 2 ;;
esac
sysroot=$(CDPATH='' cd -- "${2:?packaged musl sysroot required}" && pwd)
zerocc=${ZEROCC:-$root/build/bin/zerocc}
qemu=${QEMU:-qemu-$arch-static}
src=$root/test/abi_interop/musl_setkey_provider/known_answer.c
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
    for profile in XOPEN GNU BSD; do
        case "$profile" in
            XOPEN) feature=-D_XOPEN_SOURCE=700 ;;
            GNU) feature=-D_GNU_SOURCE=1 ;;
            BSD) feature=-D_BSD_SOURCE=1 ;;
        esac
        for route in virtual configured; do
            set --
            if [ "$route" = configured ]; then set -- "--sysroot=$sysroot"; fi
            PATH="$work/empty" "$zerocc" --target "$isa" "$@" -std=c11 "$feature" -O"$opt" \
                -MD -MF "$work/probe.d" -c "$src" -o "$work/probe.o"
            if [ "$route" = configured ]; then
                grep -qF "$sysroot/include/stdlib.h" "$work/probe.d"
            elif grep -qF '/stdlib.h' "$work/probe.d"; then
                echo "expected virtual stdlib.h" >&2
                exit 1
            fi
            PATH="$work/empty" "$zerocc" --target "$isa" --sysroot="$sysroot" --zerocc-link \
                "$work/probe.o" -o "$work/probe.elf"
            timeout 10s "$qemu" "$work/probe.elf"
            printf '%s %s %s O%s PASS\n' "$isa" "$route" "$profile" "$opt"
        done
    done
done
