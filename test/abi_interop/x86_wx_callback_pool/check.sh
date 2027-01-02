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

check_wx() {
    elf=$1
    require_stack=$2
    readelf -W -l -d "$elf" | awk -v req="$require_stack" '
        $1 == "GNU_STACK" { seen = 1; if ($7 != "RW") bad = 1 }
        $1 == "LOAD" && /RWE/ { bad = 1 }
        /TEXTREL/ { bad = 1 }
        END { exit (req && !seen) || bad }
    '
}

run_and_exhaust() {
    exe=$1
    label=$2
    timeout 5 "$exe"
    status=0
    timeout 5 "$exe" exhaust >"$tmp/exhaust.log" 2>&1 || status=$?
    if [ "$status" -ne 132 ]; then
        cat "$tmp/exhaust.log"
        printf '%s: expected SIGILL (132) on ninth live binding, got %s\n' "$label" "$status" >&2
        exit 1
    fi
}

for opt do
    "$cc" -pthread -O"$opt" -c "$here/gcc_caller.c" -o "$tmp/gcc.o"
    "$cc" -fPIE -pthread -O"$opt" -c "$here/gcc_caller.c" -o "$tmp/gcc_pie.o"
    "$zc" --target x86-64 -O"$opt" -c "$here/pool.c" -o "$tmp/raw.o"
    "$zc" --target x86-64 -O"$opt" -S "$here/pool.c" -o "$tmp/text.s"
    "$cc" -c "$tmp/text.s" -o "$tmp/text.o"
    "$zc" --target x86-64 -fPIE -O"$opt" -c "$here/pool.c" -o "$tmp/raw_pie.o"
    "$zc" --target x86-64 -fPIE -O"$opt" -S "$here/pool.c" -o "$tmp/text_pie.s"
    "$cc" -c "$tmp/text_pie.s" -o "$tmp/text_pie.o"

    for variant in raw text; do
        # 1. Static ELF + GCC caller
        "$cc" -static -pthread "$tmp/$variant.o" "$tmp/gcc.o" -o "$tmp/check"
        check_wx "$tmp/check" 1
        run_and_exhaust "$tmp/check" "O$opt $variant static"

        # 2. PIE (-fPIE -pie) + GCC caller
        "$cc" -pie -pthread "$tmp/${variant}_pie.o" "$tmp/gcc_pie.o" -o "$tmp/check_pie"
        check_wx "$tmp/check_pie" 1
        run_and_exhaust "$tmp/check_pie" "O$opt $variant pie"
        printf 'O%s %s passes static + PIE lifetime, GCC interop, capacity and W^X checks\n' "$opt" "$variant"
    done

    # 3. Edge cases (multi-body, nested-in-nested, owner return types, stack+FP+sret cb, 8-thread saturation)
    "$zc" --target x86-64 -O"$opt" -c "$here/edge.c" -o "$tmp/edge_raw.o"
    "$zc" --target x86-64 -O"$opt" -S "$here/edge.c" -o "$tmp/edge_text.s"
    "$cc" -c "$tmp/edge_text.s" -o "$tmp/edge_text.o"
    "$zc" --target x86-64 -fPIE -O"$opt" -c "$here/edge.c" -o "$tmp/edge_raw_pie.o"
    "$zc" --target x86-64 -fPIE -O"$opt" -S "$here/edge.c" -o "$tmp/edge_text_pie.s"
    "$cc" -c "$tmp/edge_text_pie.s" -o "$tmp/edge_text_pie.o"
    for variant in raw text; do
        "$cc" -static -pthread "$tmp/edge_${variant}.o" -o "$tmp/edge_static"
        check_wx "$tmp/edge_static" 1
        run_and_exhaust "$tmp/edge_static" "O$opt $variant edge-static"

        "$cc" -pie -pthread "$tmp/edge_${variant}_pie.o" -o "$tmp/edge_pie"
        check_wx "$tmp/edge_pie" 1
        run_and_exhaust "$tmp/edge_pie" "O$opt $variant edge-pie"
    done
    printf 'O%s edge battery (static + PIE, raw + text) passes\n' "$opt"

    # 4. Multi-TU + Shared-library (-fPIC -shared) with identical-name nested functions
    "$cc" -O"$opt" -c "$here/shlib_driver.c" -o "$tmp/shlib_drv.o"
    for variant in raw text; do
        if [ "$variant" = "raw" ]; then
            "$zc" --target x86-64 -fPIC -O"$opt" -c "$here/shlib_a.c" -o "$tmp/sa.o"
            "$zc" --target x86-64 -fPIC -O"$opt" -c "$here/shlib_b.c" -o "$tmp/sb.o"
        else
            "$zc" --target x86-64 -fPIC -O"$opt" -S "$here/shlib_a.c" -o "$tmp/sa.s"
            "$cc" -c "$tmp/sa.s" -o "$tmp/sa.o"
            "$zc" --target x86-64 -fPIC -O"$opt" -S "$here/shlib_b.c" -o "$tmp/sb.s"
            "$cc" -c "$tmp/sb.s" -o "$tmp/sb.o"
        fi
        "$cc" -shared "$tmp/sa.o" -o "$tmp/libsa.so"
        "$cc" -shared "$tmp/sb.o" -o "$tmp/libsb.so"
        check_wx "$tmp/libsa.so" 0
        check_wx "$tmp/libsb.so" 0
        "$cc" "$tmp/shlib_drv.o" "$tmp/libsa.so" "$tmp/libsb.so" -Wl,-rpath,"$tmp" -o "$tmp/shlib_check"
        run_and_exhaust "$tmp/shlib_check" "O$opt $variant shared"

        # Direct multi-TU link (verifies STB_LOCAL prevents multiple-definition errors)
        "$cc" -pie "$tmp/sa.o" "$tmp/sb.o" "$tmp/shlib_drv.o" -o "$tmp/multitu_check"
        check_wx "$tmp/multitu_check" 1
        run_and_exhaust "$tmp/multitu_check" "O$opt $variant multi-tu"
    done
    printf 'O%s multi-TU + shared-library (raw + text) passes\n' "$opt"

    # 5. Own-linker (--zerocc-link) single-TU smoke
    cat > "$tmp/solo_zl.c" << 'EOF'
