#!/bin/sh
# Check RV64 native va_list forwarding and direct consumption against GCC.
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
repo=$(CDPATH= cd -- "$here/../../.." && pwd)
zc=${ZEROCC:-$repo/build/bin/zerocc}
cc=${RISCV64_GCC:-riscv64-linux-gnu-gcc}
qemu=${RISCV64_QEMU:-qemu-riscv64-static}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
ulimit -c 0
[ "$#" -gt 0 ] || set -- 0 1 2 3
n=0
bad=0

compile() {
    emitter=$1
    object=$2
    source=$3
    shift 3
    case $emitter in
        gcc) "$cc" "$@" -c "$source" -o "$object" ;;
        raw) "$zc" --target riscv64 "$@" -c "$source" -o "$object" ;;
        text)
            "$zc" --target riscv64 "$@" -S "$source" -o "$object.s"
            "$cc" -march=rv64gc -mabi=lp64d -c "$object.s" -o "$object" ;;
    esac
}

check() {
    label=$1
    shift
    "$cc" -static "$@" -o "$tmp/check"
    rc=0
    timeout 8 "$qemu" "$tmp/check" || rc=$?
    printf '%s rc=%s\n' "$label" "$rc"
    n=$((n + 1))
    [ "$rc" -eq 0 ] || bad=$((bad + 1))
}

for opt do
    for callee in gcc raw text; do
        compile "$callee" "$tmp/callee.$callee.o" "$here/callee.c" -O"$opt"
    done
    for part in 0 1 2 3 4 5 6 7 8; do
        for caller in gcc raw text; do
            stem=O$opt/part$part/$caller
            compile "$caller" "$tmp/direct.o" "$here/caller.c" -O"$opt" -DPART="$part"
            check "$stem/direct" "$tmp/direct.o"
            compile "$caller" "$tmp/forward.o" "$here/caller.c" -O"$opt" -DPART="$part" -DFORWARD
            for callee in gcc raw text; do
                check "$stem/$callee" "$tmp/forward.o" "$tmp/callee.$callee.o"
            done
        done
    done
done
printf '%s cells, %s failures\n' "$n" "$bad"
[ "$bad" -eq 0 ]
