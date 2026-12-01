#!/usr/bin/env python3
"""ZeroCC contributor environment doctor (dev-plan task 7.7).

Checks host build tools, reference compilers, cross-ISA toolchains,
QEMU user-mode emulators, and bundled sysroots, reporting which gates
each missing dependency disables.

Usage:
  make doctor
  python3 tools/toolchain/doctor.py [--strict]
"""
import argparse
import os
import shutil
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
from tools import find_repo_root

ROOT = find_repo_root()
BUILD = os.environ.get("BUILD_DIR", "build")
BUILD = BUILD if os.path.isabs(BUILD) else os.path.join(ROOT, BUILD)

# (tool_name, required_for_build, gates_disabled_if_missing)
TOOLS = [
    ("gcc", True, "host build (make build/bin/zerocc)"),
    ("make", True, "all Makefile targets"),
    ("python3", True, "all verification gates"),
    ("gcc-15", False, "test-torture, test-c23, test-isa128, test-avx512"),
    ("aarch64-linux-gnu-gcc", False, "sysroot-cross (aarch64), test-isa-qemu, test-isa128"),
    ("arm-linux-gnueabihf-gcc", False, "sysroot-cross (aarch32), test-isa-qemu"),
    ("riscv64-linux-gnu-gcc", False, "sysroot-cross (riscv64), test-isa-qemu, test-isa128"),
    ("qemu-aarch64-static", False, "test-isa-qemu, test-isa128, test-dlfcn-isa, test-no-toolchain (aarch64)"),
    ("qemu-arm-static", False, "test-isa-qemu, test-dlfcn-isa, test-no-toolchain (aarch32)"),
    ("qemu-riscv64-static", False, "test-isa-qemu, test-isa128, test-dlfcn-isa, test-no-toolchain (riscv64)"),
    ("qemu-riscv32-static", False, "test-isa-qemu, test-dlfcn-isa, test-no-toolchain (riscv32)"),
]

SYSROOTS = ["x86_64", "aarch64", "aarch32", "riscv64", "riscv32"]


def main():
    ap = argparse.ArgumentParser(description="ZeroCC contributor environment doctor")
    ap.add_argument("--strict", action="store_true", help="Exit non-zero if any tool is missing")
    args = ap.parse_args()

    missing_req = 0
    missing_opt = 0

    print("ZeroCC Environment Doctor")
    print("=" * 68)
    for name, req, gates in TOOLS:
        path = shutil.which(name)
        if path:
            print(f"  [ok]      {name:<26} {path}")
        else:
            tag = "REQUIRED" if req else "missing "
            print(f"  [{tag}] {name:<26} disables: {gates}")
            if req:
                missing_req += 1
            else:
                missing_opt += 1

    print("-" * 68)
    print("Bundled sysroots (build/sysroot/<arch>):")
    for arch in SYSROOTS:
        libc = os.path.join(BUILD, "sysroot", arch, "lib", "libc.a")
        if os.path.isfile(libc):
            print(f"  [ok]      sysroot/{arch}")
        else:
            hint = "make sysroot" if arch in ("x86_64", "riscv32") else "make sysroot-cross"
            print(f"  [missing] sysroot/{arch:<18} build with: {hint}")

    print("=" * 68)
    print(f"Summary: {missing_req} required missing, {missing_opt} optional missing")
    if missing_opt > 0:
        print("Tip: run `python3 tools/toolchain/fetch_deps.py --list` for pinned Bootlin/QEMU deps.")

    if args.strict and (missing_req > 0 or missing_opt > 0):
        return 1
    return 1 if missing_req > 0 else 0


if __name__ == "__main__":
    sys.exit(main())
