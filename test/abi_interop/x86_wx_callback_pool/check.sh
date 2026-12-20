#!/bin/sh
# Linux x86-64 SysV only. Trust no runtime test until the linked ELF
# declares a non-executable stack and no segment is writable/executable.
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
repo=$(CDPATH= cd -- "$here/../../.." && pwd)
zc=${ZEROCC:-$repo/build/bin/zerocc}
cc=${X86_64_GCC:-gcc}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
ulimit -c 0
export ZC_X86_TRAMP_POOL=1
[ "$#" -gt 0 ] || set -- 0 1 2 3
for opt do
    "$cc" -pthread -O"$opt" -c "$here/gcc_caller.c" -o "$tmp/gcc.o"
    "$zc" --target x86-64 -O"$opt" -c "$here/pool.c" -o "$tmp/raw.o"
    "$zc" --target x86-64 -O"$opt" -S "$here/pool.c" -o "$tmp/text.s"
    "$cc" -c "$tmp/text.s" -o "$tmp/text.o"
    for variant in raw text; do
        # No -z noexecstack override: verify what the objects request.
        "$cc" -static -pthread "$tmp/$variant.o" "$tmp/gcc.o" -o "$tmp/check"
        readelf -W -l "$tmp/check" | awk '
            $1 == "GNU_STACK" { seen = 1; if ($7 != "RW") bad = 1 }
            $1 == "LOAD" && /RWE/ { bad = 1 }
            END { exit !seen || bad }
        '
        timeout 5 "$tmp/check"
        status=0
        timeout 5 "$tmp/check" exhaust >"$tmp/exhaust.log" 2>&1 || status=$?
        if [ "$status" -ne 132 ]; then
            cat "$tmp/exhaust.log"
            printf 'O%s %s: expected SIGILL on ninth live binding, got %s\n' "$opt" "$variant" "$status" >&2
            exit 1
        fi
        printf 'O%s %s passes lifetime, GCC interop, capacity and W^X checks\n' "$opt" "$variant"
    done
done

check_rejected() {
    mode=$1; shift
    if "$zc" --target x86-64 "$@" "$here/unsupported.c" >"$tmp/$mode.log" 2>&1; then
        printf 'callback address was accepted in unsupported %s mode\n' "$mode" >&2
        exit 1
    fi
    grep -q 'W\^X callback prototype needs hosted SysV ELF AOT' "$tmp/$mode.log"
    printf 'capturing callback correctly rejected in %s mode\n' "$mode"
}

check_rejected jit --run
check_rejected lto -flto -o "$tmp/unsupported-lto"
check_rejected pe --pe -c -o "$tmp/unsupported-pe.o"
check_rejected macho --macho -c -o "$tmp/unsupported-macho.o"
check_rejected shared -shared -o "$tmp/unsupported.so"
check_rejected msabi -mabi=ms -c -o "$tmp/unsupported-msabi.o"
check_rejected baremetal --baremetal -c -o "$tmp/unsupported-baremetal.o"
