#!/bin/sh
# Test only the release artifacts and fixtures in a clean, native x86_64
# consumer. No producer SDK/build tree is visible inside the container.
set -eu
[ "$#" -eq 2 ] || { echo "usage: $0 NATIVE_TARBALL SYSROOT_TARBALL (with .sha256 sidecars)" >&2; exit 2; }
repo=$(cd "$(dirname "$0")/../.." && pwd)
qemu=$(command -v qemu-aarch64-static) || {
    echo "Host qemu-aarch64-static is required (install qemu-user-static)" >&2
    exit 1
}
# Official Python 3.12 slim image. Pin the index reviewed with this gate.
consumer=python:3.12-slim-bookworm@sha256:44cf1793efa7c7a476bb0f2cff81443f4a072c90c1cb127e2924933daa3e8c64
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
mkdir -p "$stage/tools/toolchain" "$stage/tools/verify" "$stage/test/neon_qemu" "$stage/test/sysroot" "$stage/runner"
install -m 0555 "$qemu" "$stage/runner/qemu-aarch64-static"
cp "$1" "$1.sha256" "$2" "$2.sha256" "$stage/"
native=$(basename "$1")
target=$(basename "$2")
cp "$repo/tools/toolchain/install.sh" "$stage/tools/toolchain/"
cp "$repo/tools/verify/installed_neon_gate.py" "$stage/tools/verify/"
cp "$repo"/test/neon_qemu/*.c "$stage/test/neon_qemu/"
cp "$repo/test/sysroot/hello_stdio.c" "$repo/test/sysroot/math_smoke.c" "$stage/test/sysroot/"
chmod -R a+rX "$stage"
chmod 755 "$stage"

# Fetch dependencies before entering the consumer. The test itself is offline.
docker run --rm --network none --user 65534:65534 \
    --mount "type=bind,source=$stage,target=/input,readonly" "$consumer" sh -eu -c '
    PATH=/input/runner:$PATH
    export PATH
    for tool in gcc cc as ld aarch64-linux-gnu-gcc aarch64-linux-gnu-as aarch64-linux-gnu-ld; do
        if command -v "$tool" >/dev/null; then
            echo "Unexpected tool in consumer: $tool" >&2
            exit 1
        fi
    done
    test ! -d /usr/aarch64-linux-gnu
    test ! -d /usr/lib/aarch64-linux-gnu
    exec python3 /input/tools/verify/installed_neon_gate.py "/input/$1" "/input/$2"
' sh "$native" "$target"
