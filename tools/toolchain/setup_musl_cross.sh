#!/bin/bash
# setup_musl_cross.sh -- build & install a STATIC MUSL cross toolchain for one ISA.
#
# Produces, under $PREFIX_ROOT/<arch>/ (default: the in-tree
# third_party/vendor/musl-cross/<arch> - committed for riscv32, which the
# driver also discovers relative to the zerocc binary):
#   include/  lib/            the static musl libc.a + crt + headers
#   musl-gcc.specs            gcc specs overriding startfile/endfile/link_libgcc
# and a wrapper at $BINDIR/musl-gcc-<arch> (default $HOME/.local/bin):
#   musl-gcc-<arch> -- a fully STATIC musl binary for <arch> via the system cross gcc.
#
# x86_64/aarch64/riscv64 use a specs-based wrapper (the cross gcc ships a same-arch
# libgcc). riscv32 is special-cased: the Debian riscv64 cross gcc only ships an rv64
# libgcc (referenced by absolute path), so this script installs upstream
# rv32imafdc/ilp32d/libgcc.a from gcc-riscv64-unknown-elf (Ubuntu's multilib RISC-V
# GCC package, which ships OS-independent RV32 libgcc.a builds despite `riscv64`
# in its package name; falls back to a minimal rv32 libgcc shim if unavailable)
# and emits an explicit-link wrapper that links musl crt + libc + libgcc.a in
# the correct order.
# The generated musl-gcc.specs (absolute paths) and the rv32 libgcc.a (host-built)
# are machine-local and intentionally untracked (see .gitignore); the rest of the
# riscv32 vendor tree is committed because it builds byte-identically anywhere.
#
# Usage:
#   setup_musl_cross.sh --arch <arch> --ccbin <cross-gcc> [--extra "flags"]
#                       [--host <gcc-tuple>] [--prefix-root DIR] [--bindir DIR]
#
# Examples:
#   --arch aarch64 --ccbin aarch64-linux-gnu-gcc
#   --arch riscv64 --ccbin riscv64-linux-gnu-gcc
#   --arch riscv32 --ccbin riscv64-linux-gnu-gcc --extra "-march=rv32gc -mabi=ilp32d" --host riscv32-linux-musl

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"

ARCH=""; CCBIN=""; EXTRA=""; HOST=""; PREFIX_ROOT="$REPO_ROOT/third_party/vendor/musl-cross"; BINDIR="$HOME/.local/bin"
while [ $# -gt 0 ]; do case "$1" in
  --arch)  ARCH="$2"; shift 2;;
  --ccbin) CCBIN="$2"; shift 2;;
  --extra) EXTRA="$2"; shift 2;;
  --host)  HOST="$2"; shift 2;;
  --prefix-root) PREFIX_ROOT="$2"; shift 2;;
  --bindir)  BINDIR="$2"; shift 2;;
  -h|--help) grep '^#' "$0" | sed 's/^#//;s/^ //'; exit 0;;
  *) echo "unknown arg: $1" >&2; exit 2;;
esac; done
[ -n "$ARCH" ] && [ -n "$CCBIN" ] || { echo "need --arch and --ccbin" >&2; exit 2; }
[ -n "$HOST" ] || HOST="${ARCH}-linux-musl"
# ZeroCC emits the ilp32d (hard-float) RV32 ABI. A soft-float prefix links but
# passes floating-point values in the wrong registers, so refuse to build one.
if [ "$ARCH" = "riscv32" ] && [[ " $EXTRA " != *" -mabi=ilp32d "* ]]; then
  echo "riscv32 needs --extra \"-march=rv32gc -mabi=ilp32d\" (ZeroCC uses the hard-float ABI)" >&2
  exit 2
fi

MUSL_SRC="${MUSL_SRC:-$REPO_ROOT/third_party/vendor/musl/musl-1.2.6}"
PREFIX="$PREFIX_ROOT/$ARCH"
BUILD="$(mktemp -d /tmp/muslbuild_$ARCH.XXXXXX)"

command -v "$CCBIN" >/dev/null || { echo "cross gcc '$CCBIN' not found" >&2; exit 1; }
[ -d "$MUSL_SRC" ] || { echo "musl source not found at $MUSL_SRC" >&2; exit 1; }

echo "==> building static musl for $ARCH ($CCBIN $EXTRA, host=$HOST)"
rm -rf "$BUILD"; cp -r "$MUSL_SRC" "$BUILD"; cd "$BUILD"; rm -rf obj lib
CC="$CCBIN $EXTRA" ./configure --build=x86_64-linux-gnu --host="$HOST" \
  --prefix="$PREFIX" --syslibdir="$PREFIX/lib" --disable-shared --enable-optimize >/dev/null 2>&1
