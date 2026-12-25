#!/bin/sh
# build_sysroot.sh -- build one ISA's bundled sysroot (dev-plan task 7.3).
#
# Output (consumed by the driver as <exe_dir>/../sysroot/<arch>, see
# src/zero_cc/driver/driver_sysroot.h):
#   <out-root>/<arch>/include/      musl headers
#   <out-root>/<arch>/lib/          crt1.o crti.o crtn.o rcrt1.o Scrt1.o libc.a libm.a
#                                   libzerort.a   compiler-support subset of zero_rt
#                                   libgcc.a      (aarch32/riscv64 producer helper, if needed)
#   <out-root>/<arch>/MANIFEST.sha256   hashes of every file (reproducibility check)
#
# Sources are pinned: the vendored musl (third_party/vendor/musl) and the
# zero_rt archive of this very build.  Two ways to get the musl archives:
#   (default)        compile the vendored musl with --cc <gcc-like cross compiler>
#   --from-prefix D  reuse an already-installed musl prefix (the committed
#                    third_party/vendor/musl-cross/riscv32, or an extracted
#                    pinned Bootlin toolchain's sysroot/usr) - no compiler needed
#
# Reproducibility: archives are built with deterministic `ar` (D flag), the
# build runs in a fresh copy of the pinned source, SOURCE_DATE_EPOCH is fixed
# and -ffile-prefix-map strips the build directory.  Run twice and compare
# MANIFEST.sha256 (`make sysroot-repro`).
#
# Usage:
#   build_sysroot.sh --arch <x86_64|aarch64|aarch32|riscv64|riscv32> \
#       [--out-root DIR] [--cc "gcc-like cc + flags" --host <musl-triple>] \
#       [--from-prefix DIR] [--zero-rt-dir DIR]
set -eu

cd "$(dirname "$0")/../.."
REPO="$(pwd)"
ARCH=""; OUT_ROOT="$REPO/build/sysroot"; CC_CMD=""; HOST=""; FROM=""; RT_DIR="$REPO/build/lib"
while [ $# -gt 0 ]; do case "$1" in
  --arch) ARCH="$2"; shift 2;;
  --out-root) OUT_ROOT="$2"; shift 2;;
  --cc) CC_CMD="$2"; shift 2;;
  --host) HOST="$2"; shift 2;;
  --from-prefix) FROM="$2"; shift 2;;
  --zero-rt-dir) RT_DIR="$2"; shift 2;;
  -h|--help) sed -n '2,/^set -eu/p' "$0" | sed '$d;s/^# \{0,1\}//'; exit 0;;
  *) echo "build_sysroot: unknown arg $1" >&2; exit 2;;
