#!/bin/sh
# Build test/neon_qemu/*.c with zerocc --target aarch64 at -O0..-O3 and run them
# under qemu-user (qemu-aarch64 or qemu-aarch64-static). Each program is
# self-checking and prints "... all ok". Skips cleanly if qemu is missing.
ZC=${ZC:-build/bin/zerocc}
Q=$(command -v qemu-aarch64 || command -v qemu-aarch64-static)
if [ -z "$Q" ]; then echo "neon_qemu: SKIP (no qemu-aarch64)"; exit 0; fi
fail=0; n=0
for f in test/neon_qemu/*.c; do
  for O in 0 1 2 3; do
    out=/tmp/neon_qemu_$$.bin
    if ! $ZC -O$O --target aarch64 "$f" -o $out >/tmp/neon_qemu_$$.log 2>&1; then
      echo "FAIL (build) $f -O$O"; head -5 /tmp/neon_qemu_$$.log; fail=1; continue; fi
    res=$($Q $out 2>&1); rc=$?
    n=$((n+1))
    case "$res" in *"all ok"*) [ $rc -eq 0 ] || { echo "FAIL (rc=$rc) $f -O$O"; fail=1; } ;;
      *) echo "FAIL $f -O$O"; echo "$res" | head -5; fail=1 ;; esac
  done
done
rm -f /tmp/neon_qemu_$$.bin /tmp/neon_qemu_$$.log
[ $fail -eq 0 ] && echo "neon_qemu: $n runs ok"
exit $fail