make -j"$(nproc)" AR=ar RANLIB=ranlib STRIP=strip
make install AR=ar RANLIB=ranlib STRIP=strip >/dev/null 2>&1
objarch=$(readelf -h obj/src/string/strlen.lo 2>/dev/null | awk -F': ' '/Machine/{print $2}' | tr -d ' ')
echo "    musl $ARCH: libc.a built (object arch: ${objarch:-?})"

# --- specs: full musl-gcc.specs (proven working structure). The empty *esp_*
# --- sections stop gcc from injecting its default glibc start files (which would
# --- otherwise override *startfile); -nostdlib + -dynamic-linker live in *link.
cat > "$PREFIX/musl-gcc.specs" <<EOF
%rename cpp_options old_cpp_options

*cpp_options:
-nostdinc -isystem $PREFIX/include -isystem include%s %(old_cpp_options)

*cc1:
%(cc1_cpu) -nostdinc -isystem $PREFIX/include -isystem include%s

*link_libgcc:
-L$PREFIX/lib -L .%s

*libgcc:
libgcc.a%s %:if-exists(libgcc_eh.a%s)

*startfile:
%{!shared: $PREFIX/lib/Scrt1.o} $PREFIX/lib/crti.o crtbeginS.o%s

*endfile:
crtendS.o%s $PREFIX/lib/crtn.o

*link:
-dynamic-linker $PREFIX/lib/ld-musl-$ARCH.so.1 -nostdlib %{shared:-shared} %{static:-static} %{rdynamic:-export-dynamic}

*esp_link:

*esp_options:

*esp_cpp_options:
EOF
# gcc's specs reader rejects an empty-valued spec at EOF; a trailing blank line
# (two newlines) after the final empty *esp_cpp_options: is required.
printf '\n\n' >> "$PREFIX/musl-gcc.specs"

# --- generic wrapper (specs carry -nostdinc/-isystem/crt/libc; wrapper adds arch + -specs) ---
mkdir -p "$BINDIR"
cat > "$BINDIR/musl-gcc-$ARCH" <<EOF
#!/bin/sh
# static-musl cross compiler for $ARCH (auto-generated by setup_musl_cross.sh)
# usage: musl-gcc-$ARCH -static -O2 prog.c -o out [-lc]
exec $CCBIN $EXTRA "\$@" -specs $PREFIX/musl-gcc.specs
EOF

# --- riscv32: cross gcc hardcodes its rv64 libgcc by absolute path (ABI-incompatible
# --- with elf32), so build a small rv32 libgcc shim and use an explicit-link wrapper.
if [ "$ARCH" = "riscv32" ]; then
  RV32_LIBGCC=""
  for cand in /usr/lib/gcc/riscv64-unknown-elf/*/rv32imafdc/ilp32d/libgcc.a; do
    if [ -f "$cand" ]; then
      RV32_LIBGCC="$cand"
      break
    fi
  done
  if [ -z "$RV32_LIBGCC" ] && command -v apt-get >/dev/null 2>&1 && command -v dpkg-deb >/dev/null 2>&1; then
    mkdir -p "$BUILD/rv32libgcc"
    if ( cd "$BUILD/rv32libgcc" && apt-get download gcc-riscv64-unknown-elf >/dev/null 2>&1 && \
         dpkg-deb -x gcc-riscv64-unknown-elf_*.deb ext ); then
      for cand in "$BUILD/rv32libgcc"/ext/usr/lib/gcc/riscv64-unknown-elf/*/rv32imafdc/ilp32d/libgcc.a; do
        if [ -f "$cand" ]; then
          RV32_LIBGCC="$cand"
          break
        fi
      done
    fi
  fi
  if [ -n "$RV32_LIBGCC" ]; then
    cp "$RV32_LIBGCC" "$PREFIX/lib/libgcc.a"
    echo "    installed upstream rv32 libgcc -> $PREFIX/lib/libgcc.a (from $RV32_LIBGCC)"
  else
    echo "    WARNING: gcc-riscv64-unknown-elf not found; falling back to minimal rv32 libgcc shim (__*tf* will trap)" >&2
    SHIM="$BUILD/shim.c"
  cat > "$SHIM" <<'SHIM_EOF'
