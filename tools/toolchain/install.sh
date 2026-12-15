#!/bin/sh
# install.sh -- install a ZeroCC release tarball into ~/.local (task 7.6).
#
# Usage:
#   install.sh [--tarball PATH] [--sha256 PATH] [--prefix ~/.local] [--no-verify]
#   install.sh [--version TAG] [--arch ARCH] [--prefix ~/.local]
set -eu

PREFIX="${HOME}/.local"
TARBALL=""
SHA_FILE=""
VERSION=""
ARCH="$(uname -m)"
VERIFY=1
REPO_SLUG="${ZC_GITHUB_REPO:-wxcdart/qnz_c_compiler}"

case "$ARCH" in
  x86_64|amd64) ARCH="x86_64";;
  aarch64|arm64) ARCH="aarch64";;
  armv7l|armhf) ARCH="aarch32";;
  riscv64) ARCH="riscv64";;
  riscv32) ARCH="riscv32";;
esac

while [ $# -gt 0 ]; do case "$1" in
  --tarball) TARBALL="$2"; shift 2;;
  --sha256) SHA_FILE="$2"; shift 2;;
  --prefix) PREFIX="$2"; shift 2;;
  --version) VERSION="$2"; shift 2;;
  --arch) ARCH="$2"; shift 2;;
  --no-verify) VERIFY=0; shift;;
  -h|--help) sed -n '2,/^set -eu/p' "$0" | sed '$d;s/^# \{0,1\}//'; exit 0;;
  *) echo "install.sh: unknown arg $1" >&2; exit 2;;
esac; done

TMP="$(mktemp -d "${TMPDIR:-/tmp}/zc_install.XXXXXX")"
trap 'rm -rf "$TMP"' EXIT

if [ -z "$TARBALL" ]; then
  [ -n "$VERSION" ] || { echo "install.sh: pass --tarball PATH or --version TAG" >&2; exit 2; }
  PKG="zerocc-${VERSION}-linux-${ARCH}.tar.gz"
  URL="https://github.com/${REPO_SLUG}/releases/download/${VERSION}/${PKG}"
  TARBALL="$TMP/$PKG"
  SHA_FILE="$TMP/${PKG}.sha256"
  echo "==> downloading $URL"
  curl -fsSL "$URL" -o "$TARBALL"
  curl -fsSL "${URL}.sha256" -o "$SHA_FILE"
fi

if [ -n "$SHA_FILE" ] && [ -f "$SHA_FILE" ]; then
  EXPECTED="$(awk '{print $1}' "$SHA_FILE")"
  ACTUAL="$(sha256sum "$TARBALL" | awk '{print $1}')"
  [ "$EXPECTED" = "$ACTUAL" ] || {
    echo "install.sh: sha256 mismatch (expected $EXPECTED, got $ACTUAL)" >&2
    exit 1
  }
  echo "==> sha256 verified ($ACTUAL)"
fi

tar -xzf "$TARBALL" -C "$TMP"
ROOT_DIR="$(find "$TMP" -mindepth 1 -maxdepth 1 -type d | head -n 1)"
[ -x "$ROOT_DIR/bin/zerocc" ] || { echo "install.sh: bin/zerocc missing in tarball" >&2; exit 1; }

mkdir -p "$PREFIX/bin" "$PREFIX/sysroot"
cp "$ROOT_DIR/bin/zerocc" "$PREFIX/bin/zerocc"
chmod 0755 "$PREFIX/bin/zerocc"
rm -rf "$PREFIX/sysroot/$ARCH"
cp -r "$ROOT_DIR/sysroot/$ARCH" "$PREFIX/sysroot/$ARCH"
echo "==> installed $PREFIX/bin/zerocc + $PREFIX/sysroot/$ARCH"
if [ -f "$ROOT_DIR/COPYRIGHT.musl" ]; then
  cp "$ROOT_DIR/COPYRIGHT.musl" "$PREFIX/sysroot/$ARCH/COPYRIGHT.musl"
fi

if [ "$VERIFY" -eq 1 ]; then
  cat > "$TMP/hello.c" <<'EOF'
#include <stdio.h>
int main(void) { printf("zerocc-install-ok\n"); return 0; }
EOF
  PATH="$TMP/empty_path" "$PREFIX/bin/zerocc" --bundled-sysroot "$TMP/hello.c" -o "$TMP/hello"
  OUT="$("$TMP/hello")"
  [ "$OUT" = "zerocc-install-ok" ] || { echo "install.sh: smoke test failed: $OUT" >&2; exit 1; }
  echo "==> smoke test ok ($OUT)"
fi
