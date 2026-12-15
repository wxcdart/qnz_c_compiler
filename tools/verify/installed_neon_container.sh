#!/bin/sh
# Test only the release artifacts and fixtures in a clean, native x86_64
# consumer. No producer SDK/build tree is visible inside the container.
set -eu
[ "$#" -eq 2 ] || { echo "usage: $0 NATIVE_TARBALL SYSROOT_TARBALL (with .sha256 sidecars)" >&2; exit 2; }
repo=$(cd "$(dirname "$0")/../.." && pwd)
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
mkdir -p "$stage/tools/toolchain" "$stage/tools/verify" "$stage/test/neon_qemu" "$stage/test/sysroot"
cp "$1" "$1.sha256" "$2" "$2.sha256" "$stage/"
native=$(basename "$1")
target=$(basename "$2")
cp "$repo/tools/toolchain/install.sh" "$stage/tools/toolchain/"
cp "$repo/tools/verify/installed_neon_gate.py" "$stage/tools/verify/"
cp "$repo"/test/neon_qemu/*.c "$stage/test/neon_qemu/"
cp "$repo/test/sysroot/hello_stdio.c" "$stage/test/sysroot/"
chmod -R a+rX "$stage"
chmod 755 "$stage"

docker run --rm --mount "type=bind,source=$stage,target=/input,readonly" ubuntu:24.04 sh -eu -c '
    apt-get update -qq
    apt-get install -y -qq --no-install-recommends python3 qemu-user-static
    for tool in gcc cc as ld aarch64-linux-gnu-gcc aarch64-linux-gnu-as aarch64-linux-gnu-ld; do
        if command -v "$tool" >/dev/null; then
            echo "Unexpected tool in consumer: $tool" >&2
            exit 1
        fi
    done
    test ! -d /usr/aarch64-linux-gnu
    test ! -d /usr/lib/aarch64-linux-gnu
    exec setpriv --reuid=65534 --regid=65534 --clear-groups \
        python3 /input/tools/verify/installed_neon_gate.py "/input/$1" "/input/$2"
' sh "$native" "$target"