/* rv32 libgcc shim for the static-musl cross reference.
 * The Debian riscv64 cross toolchain ships only an rv64 libgcc, so a static
 * musl rv32 build needs these helpers. ZeroCC's own zero_rt/int128.c now
 * provides __udivdi3/__umoddi3/__divdi3/__moddi3 as the single provider on
 * the rv32 link line; this shim supplies only the __tf2 (long double /
 * __float128) helpers that zero_rt does not cover. They abort loudly if
 * reached (a full rv32 toolchain would supply real ones).
 *
 * The 64-bit div/mod helpers below are ALSO provided here: some cross
 * toolchains (e.g. Ubuntu's gcc-riscv64-linux-gnu) ship no rv32 libgcc
 * at all, and musl's own printf needs __udivdi3/__umoddi3 on the
 * reference link line. Shift-subtract long division over 32-bit limbs:
 * no 64-bit / or % anywhere, so the helpers never recurse into
 * themselves. (On a toolchain whose rv32 libgcc does provide them, the
 * archive member is simply never pulled - libc.a's references resolve
 * to whichever provider the linker reaches first in the shim archive
 * only for otherwise-undefined symbols.)
 */
#include <stdint.h>
static void __trap(void) { __builtin_trap(); }
static void udivmod64(uint64_t n, uint64_t d, uint64_t *pq, uint64_t *pr) {
    uint64_t q = 0, r = 0;
    for (int i = 63; i >= 0; i--) {
        r = (r << 1) | ((n >> i) & 1u);
        if (r >= d) { r -= d; q |= (uint64_t)1 << i; }
    }
    if (pq) *pq = q;
    if (pr) *pr = r;
}
uint64_t __udivdi3(uint64_t n, uint64_t d) { uint64_t q; udivmod64(n, d, &q, 0); return q; }
uint64_t __umoddi3(uint64_t n, uint64_t d) { uint64_t r; udivmod64(n, d, 0, &r); return r; }
int64_t __divdi3(int64_t n, int64_t d) {
    uint64_t q; int neg = 0;
    uint64_t un = n < 0 ? (neg = 1, 0 - (uint64_t)n) : (uint64_t)n;
    uint64_t ud = d < 0 ? (neg = !neg, 0 - (uint64_t)d) : (uint64_t)d;
    udivmod64(un, ud, &q, 0);
    return neg ? (int64_t)(0 - q) : (int64_t)q;
}
int64_t __moddi3(int64_t n, int64_t d) {
    uint64_t r;
    uint64_t un = n < 0 ? 0 - (uint64_t)n : (uint64_t)n;
    uint64_t ud = d < 0 ? 0 - (uint64_t)d : (uint64_t)d;
    udivmod64(un, ud, 0, &r);
    return n < 0 ? (int64_t)(0 - r) : (int64_t)r;
}
long double __addtf3(long double a, long double b)  { (void)a;(void)b; __trap(); }
long double __subtf3(long double a, long double b)  { (void)a;(void)b; __trap(); }
long double __multf3(long double a, long double b)  { (void)a;(void)b; __trap(); }
int         __netf2(long double a, long double b)   { (void)a;(void)b; __trap(); }
long double __extenddftf2(double a)                 { (void)a; __trap(); }
long        __fixtfsi(long double a)                { (void)a; __trap(); }
unsigned long __fixunstfsi(long double a)           { (void)a; __trap(); }
long double __floatsitf(int a)                      { (void)a; __trap(); }
long double __floatunsitf(unsigned int a)           { (void)a; __trap(); }
SHIM_EOF
  "$CCBIN" $EXTRA -O2 -nostdinc -isystem "$PREFIX/include" -c "$SHIM" -o "$BUILD/shim.o"
  rm -f "$PREFIX/lib/libgcc.a"
    ( cd "$PREFIX/lib" && ar rc libgcc.a "$BUILD/shim.o" && ranlib libgcc.a )
    echo "    built rv32 libgcc shim -> $PREFIX/lib/libgcc.a"
  fi
  # Ubuntu's Linux cross GCC has only the RV64 libatomic, and the bare-metal
  # multilib package supplies RV32 libgcc but no libatomic. Build just the
  # pinned upstream library, against the same headers and hard-float ABI.
  ATOMIC_VERSION=13.3.0
  ATOMIC_SHA=0845e9621c9543a13f484e94584a49ffc0129970e9914624235fc1d061a0c083
  ATOMIC_CACHE="${XDG_CACHE_HOME:-$HOME/.cache}/zerocc/rv32-libatomic"
  mkdir -p "$ATOMIC_CACHE"
  ATOMIC_CACHE="$(cd "$ATOMIC_CACHE" && pwd)"
  ATOMIC_BASENAME="gcc-$ATOMIC_VERSION"
  ATOMIC_SOURCE="$ATOMIC_CACHE/$ATOMIC_BASENAME.tar.xz"
  atomic_source_ok() {
    printf '%s  %s\n' "$ATOMIC_SHA" "$1" | sha256sum --check --status
  }
  if ! atomic_source_ok "$ATOMIC_SOURCE"; then
    source_tmp=$(mktemp "$ATOMIC_CACHE/.source.XXXXXX")
    # Any mirror will do: the SHA-256 above decides what is accepted.
    for atomic_url in \
      "https://ftpmirror.gnu.org/gcc/$ATOMIC_BASENAME/$ATOMIC_BASENAME.tar.xz" \
      "https://mirrors.kernel.org/gnu/gcc/$ATOMIC_BASENAME/$ATOMIC_BASENAME.tar.xz" \
      "https://sourceware.org/pub/gcc/releases/$ATOMIC_BASENAME/$ATOMIC_BASENAME.tar.xz" \
      "https://ftp.gnu.org/gnu/gcc/$ATOMIC_BASENAME/$ATOMIC_BASENAME.tar.xz"; do
      if curl --fail --silent --show-error --location --retry 2 \
        --proto '=https' --proto-redir '=https' --connect-timeout 15 --max-time 180 \
        --output "$source_tmp" "$atomic_url" && atomic_source_ok "$source_tmp"; then
        break
      fi
      echo "RV32 libatomic: no verified source from $atomic_url" >&2
      : > "$source_tmp"
    done
    if ! atomic_source_ok "$source_tmp"; then
      rm -f "$source_tmp"
      echo "RV32 libatomic: could not verify GCC $ATOMIC_VERSION source" >&2
      exit 1
    fi
    mv -f "$source_tmp" "$ATOMIC_SOURCE"
  fi

  GCCINC="$($CCBIN -print-file-name=include)"
  ATOMIC_KEY=$({ printf '%s\n' "$ATOMIC_SHA"; "$CCBIN" --version;
                 sha256sum < "$PREFIX/lib/libc.a"; sha256sum < "$PREFIX/lib/libgcc.a"; } | sha256sum)
  ATOMIC_LIB="$ATOMIC_CACHE/${ATOMIC_KEY%% *}/libatomic.a"
  mkdir -p "$(dirname "$ATOMIC_LIB")"
  # The source cache is outside the versioned musl prefix. Extract the
  # library and the build support it uses, not the compiler sources.
  atomic_work="$BUILD/rv32-atomic"
  mkdir -p "$atomic_work/src" "$atomic_work/build"
  tar -xJf "$ATOMIC_SOURCE" -C "$atomic_work/src" -- \
    "$ATOMIC_BASENAME"/{libatomic,config,include,gcc/BASE-VER,config.guess,config.sub,config-ml.in,install-sh,ltmain.sh,move-if-change,depcomp,missing,mkinstalldirs}
  cat > "$atomic_work/cc" <<'ATOMIC_CC_EOF'
