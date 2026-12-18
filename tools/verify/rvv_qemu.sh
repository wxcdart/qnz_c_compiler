#!/bin/sh
# Build test/rvv_qemu/*.c with zerocc --target riscv64 at -O0..-O3, without
# -mrvv, with -mrvv, and with -mzvfhmin (Sprint 693 FP mixed-width converts),
# and run them under qemu-riscv64 with VLEN 128/256/512 (QEMU 8.2 has no zvfhmin CPU property; its V CPU executes the converts).
# The -mzvfhmin leg also runs the text twin (-S assembled by the cross gcc
# at -march=rv64gcv_zvfhmin) when that gcc is available. Negative checks:
# plain -mrvv / -march=rv64gcv and RV32 -mzvfhmin emit no vfwcvt/vfncvt.
# Self-checking: exit 0.
# Vector values live in 16-byte slots, so vsetvl caps VL at 128 bits worth of lanes.
ZC=${ZC:-build/bin/zerocc}
Q=$(command -v qemu-riscv64 || command -v qemu-riscv64-static)
if [ -z "$Q" ]; then echo "rvv_qemu: SKIP (no qemu-riscv64)"; exit 0; fi
fail=0; n=0; out=/tmp/rvv_qemu_$$.bin
for f in test/rvv_qemu/*.c; do
  for O in 0 1 2 3; do
    for FL in "" -mrvv -mzvfhmin "-mrvv -mzvfhmin"; do
      if ! $ZC -O$O $FL --target riscv64 "$f" -o $out >$out.log 2>&1; then
        echo "FAIL (build) $f -O$O $FL"; head -5 $out.log; fail=1; continue; fi
      for vlen in 128 256 512; do
        res=$(timeout 20 $Q -cpu rv64,v=true,vlen=$vlen $out 2>&1); rc=$?
        n=$((n+1))
        if [ $rc -ne 0 ]; then echo "FAIL rc=$rc $f -O$O $FL VLEN=$vlen"; echo "$res" | head -5; fail=1; fi
      done
    done
  done
done
# Sprint 693 text twin + negative/positive convert checks.
mix=test/rvv_qemu/rvv_autovec_mixed.c
for spec in "-mrvv:0" "-march=rv64gcv:0" "-march=rv64gc:0" "-mzvfhmin:1" "-mrvv -mzvfhmin:1" "-march=rv64gcv_zvfhmin:1" "-march=rv64gc_zvfhmin:1" "-march=rv64gcv+zvfhmin:1"; do
  fl=${spec%:*}; want=${spec#*:}
  if $ZC -O3 $fl --target riscv64 -S "$mix" -o $out.s >$out.log 2>&1; then
    if grep -q "vfwcvt\|vfncvt" $out.s; then got=1; else got=0; fi
    n=$((n+1))
    if [ "$got" != "$want" ]; then echo "FAIL convert check $fl want=$want got=$got"; fail=1; fi
  else echo "FAIL (build -S) $fl"; head -5 $out.log; fail=1; fi
done
if $ZC -O3 -mzvfhmin --target riscv32 -S "$mix" -o $out.s >$out.log 2>&1; then
  n=$((n+1))
  if grep -q "vfwcvt\|vfncvt" $out.s; then echo "FAIL convert check rv32 -mzvfhmin"; fail=1; fi
fi
if command -v riscv64-linux-gnu-gcc >/dev/null 2>&1; then
  for O in 2 3; do
    if $ZC -O$O -mrvv -mzvfhmin --target riscv64 -S "$mix" -o $out.s >$out.log 2>&1 && \
       riscv64-linux-gnu-gcc -march=rv64gcv_zvfhmin -mabi=lp64d -static -no-pie -w -o $out $out.s -lm >>$out.log 2>&1; then
      for vlen in 128 256 512; do
        res=$(timeout 20 $Q -cpu rv64,v=true,vlen=$vlen $out 2>&1); rc=$?
        n=$((n+1))
        if [ $rc -ne 0 ]; then echo "FAIL text rc=$rc -O$O VLEN=$vlen"; echo "$res" | head -5; fail=1; fi
      done
    else echo "FAIL (text build) -O$O"; head -5 $out.log; fail=1; fi
  done
fi
rm -f $out $out.log $out.s
[ $fail -eq 0 ] && echo "rvv_qemu: $n runs ok"
exit $fail