esac; done
[ -n "$ARCH" ] || { echo "build_sysroot: need --arch" >&2; exit 2; }
# relative paths are relative to the repo root; make them absolute (we cd around)
case "$OUT_ROOT" in /*) ;; *) OUT_ROOT="$REPO/$OUT_ROOT";; esac
case "$RT_DIR" in /*) ;; *) RT_DIR="$REPO/$RT_DIR";; esac
case "$FROM" in ""|/*) ;; *) FROM="$REPO/$FROM";; esac
case "$ARCH" in
  x86_64)  RT=zero_rt.a;          HOST_DEF=x86_64-linux-musl;;
  aarch64) RT=zero_rt_aarch64.a;  HOST_DEF=aarch64-linux-musl;;
  aarch32) RT=zero_rt_aarch32.a;  HOST_DEF=arm-linux-musleabihf;;
  riscv64) RT=zero_rt_riscv64.a;  HOST_DEF=riscv64-linux-musl;;
  riscv32) RT=zero_rt_riscv32.a;  HOST_DEF=riscv32-linux-musl;;
  *) echo "build_sysroot: unknown arch $ARCH" >&2; exit 2;;
esac
[ -n "$HOST" ] || HOST="$HOST_DEF"
[ -f "$RT_DIR/$RT" ] || { echo "build_sysroot: $RT_DIR/$RT missing (run make first)" >&2; exit 1; }
if [ "$ARCH" = x86_64 ]; then
  for obj in asan_musl.o asan_heap_musl.o; do
    if [ ! -s "$RT_DIR/$obj" ]; then
      echo "build_sysroot: $RT_DIR/$obj missing (run make sysroot-x86_64)" >&2
      exit 1
    fi
  done
fi

export SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-1767225600}"   # 2026-01-01, fixed
DEST="$OUT_ROOT/$ARCH"
rm -rf "$DEST"; mkdir -p "$DEST/include" "$DEST/lib"

if [ -n "$FROM" ]; then
  echo "==> $ARCH: reusing musl prefix $FROM"
  [ -d "$FROM/include" ] && [ -f "$FROM/lib/libc.a" ] || { echo "build_sysroot: $FROM is not a musl prefix" >&2; exit 1; }
  cp -r "$FROM/include/." "$DEST/include/"
  for f in crt1.o crti.o crtn.o rcrt1.o Scrt1.o libc.a libm.a; do
    [ -f "$FROM/lib/$f" ] && cp "$FROM/lib/$f" "$DEST/lib/$f"
  done
else
  [ -n "$CC_CMD" ] || { echo "build_sysroot: need --cc or --from-prefix" >&2; exit 2; }
  MUSL_SRC="$REPO/third_party/vendor/musl/musl-1.2.6"
  [ -f "$MUSL_SRC/VERSION" ] || { echo "build_sysroot: vendored musl missing" >&2; exit 1; }
  WORK="$(mktemp -d "${TMPDIR:-/tmp}/zc_sysroot_$ARCH.XXXXXX")"
  trap 'rm -rf "$WORK"' EXIT
  echo "==> $ARCH: building vendored musl ($(cat "$MUSL_SRC/VERSION")) with: $CC_CMD"
  cp -r "$MUSL_SRC/." "$WORK/src"
  ( cd "$WORK/src"
    make distclean >/dev/null 2>&1 || true
    MUSL_CC="$CC_CMD -ffile-prefix-map=$WORK/src=/musl"
    CC="$MUSL_CC" ./configure --host="$HOST" \
        --prefix="$WORK/inst" --syslibdir="$WORK/inst/lib" --disable-shared --enable-optimize >/dev/null
    # CC must be a command-line override on the musl make too: an outer
    # `make CC=... sysroot-cross` (or test-release-neon) would otherwise leak
    # its CC through MAKEFLAGS and cross-build musl with the host compiler.
    make -j"$(nproc)" CC="$MUSL_CC" AR="ar" ARFLAGS=rcD RANLIB=ranlib >/dev/null
    make install CC="$MUSL_CC" AR=ar ARFLAGS=rcD RANLIB=ranlib STRIP=strip >/dev/null )
  cp -r "$WORK/inst/include/." "$DEST/include/"
  for f in crt1.o crti.o crtn.o rcrt1.o Scrt1.o libc.a libm.a; do
    [ -f "$WORK/inst/lib/$f" ] && cp "$WORK/inst/lib/$f" "$DEST/lib/$f"
  done
  # Preserve existing producer runtime support on AArch32/RISC-V64.
  # AArch64 uses project-owned helpers staged into libzerort.a below.
  case "$ARCH" in
    aarch32|riscv64)
      LGCC="$($CC_CMD -print-libgcc-file-name 2>/dev/null || true)"
      [ -n "$LGCC" ] && [ -f "$LGCC" ] && cp "$LGCC" "$DEST/lib/libgcc.a"
      ;;
  esac
fi

# libzerort.a: only the zero_rt members that do NOT overlap musl (compiler
# support: integer, complex, soft float, and target-specific numeric helpers).
# The full zero_rt.a also defines malloc/free/stdio and must not be mixed
# with musl's libc.a.
TMP="$(mktemp -d "${TMPDIR:-/tmp}/zc_sysroot_rt.XXXXXX")"
( cd "$TMP"
  ar x "$RT_DIR/$RT" atomic.o
  [ -s atomic.o ] || { echo "build_sysroot: atomic.o missing from $RT" >&2; exit 1; }
  if [ -f "$DEST/lib/libgcc.a" ] && nm "$DEST/lib/libgcc.a" 2>/dev/null | grep -q ' T __udivdi3'; then
    ar x "$RT_DIR/$RT" complex.o 2>/dev/null || true
  else
    ar x "$RT_DIR/$RT" int128.o complex.o 2>/dev/null || true
  fi
  case "$ARCH" in
    x86_64)
      ar x "$RT_DIR/$RT" soft_float.o 2>/dev/null || true
      ar x "$RT_DIR/$RT" soft_quad.o soft_decimal.o
      for obj in soft_quad.o soft_decimal.o; do
        [ -s "$obj" ] || { echo "build_sysroot: $obj missing from $RT" >&2; exit 1; }
      done
      # The libc-backed ASan object keeps mmap, write and _exit in musl.
      # Freestanding asan.o would pull os.o and its overlapping libc names.
      cp "$RT_DIR/asan_musl.o" .
      # Keep the public allocator replacement out of ordinary links. A
      # private copy of musl's size query handles untracked libc pointers.
      cp "$RT_DIR/asan_heap_musl.o" "$DEST/lib/"
      # The producer can archive .o or .lo members. Identify the unique
      # definition, not a filename or an undefined reference from another object.
      "${NM:-nm}" -A -P -g --defined-only "$DEST/lib/libc.a" > musl_libc.syms
      musl_usable_member=$(LC_ALL=C awk '
        /\]: malloc_usable_size [TW] / {
          member = $0
          sub(/^.*\[/, "", member)
          sub(/\]: .*$/, "", member)
          if (member != "") { count++; provider = member }
        }
        END { if (count != 1) exit 1; print provider }
      ' musl_libc.syms) || {
        echo "build_sysroot: expected one musl malloc_usable_size definition" >&2
        exit 1
      }
      ar p "$DEST/lib/libc.a" "$musl_usable_member" > musl_usable_size.input
      [ -s musl_usable_size.input ] || { echo "build_sysroot: musl $musl_usable_member missing" >&2; exit 1; }
      "${OBJCOPY:-objcopy}" --redefine-sym malloc_usable_size=__zc_asan_real_usable_size \
        musl_usable_size.input asan_musl_usable_size.o;;
    riscv32) ar x "$RT_DIR/$RT" soft_float.o soft_quad.o 2>/dev/null || true;;
    riscv64)
      ar x "$RT_DIR/$RT" soft_float.o soft_quad.o
      [ -s soft_quad.o ] || { echo "build_sysroot: soft_quad.o missing from $RT" >&2; exit 1; };;
    *) ar x "$RT_DIR/$RT" soft_float.o 2>/dev/null || true;;
  esac
  if [ "$ARCH" = aarch32 ] && [ -n "$CC_CMD" ]; then
    # RTABI returns the quotient and remainder in two register pairs.
    # Assemble both helpers at sysroot production: ZeroCC's AArch32 raw
    # emitter does not yet emit file-scope assembly. No consumer toolchain
    # is needed. With --from-prefix, an explicit --cc opts into this step.
    for helper in aeabi_uldivmod aeabi_ldivmod; do
      $CC_CMD -marm -ffile-prefix-map="$REPO"=/zerocc \
          -c "$REPO/zero_rt/core/$helper.S" -o "$helper.o"
    done
  fi
  if [ "$ARCH" = aarch64 ] && [ -z "$FROM" ]; then
    # Use the producer compiler for the AAPCS64 binary128 ABI. The current
    # ZeroCC-built wrappers link but fail musl's floating printf. Compile
    # only our own sources, without linking or staging any libgcc objects.
    $CC_CMD -std=gnu17 -O2 -ffreestanding -fno-stack-protector -mno-outline-atomics \
        -ffile-prefix-map="$REPO"=/zerocc -DZC_AARCH64_MUSL_QUAD \
        -c "$REPO/zero_rt/core/soft_quad.c" -o soft_quad.o
    $CC_CMD -std=gnu17 -O2 -ffreestanding -fno-stack-protector -mno-outline-atomics \
        -ffile-prefix-map="$REPO"=/zerocc -D__mulxc3=__multc3 \
        -c "$REPO/zero_rt/complex/complex.c" -o complex.o
    # Keep the extracted lock pool on the same producer path as complex.o.
    $CC_CMD -std=gnu17 -O2 -ffreestanding -fno-stack-protector -mno-outline-atomics \
        -ffile-prefix-map="$REPO"=/zerocc \
        -c "$REPO/zero_rt/core/atomic.c" -o atomic.o
  fi
  set -- *.o
  [ -e "$1" ] || { echo "build_sysroot: no runtime members found in $RT" >&2; exit 1; }
  rm -f "$DEST/lib/libzerort.a"
  ar rcsD "$DEST/lib/libzerort.a" "$@" )
rm -rf "$TMP"
[ -f "$DEST/lib/libm.a" ] || ar rcsD "$DEST/lib/libm.a"

printf '%s\n' linux-musl > "$DEST/ZEROCC_SYSROOT"

( cd "$DEST" && find . -type f ! -name MANIFEST.sha256 | LC_ALL=C sort | xargs sha256sum > MANIFEST.sha256 )
echo "==> $ARCH sysroot ready: $DEST ($(wc -l < "$DEST/MANIFEST.sha256") files)"
