#!/bin/sh
# NEON intrinsic execution gate: test/neon_qemu/*.c built with zerocc
# --target aarch64 at -O0..-O3 and run under qemu-user (qemu-aarch64 or
# qemu-aarch64-static). Each program is self-checking and prints "... all ok".
#
# Link modes (--link=<mode>, default bundled):
#   bundled  Link through ZeroCC's own linker against the bundled aarch64
#            musl sysroot; musl's libc.a is the math provider (its libm.a is
#            an empty compatibility archive). The zerocc invocation runs
#            with an EMPTY PATH, so no cross GCC or GNU libm can be picked
#            up: a fallback to an external linker cannot resolve and fails
#            the build. Every build log must show the own-linker banner.
#   gnu      Interop check: link with the system cross GCC
#            (aarch64-linux-gnu-gcc) and its glibc libm, as Sprint 576 set
#            up. Kept separate from the default path.
#
# Skips cleanly when qemu or the selected link dependency is missing; set
# ZC_NEON_STRICT=1 to fail instead (CI).
ZC=${ZC:-build/bin/zerocc}
MODE=bundled
for arg in "$@"; do case "$arg" in
  --link=*) MODE=${arg#--link=};;
  *) echo "neon_qemu: unknown arg $arg" >&2; exit 2;;
esac; done
case "$MODE" in bundled|gnu) ;; *) echo "neon_qemu: bad --link=$MODE" >&2; exit 2;; esac

STRICT=${ZC_NEON_STRICT:-0}
Q=$(command -v qemu-aarch64 || command -v qemu-aarch64-static)
skip() { echo "neon_qemu: SKIP ($1)"; [ "$STRICT" = 1 ] && { echo "neon_qemu: FAIL (strict: $1)" >&2; exit 1; }; exit 0; }

[ -n "$Q" ] || skip "no qemu-aarch64"
[ -x "$ZC" ] || skip "zerocc binary $ZC missing"

WORK="$(mktemp -d "${TMPDIR:-/tmp}/neon_qemu.XXXXXX")" || exit 1
EMPTY_BIN="$WORK/empty-path"
mkdir "$EMPTY_BIN" || exit 1
trap 'rm -rf "$WORK"' EXIT

if [ "$MODE" = gnu ]; then
  command -v aarch64-linux-gnu-gcc >/dev/null 2>&1 || skip "no aarch64-linux-gnu-gcc"
else
  SR="$(dirname "$(readlink -f "$ZC")")/../sysroot/aarch64"
  [ -f "$SR/lib/libc.a" ] || skip "no bundled aarch64 sysroot ($SR)"
fi

fail=0; n=0
for f in test/neon_qemu/*.c; do
  [ -f "$f" ] || { echo "neon_qemu: no fixtures" >&2; exit 1; }
  for O in 0 1 2 3; do
    out="$WORK/neon_qemu.bin"
    log="$WORK/neon_qemu.log"
    if [ "$MODE" = gnu ]; then
      "$ZC" -v -O$O --target aarch64 "$f" -o "$out" >"$log" 2>&1
    else
      env -i PATH="$EMPTY_BIN" TMPDIR="${TMPDIR:-/tmp}" \
        "$ZC" -v -O$O --target aarch64 --bundled-sysroot "$f" -o "$out" >"$log" 2>&1
    fi
    if [ $? -ne 0 ]; then
      echo "FAIL (build) $f -O$O"; head -5 "$log"; fail=1; continue
    fi
    if [ "$MODE" = bundled ] && ! grep -q "Linking with ZeroCC's own linker" "$log"; then
      echo "FAIL (link path) $f -O$O: own-linker banner missing"; head -5 "$log"; fail=1; continue
    fi
    if [ "$MODE" = gnu ] && ! grep -q 'Linking with system linker' "$log"; then
      echo "FAIL (link path) $f -O$O: system-linker banner missing"; head -5 "$log"; fail=1; continue
    fi
    res=$("$Q" "$out" 2>&1); rc=$?
    n=$((n+1))
    case "$res" in *"all ok"*) [ $rc -eq 0 ] || { echo "FAIL (rc=$rc) $f -O$O"; fail=1; } ;;
      *) echo "FAIL $f -O$O"; echo "$res" | head -5; fail=1 ;; esac
  done
done
[ $fail -eq 0 ] && echo "neon_qemu ($MODE): $n runs ok"
exit $fail