typedef int (*Cb)(int);
static int call_cb(Cb f, int x) { return f(x); }
static int rec(int v, Cb outer, int d) {
    int c = v;
    int inner(int a) { c += a; return c; }
    Cb self = inner;
    if (self != &inner || self == outer) return 1000;
    if (d) {
        int r = rec(v + 1, self, d - 1);
        int exp = d == 1 ? v : v + 1;
        return r + (call_cb(self, 1) == exp ? 0 : 1000);
    }
    if (outer && call_cb(outer, -1) != v - 2) return 1001;
    return call_cb(self, 0);
}
int main(int argc, char **argv) {
    (void)argv;
    if (argc > 1) return rec(1, (Cb)0, 8);
    return rec(1, (Cb)0, 7) == 8 ? 0 : 1;
}
EOF
    "$zc" --target x86-64 --zerocc-link -O"$opt" "$tmp/solo_zl.c" -o "$tmp/solo_zl"
    check_wx "$tmp/solo_zl" 0
    run_and_exhaust "$tmp/solo_zl" "O$opt zerocc-link"
    printf 'O%s --zerocc-link passes\n' "$opt"
done

# 6. Direct zerocc -fPIC -shared link smoke
"$zc" --target x86-64 -fPIC -shared -O2 "$here/shlib_a.c" -o "$tmp/libzc_a.so"
"$zc" --target x86-64 -fPIC -shared -O2 "$here/shlib_b.c" -o "$tmp/libzc_b.so"
check_wx "$tmp/libzc_a.so" 0
check_wx "$tmp/libzc_b.so" 0
"$cc" -O2 -c "$here/shlib_driver.c" -o "$tmp/shlib_drv2.o"
"$cc" "$tmp/shlib_drv2.o" "$tmp/libzc_a.so" "$tmp/libzc_b.so" -Wl,-rpath,"$tmp" -o "$tmp/zc_shlib_check"
run_and_exhaust "$tmp/zc_shlib_check" "zerocc -shared"
printf 'zerocc -fPIC -shared passes\n'

check_rejected() {
    mode=$1; src=$2; pat=$3; shift 3
    if "$zc" --target x86-64 "$@" "$src" >"$tmp/$mode.log" 2>&1; then
        printf 'callback address was accepted in unsupported %s mode\n' "$mode" >&2
        exit 1
    fi
    grep -q "$pat" "$tmp/$mode.log"
    printf 'capturing callback correctly rejected in %s mode\n' "$mode"
}

check_rejected jit "$here/unsupported.c" 'W\^X callback prototype needs hosted SysV ELF AOT' --run
check_rejected lto "$here/unsupported.c" 'W\^X callback prototype needs hosted SysV ELF AOT' -flto -o "$tmp/unsupported-lto"
check_rejected pe "$here/unsupported.c" 'W\^X callback prototype needs hosted SysV ELF AOT' --pe -c -o "$tmp/unsupported-pe.o"
check_rejected macho "$here/unsupported.c" 'W\^X callback prototype needs hosted SysV ELF AOT' --macho -c -o "$tmp/unsupported-macho.o"
check_rejected msabi "$here/unsupported.c" 'W\^X callback prototype needs hosted SysV ELF AOT' -mabi=ms -c -o "$tmp/unsupported-msabi.o"
check_rejected baremetal "$here/unsupported.c" 'W\^X callback prototype needs hosted SysV ELF AOT' --baremetal -c -o "$tmp/unsupported-baremetal.o"
check_rejected setjmp "$here/unsupported_setjmp.c" 'W\^X callback prototype does not support setjmp' -c -o "$tmp/unsupported-setjmp.o"
check_rejected nonlocal_goto "$here/unsupported_goto.c" 'W\^X callback prototype needs hosted SysV ELF AOT' -c -o "$tmp/unsupported-goto.o"
