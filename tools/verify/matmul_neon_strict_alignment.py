#!/usr/bin/env python3
"""Check ARM64 quad matmul in system-mode QEMU with SCTLR_EL1.A enabled."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
FIXTURE = ROOT / "test" / "baremetal" / "matmul_neon"


def run(*args, env=None):
    subprocess.run(args, cwd=ROOT, env=env, check=True, timeout=20)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--zerocc", default=str(ROOT / "build/bin/zerocc"))
    parser.add_argument("--cc", default="musl-gcc-aarch64")
    parser.add_argument("--qemu", default="qemu-system-aarch64")
    parser.add_argument("--bios-path")
    args = parser.parse_args()
    env = dict(os.environ, ZC_RAW_AOT="1", ZC_VERIFY_IR_MODE="aot")
    env.pop("ZC_TEXT_AOT", None)
    bios = ("-L", args.bios_path) if args.bios_path else ()
    with tempfile.TemporaryDirectory(prefix="zc-neon-align-") as directory:
        d = Path(directory)
        boot, obj, asm, elf = (d / n for n in ("boot.o", "kernel.o", "kernel.s", "kernel.elf"))
        run(args.cc, "-c", FIXTURE / "boot.S", "-o", boot)
        for cols in (4, 5, 6, 7):
            for opt in (2, 3):
                for mode in ("raw", "gnu"):
                    flag, path = ("-c", obj) if mode == "raw" else ("-S", asm)
                    run(args.zerocc, "--target", "aarch64", "-ffreestanding", "-fverify-ir",
                        f"-O{opt}", f"-DMATMUL_COLS={cols}", flag,
                        FIXTURE / "kernel.c", "-o", path, env=env)
                    if mode == "gnu":
                        run(args.cc, "-c", asm, "-o", obj)
                    run(args.cc, "-nostdlib", "-no-pie", "-static", "-T", FIXTURE / "kernel.ld",
                        boot, obj, "-o", elf)
                    run(args.qemu, *bios, "-M", "virt", "-cpu", "cortex-a57", "-m", "64M",
                        "-nographic", "-nic", "none", "-nodefaults", "-semihosting-config",
                        "enable=on,target=native", "-kernel", elf)
                    print(f"strict alignment: width {cols}, O{opt}, {mode} passed")
    print("16/16 strict alignment configurations passed")


if __name__ == "__main__":
    main()
