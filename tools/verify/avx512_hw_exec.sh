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
    # Tests needing AVX512-FP16 cannot execute on a host without the flag:
    # compiled by zerocc (__ZEROCC__), their runtime cpu-supports guard is
    # compiled out, so the binary would SIGILL. Skip those, run the rest.
    if grep -q avx512fp16 "$src" && ! grep -qw -e avx512_fp16 -e avx512fp16 /proc/cpuinfo; then
        echo "skip $n (host has no AVX512-FP16)"; continue
    fi
    # Same for AVX512-BF16 (Cooper Lake, Sapphire Rapids, Zen 4 and later):
    # an AVX-512 host without it (Skylake-X, Ice Lake) would SIGILL.
    if grep -q avx512bf16 "$src" && ! grep -qw avx512_bf16 /proc/cpuinfo; then
        echo "skip $n (host has no AVX512-BF16)"; continue
    fi
    ifma_flag=
    if [ "$n" = avx512_ifma52_test ]; then
        if ! grep -qw avx512ifma /proc/cpuinfo; then
            echo "skip $n (host has no AVX512-IFMA)"; continue
        fi
        ifma_flag=-mavx512ifma
    fi
    for O in -O0 -O2; do
        if ! "$ZC" -mavx512f -mavx512dq -mavx512bw -mavx512vl -mavx512cd -mavx512vnni -mavx512vpopcntdq -mavx512vbmi -mavx512vbmi2 -mavx512bf16 -mavx512fp16 $ifma_flag $O -c "$src" -o "$T/$n.o" ||
           ! gcc -static "$T/$n.o" -o "$T/$n" -lm; then
            echo "FAIL build $n $O"; fail=1; continue
        fi
        if out=$("$T/$n" 2>&1); then echo "ok   $n $O"; else echo "FAIL run $n $O: $out"; fail=1; fi
    done
done
exit $fail