#!/bin/bash
set -eu
p=$RV32_ATOMIC_PREFIX
cc=$RV32_ATOMIC_CC
flags=(-march=rv32gc -mabi=ilp32d -nostdinc -isystem "$RV32_ATOMIC_GCCINC" -isystem "$p/include")
for arg in "$@"; do
  case "$arg" in
    -c|-S|-E|-M|-MM|--version|-dumpmachine|-dumpversion|-print-*|-v)
      exec "$cc" "${flags[@]}" "$@" ;;
  esac
done
exec "$cc" "${flags[@]}" -static -no-pie -Wl,-m,elf32lriscv -nostdlib \
  "$p/lib/Scrt1.o" "$p/lib/crti.o" "$@" -Wl,--start-group \
  "$p/lib/libc.a" "$p/lib/libgcc.a" -Wl,--end-group "$p/lib/crtn.o"
ATOMIC_CC_EOF
  chmod +x "$atomic_work/cc"
  (
    cd "$atomic_work/build"
    export RV32_ATOMIC_CC="$CCBIN" RV32_ATOMIC_PREFIX="$PREFIX" RV32_ATOMIC_GCCINC="$GCCINC"
    CC="$atomic_work/cc" AR=ar RANLIB=ranlib CFLAGS="-O2" \
      "$atomic_work/src/$ATOMIC_BASENAME/libatomic/configure" \
      --build="$(sh "$atomic_work/src/$ATOMIC_BASENAME/config.guess")" --host=riscv32-unknown-linux-musl \
      --target=riscv32-unknown-linux-musl --disable-multilib --disable-shared --enable-static
    make -j"$(nproc)"
  )
  atomic_tmp=$(mktemp "$(dirname "$ATOMIC_LIB")/.libatomic.XXXXXX")
  cp "$atomic_work/build/.libs/libatomic.a" "$atomic_tmp"
  mv -f "$atomic_tmp" "$ATOMIC_LIB"
  echo "    built matching static RV32 libatomic from GCC $ATOMIC_VERSION"

  cat > "$BINDIR/musl-gcc-$ARCH" <<'RVEOF'
