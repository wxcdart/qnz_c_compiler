#!/bin/sh
# Split-TU Linux AArch64 ABI test. GCC assembles the ZeroCC text output
# and links the same static runtime for all seven caller/callee pairings.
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
src=$here/cases.c
bad=0
n=0
for opt do
    for part in CALLER CALLEE; do
        cases='1 2 3 4 5 6 7 8 9 10'
        [ "$part" = CALLER ] || cases=0
        for id in $cases; do
            p=$tmp/$part.$id
            "$cc" -O"$opt" -D"${part}_ONLY" -DONLY="$id" -c "$src" -o "$p.gcc.o"
            "$zc" --target aarch64 -O"$opt" -D"${part}_ONLY" -DONLY="$id" -c "$src" -o "$p.raw.o"
            "$zc" --target aarch64 -O"$opt" -D"${part}_ONLY" -DONLY="$id" -S "$src" -o "$p.text.s"
            "$cc" -c "$p.text.s" -o "$p.text.o"
        done
    done
    for id in 1 2 3 4 5 6 7 8 9 10; do
        for pair in gcc:gcc gcc:raw raw:gcc raw:raw gcc:text text:gcc text:text; do
            caller=${pair%:*}; callee=${pair#*:}
            "$cc" -static -Wl,-z,noexecstack "$tmp/CALLER.$id.$caller.o" "$tmp/CALLEE.0.$callee.o" -o "$tmp/check"
            rc=0
            timeout 5 "$qemu" "$tmp/check" || rc=$?
            printf 'O%s case=%s caller/callee=%s rc=%s\n' "$opt" "$id" "$pair" "$rc"
            n=$((n + 1))
            [ "$rc" -eq 0 ] || bad=$((bad + 1))
        done
    done
    # These are direct builtins, not variadic function pointers.
    builtin=$here/direct_float_builtins.c
    "$cc" -O"$opt" -c "$builtin" -o "$tmp/builtin.gcc.o"
    "$zc" --target aarch64 -O"$opt" -c "$builtin" -o "$tmp/builtin.raw.o"
    "$zc" --target aarch64 -O"$opt" -S "$builtin" -o "$tmp/builtin.text.s"
    "$cc" -c "$tmp/builtin.text.s" -o "$tmp/builtin.text.o"
    for path in gcc raw text; do
        "$cc" -static "$tmp/builtin.$path.o" -lm -o "$tmp/check"
        rc=0
        timeout 5 "$qemu" "$tmp/check" || rc=$?
        printf 'O%s direct float builtins path=%s rc=%s\n' "$opt" "$path" "$rc"
        n=$((n + 1))
        [ "$rc" -eq 0 ] || bad=$((bad + 1))
    done
done
printf '%s cells, %s failures\n' "$n" "$bad"
[ "$bad" -eq 0 ]
