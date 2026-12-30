#!/usr/bin/env bash
# Reference compilers for the Joint 11 ABI matrix (make test-abi-matrix):
# pinned Bootlin gcc 15.3 toolchains with static musl, the same ones the local
# gate uses, so hosted and local runs judge against one known-wrong list.
# Usage: setup_abi_matrix_cross.sh ROOT   then put ROOT/bin on PATH.
set -euo pipefail
ROOT=$(mkdir -p "$1" && cd "$1" && pwd)
REPO=$(cd "$(dirname "$0")/../.." && pwd)
mkdir -p "$ROOT/bin" "$ROOT/boot" "$ROOT/dl"
BASE=https://toolchains.bootlin.com/downloads/releases/toolchains
REL=stable-2026.08-1

fetch() { # arch sha256
    local name=$1--glibc--$REL dir=$ROOT/boot/$1
    [ -f "$dir/.ok" ] && return 0
    curl -fsSL --retry 3 -o "$ROOT/dl/$name.tar.xz" "$BASE/$1/tarballs/$name.tar.xz"
    echo "$2  $ROOT/dl/$name.tar.xz" | sha256sum -c -
    mkdir -p "$dir"
    tar -xJf "$ROOT/dl/$name.tar.xz" -C "$dir" --strip-components=1
    rm -f "$ROOT/dl/$name.tar.xz"
    if [ -x "$dir/relocate-sdk.sh" ]; then "$dir/relocate-sdk.sh" >/dev/null; fi
    touch "$dir/.ok"
}
fetch x86-64 cde893afab04ac7dcd15c46aac214ff550441b982536124c88a71146a0eeedd3
fetch aarch64 0213efac9b5577f20d58de9431960a191347ffc2257b27ffe7250522bf1f7867
fetch armv7-eabihf 9b7e25a74e87dac1e05d399444295e254a3073a056101e3197a859490e5701cd
fetch riscv64-lp64d 5807565bd7af28d6be94d3e1a7da9f40d9a1875c741191a62c4c8024fd9467df
fetch riscv32-ilp32d 716cdf72fbac22707547691c656c50f8c0011d5251668d0aa1bb72ec48083192

# x86-64 and win64 rows: the repo's own musl, built by the pinned host gcc into
# its own BUILD_DIR, so the later ZeroCC build does not pick up build/bin/musl-gcc.
make -C "$REPO" -j"$(nproc)" musl BUILD_DIR="$ROOT/musl-host" HOST_GCC="$ROOT/boot/x86-64/bin/x86_64-linux-gcc"
ln -sf "$ROOT/musl-host/bin/musl-gcc" "$ROOT/bin/musl-gcc-x86_64"

cross() { # arch compiler host extra-flags
    bash "$REPO/tools/toolchain/setup_musl_cross.sh" --arch "$1" --ccbin "$2" --host "$3" \
        --extra "$4" --bindir "$ROOT/bin" --prefix-root "$ROOT/musl-prefix"
}
cross aarch32 "$ROOT/boot/armv7-eabihf/bin/arm-linux-gcc" arm-linux-musleabihf \
    "-march=armv7ve -mfpu=vfpv3-d16 -mfloat-abi=hard"
cross aarch64 "$ROOT/boot/aarch64/bin/aarch64-linux-gcc" aarch64-linux-musl ""
cross riscv64 "$ROOT/boot/riscv64-lp64d/bin/riscv64-linux-gcc" riscv64-linux-musl ""
cross rv32d "$ROOT/boot/riscv32-ilp32d/bin/riscv32-linux-gcc" riscv32-linux-musl ""
mv "$ROOT/bin/musl-gcc-rv32d" "$ROOT/bin/musl-gcc-riscv32"
cp "$ROOT/boot/riscv32-ilp32d/riscv32-buildroot-linux-gnu/sysroot/lib/libatomic.a" \
    "$ROOT/musl-prefix/rv32d/lib/"
