#!/bin/sh
# Package the AArch64 target sysroot separately from the native compiler.
# Usage: package_aarch64_sysroot.sh VERSION OUT_DIR [BUILD_DIR]
set -eu
[ "$#" -ge 2 ] && [ "$#" -le 3 ] || { echo "usage: $0 VERSION OUT_DIR [BUILD_DIR]" >&2; exit 2; }
version=$1
out=$2
build=${3:-build}
case "$version" in ''|*[!0-9A-Za-z._+-]*) echo "invalid version" >&2; exit 2;; esac
lib="$build/sysroot/aarch64/lib"
for need in "$lib/crt1.o" "$lib/libc.a" "$lib/libm.a" "$lib/libzerort.a"; do
    [ -f "$need" ] || { echo "missing $need (run make sysroot-aarch64)" >&2; exit 1; }
done
[ ! -e "$lib/libgcc.a" ] || { echo "AArch64 companion must not contain libgcc.a" >&2; exit 1; }
[ "$(wc -c < "$lib/libm.a")" -eq 8 ] && [ "$(cat "$lib/libm.a")" = '!<arch>' ] || {
    echo "AArch64 companion libm.a must be an empty archive" >&2; exit 1;
}
repo=$(cd "$(dirname "$0")/../.." && pwd)
name="zerocc-$version-linux-aarch64-sysroot"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/$name" "$out"
cp -r "$build/sysroot/aarch64/." "$work/$name/"
cp "$repo/third_party/vendor/musl/musl-1.2.6/COPYRIGHT" "$work/$name/COPYRIGHT.musl"
cp "$repo/LICENSE" "$work/$name/LICENSE"
mtime=${SOURCE_DATE_EPOCH:-1767225600}
tar --sort=name --mtime="@$mtime" --owner=0 --group=0 --numeric-owner \
    -C "$work" -czf "$out/$name.tar.gz" "$name"
(cd "$out" && sha256sum "$name.tar.gz" > "$name.tar.gz.sha256")
echo "==> packaged separate AArch64 sysroot $out/$name.tar.gz"
