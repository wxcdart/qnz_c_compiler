#!/bin/sh
# Check native AArch64 va_list as a value crossing a translation-unit boundary.
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
repo=$(CDPATH= cd -- "$here/../../.." && pwd)
zc=${ZEROCC:-$repo/build/bin/zerocc}
cc=${AARCH64_GCC:-aarch64-linux-gnu-gcc}
qemu=${AARCH64_QEMU:-qemu-aarch64-static}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
ulimit -c 0
[ "$#" -gt 0 ] || set -- 0 1 2 3
n=0
bad=0
for opt do
    for part in owner consume; do
        src=$here/$part.c
        "$cc" -O"$opt" -c "$src" -o "$tmp/$part.gcc.o"
        "$zc" --target aarch64 -O"$opt" -c "$src" -o "$tmp/$part.raw.o"
        "$zc" --target aarch64 -O"$opt" -S "$src" -o "$tmp/$part.text.s"
        "$cc" -c "$tmp/$part.text.s" -o "$tmp/$part.text.o"
    done
    for owner in gcc raw text; do
        for consumer in gcc raw text; do
            "$cc" -static -Wl,-z,noexecstack "$tmp/owner.$owner.o" \
                "$tmp/consume.$consumer.o" -o "$tmp/check"
            rc=0
            timeout 5 "$qemu" "$tmp/check" || rc=$?
            printf 'O%s owner/consumer=%s/%s rc=%s\n' "$opt" "$owner" "$consumer" "$rc"
            n=$((n + 1))
            [ "$rc" -eq 0 ] || bad=$((bad + 1))
        done
    done
done
printf '%s cells, %s failures\n' "$n" "$bad"
[ "$bad" -eq 0 ]