#!/bin/bash
# static-musl rv32 cross compiler (auto-generated by setup_musl_cross.sh).
# The Debian riscv64 cross gcc hardcodes its rv64 libgcc by absolute path, so we
# compile the source(s) and do an EXPLICIT static link: musl crt + user objects +
# musl libc + the rv32 libgcc shim + musl crtn, in the correct order.
P=__PREFIX__
CC="riscv64-linux-gnu-gcc"; AF="-march=rv32gc -mabi=ilp32d"; INC="-nostdinc -isystem __GCCINC__ -isystem $P/include"
# An explicit preprocessor request (including the QEMU macro probe)
# stops in GCC, without feeding its output to the static-link path.
for arg in "$@"; do
  if [[ "$arg" == -E ]]; then
    exec "$CC" $AF $INC "$@"
  fi
done
# Explicitly freestanding guests (QEMU smoke) link without musl startup
# objects or libc. Use the same GNU driver and RV32 link emulation.
for arg in "$@"; do
  if [[ "$arg" == -nostdlib ]]; then
    exec "$CC" $AF -Wl,-m,elf32lriscv "$@"
  fi
done
CFLAGS=(); SRCS=(); LIBS=(); OUT=""; prev=""
for a in "$@"; do
  if [ "$prev" = "-o" ]; then OUT="$a"; prev=""; continue; fi
  case "$a" in
    -o) prev="-o" ;;
    *.c) SRCS+=("$a") ;;
    -static|-lc) : ;;
    -latomic) LIBS+=("__LIBATOMIC__") ;;
    *) CFLAGS+=("$a") ;;
  esac
done
for lib in "${LIBS[@]}"; do
  if ! (set -o pipefail; LC_ALL=C readelf -h "$lib" 2>/dev/null | awk '
    /Class:/ { if ($NF != "ELF32") bad = 1; class_count++ }
    /Machine:/ { if ($NF != "RISC-V") bad = 1; machine_count++ }
    /Flags:/ { if ($0 !~ /double-float ABI/) bad = 1; flags_count++ }
    END { exit (bad || !class_count || class_count != machine_count || class_count != flags_count) }
  '); then
    printf 'musl-gcc-riscv32: expected an ELF32 RISC-V double-float libatomic at %s\n' "$lib" >&2
    exit 2
  fi
done
[ -n "$OUT" ] || OUT=a.out
[ ${#SRCS[@]} -ge 1 ] || { echo "musl-gcc-riscv32: no .c source" >&2; exit 2; }
tmp=$(mktemp -d); i=0
for s in "${SRCS[@]}"; do i=$((i+1)); "$CC" $AF $INC "${CFLAGS[@]}" -c "$s" -o "$tmp/obj$i.o" || { rm -rf "$tmp"; exit 1; }; done
"$CC" $AF -static -no-pie -Wl,-m,elf32lriscv -nostdlib \
  "$P/lib/Scrt1.o" "$P/lib/crti.o" "$tmp"/obj*.o "${LIBS[@]}" \
  "$P/lib/libc.a" "$P/lib/libgcc.a" "$P/lib/crtn.o" \
  -o "$OUT"
rc=$?; rm -rf "$tmp"; exit $rc
RVEOF
  sed -i "s#__PREFIX__#$PREFIX#g; s#__GCCINC__#$GCCINC#g; s#__LIBATOMIC__#$ATOMIC_LIB#g" "$BINDIR/musl-gcc-$ARCH"
fi

chmod +x "$BINDIR/musl-gcc-$ARCH"
if [ "$ARCH" = riscv32 ]; then
  "$BINDIR/musl-gcc-$ARCH" -x c -dM -E /dev/null | grep -Fx "#define __riscv_xlen 32"
fi
echo "    installed $BINDIR/musl-gcc-$ARCH"
echo "    prefix: $PREFIX"
