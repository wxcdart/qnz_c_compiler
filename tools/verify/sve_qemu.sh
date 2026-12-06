#!/bin/sh
# Build test/sve_qemu/*.c and test/jit/sve_test.c with zerocc --target aarch64 at
# -O0..-O3 and run them under qemu-user with SVE vector lengths 128/256/512.
# Each file builds twice: default (fixed-width fallback) and -msve (hardware P-register
# path, Sprint 315). Self-checking: exit code 0. Verified with qemu 10.0.13; skips cleanly if absent.
ZC=${ZC:-build/bin/zerocc}
Q=$(command -v qemu-aarch64 || command -v qemu-aarch64-static)
if [ -z "$Q" ]; then echo "sve_qemu: SKIP (no qemu-aarch64)"; exit 0; fi
fail=0; n=0; out=/tmp/sve_qemu_$$.bin
for f in test/sve_qemu/*.c test/jit/sve_test.c; do
 for MS in "" "-msve -Wno-sve-fallback"; do
  for O in 0 1 2 3; do
    if ! $ZC -O$O --target aarch64 $MS "$f" -o $out >$out.log 2>&1; then
      echo "FAIL (build) $f -O$O $MS"; head -5 $out.log; fail=1; continue; fi
    for vl in 16 32 64; do
      res=$($Q -cpu max,sve-default-vector-length=$vl $out 2>&1); rc=$?
      n=$((n+1))
      if [ $rc -ne 0 ]; then echo "FAIL rc=$rc $f -O$O $MS VL=$((vl*8))"; echo "$res" | head -5; fail=1; fi
    done
  done
 done
done
# Cost model (Sprint 320): a loop of at most one 128-bit vector stays scalar under -msve, longer ones use WHILELT.
cm() { $ZC -O3 --target aarch64 -msve -Wno-sve-fallback -S "$1" -o $out.s 2>/dev/null; grep -c whilelt $out.s; }
printf 'int a[64],b[64],c[64];\nvoid f(void){for(int i=0;i<4;i++)c[i]=a[i]+b[i];}\nint main(void){f();return 0;}\n' > $out.short.c
printf 'int a[64],b[64],c[64];\nvoid f(void){for(int i=0;i<37;i++)c[i]=a[i]+b[i];}\nint main(void){f();return 0;}\n' > $out.long.c
if [ "$(cm $out.short.c)" != 0 ]; then echo "FAIL cost model: 4-element loop used whilelt"; fail=1; fi
if [ "$(cm $out.long.c)" = 0 ]; then echo "FAIL cost model: 37-element loop did not use whilelt"; fail=1; fi
rm -f $out $out.log $out.s $out.short.c $out.long.c
[ $fail -eq 0 ] && echo "sve_qemu: $n runs ok"
exit $fail
