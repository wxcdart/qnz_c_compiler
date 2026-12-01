#!/bin/sh
# Hardware-execution check for test/jit/avx512_*.c on an AVX-512 Linux host.
# Compiles each test with zerocc (-c, real AVX-512 codegen via -mavx512*),
# links the ELF object with the host gcc and runs it. Skips when the CPU has
# no AVX-512F. Usage: tools/verify/avx512_hw_exec.sh [path/to/zerocc]
ZC=${1:-./build/bin/zerocc}
if ! grep -q avx512f /proc/cpuinfo 2>/dev/null; then
    echo "avx512_hw_exec: host has no AVX-512F, skipped"; exit 0
fi
T=$(mktemp -d "${TMPDIR:-/tmp}/avx512hw.XXXXXX") || exit 1
trap 'rm -rf "$T"' EXIT
fail=0
for src in test/jit/avx512_*.c; do
    n=$(basename "$src" .c)
    for O in -O0 -O2; do
        if ! "$ZC" -mavx512f -mavx512dq -mavx512bw -mavx512vl -mavx512cd -mavx512vnni -mavx512vpopcntdq -mavx512vbmi -mavx512vbmi2 -mavx512bf16 -mavx512fp16 $O -c "$src" -o "$T/$n.o" ||
           ! gcc -static "$T/$n.o" -o "$T/$n" -lm; then
            echo "FAIL build $n $O"; fail=1; continue
        fi
        if out=$("$T/$n" 2>&1); then echo "ok   $n $O"; else echo "FAIL run $n $O: $out"; fail=1; fi
    done
done
exit $fail
