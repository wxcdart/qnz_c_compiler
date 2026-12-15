#!/bin/sh
# package_release.sh -- package a ZeroCC release tarball + SHA-256 sum (task 7.6).
#
# Layout inside zerocc-<version>-linux-<arch>.tar.gz:
#   zerocc-<version>-linux-<arch>/
#     bin/zerocc
#     sysroot/<arch>/{include,lib,MANIFEST.sha256}
#
# Usage:
#   package_release.sh [--arch x86_64] [--version dev] [--out-dir build/release]
set -eu

cd "$(dirname "$0")/../.."
REPO="$(pwd)"
ARCH="${ARCH:-x86_64}"
VERSION="${VERSION:-$(git describe --tags --always 2>/dev/null || echo dev)}"
OUT_DIR="$REPO/build/release"
BUILD_DIR="${BUILD_DIR:-$REPO/build}"

while [ $# -gt 0 ]; do case "$1" in
  --arch) ARCH="$2"; shift 2;;
  --version) VERSION="$2"; shift 2;;
  --out-dir) OUT_DIR="$2"; shift 2;;
  --build-dir) BUILD_DIR="$2"; shift 2;;
  -h|--help) sed -n '2,/^set -eu/p' "$0" | sed '$d;s/^# \{0,1\}//'; exit 0;;
  *) echo "package_release: unknown arg $1" >&2; exit 2;;
esac; done

case "$OUT_DIR" in /*) ;; *) OUT_DIR="$REPO/$OUT_DIR";; esac
case "$BUILD_DIR" in /*) ;; *) BUILD_DIR="$REPO/$BUILD_DIR";; esac

ZC_BIN="$BUILD_DIR/bin/zerocc"
SYSROOT="$BUILD_DIR/sysroot/$ARCH"
[ -x "$ZC_BIN" ] || { echo "package_release: $ZC_BIN missing (run make build/bin/zerocc)" >&2; exit 1; }
[ -d "$SYSROOT/include" ] && [ -f "$SYSROOT/lib/libc.a" ] || {
  echo "package_release: $SYSROOT missing (run make sysroot)" >&2; exit 1;
}

PKG="zerocc-${VERSION}-linux-${ARCH}"
STAGE="$(mktemp -d "${TMPDIR:-/tmp}/zc_pkg.XXXXXX")"
trap 'rm -rf "$STAGE"' EXIT

mkdir -p "$STAGE/$PKG/bin" "$STAGE/$PKG/sysroot" "$OUT_DIR"
cp "$ZC_BIN" "$STAGE/$PKG/bin/zerocc"
chmod 0755 "$STAGE/$PKG/bin/zerocc"
cp -r "$SYSROOT" "$STAGE/$PKG/sysroot/$ARCH"
[ -f "$REPO/LICENSE" ] && cp "$REPO/LICENSE" "$STAGE/$PKG/LICENSE"
cp "$REPO/third_party/vendor/musl/musl-1.2.6/COPYRIGHT" "$STAGE/$PKG/COPYRIGHT.musl"

TARBALL="$OUT_DIR/${PKG}.tar.gz"
MTIME="${SOURCE_DATE_EPOCH:-1767225600}"
tar --sort=name --mtime="@$MTIME" --owner=0 --group=0 --numeric-owner \
    -C "$STAGE" -czf "$TARBALL" "$PKG"

( cd "$OUT_DIR" && sha256sum "${PKG}.tar.gz" > "${PKG}.tar.gz.sha256" )
echo "==> packaged $TARBALL ($(du -h "$TARBALL" | cut -f1))"
cat "$OUT_DIR/${PKG}.tar.gz.sha256"
