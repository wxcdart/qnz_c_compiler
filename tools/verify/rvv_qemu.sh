#!/bin/sh
# Build test/rvv_qemu/*.c with zerocc --target riscv64 at -O0..-O3, with and without
# -mrvv, and run them under qemu-riscv64 with VLEN 128/256/512. Self-checking: exit 0.
# Vector values live in 16-byte slots, so vsetvl caps VL at 128 bits worth of lanes.
ZC=${ZC:-build/bin/zerocc}
Q=$(command -v qemu-riscv64 || command -v qemu-riscv64-static)
if [ -z "$Q" ]; then echo "rvv_qemu: SKIP (no qemu-riscv64)"; exit 0; fi
fail=0; n=0; out=/tmp/rvv_qemu_$$.bin
for f in test/rvv_qemu/*.c; do
  for O in 0 1 2 3; do
    for FL in "" -mrvv; do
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
rm -f $out $out.log
[ $fail -eq 0 ] && echo "rvv_qemu: $n runs ok"
exit $fail
