#!/usr/bin/env python3
"""Check LDP on 8-byte elements under SCTLR_EL1.A in system-mode QEMU."""
import argparse
import os
from pathlib import Path
import tempfile

from matmul_neon_strict_alignment import ROOT, FIXTURE as BOOT, run

FIXTURE = ROOT / "test" / "baremetal" / "struct_ldp"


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
    with tempfile.TemporaryDirectory(prefix="zc-struct-ldp-") as directory:
        d = Path(directory)
        boot, driver, obj, asm, elf = (d / n for n in ("boot.o", "driver.o", "step.o", "step.s", "test.elf"))
        run(args.cc, "-c", BOOT / "boot.S", "-o", boot)
        for unsigned in (0, 1):
            define = f"-DSTRUCT_UNSIGNED={unsigned}"
            run(args.cc, "-O0", "-ffreestanding", define, "-c", FIXTURE / "driver.c", "-o", driver)
            for opt in (2, 3):
                for mode in ("raw", "gnu"):
                    flag, path = ("-c", obj) if mode == "raw" else ("-S", asm)
                    run(args.zerocc, "--target", "aarch64", "-ffreestanding", "-fverify-ir",
                        f"-O{opt}", define, flag, FIXTURE / "step.c", "-o", path, env=env)
                    if mode == "gnu":
                        run(args.cc, "-c", asm, "-o", obj)
                    run(args.cc, "-nostdlib", "-no-pie", "-static", "-T", BOOT / "kernel.ld",
                        boot, driver, obj, "-o", elf)
                    run(args.qemu, *bios, "-M", "virt", "-cpu", "cortex-a57", "-m", "64M",
                        "-nographic", "-nic", "none", "-nodefaults", "-semihosting-config",
                        "enable=on,target=native", "-kernel", elf)
                    print(f"strict alignment: unsigned={unsigned}, O{opt}, {mode} passed")
    print("8/8 strict alignment configurations passed, both 0- and 8-mod-16 addresses")


if __name__ == "__main__":
    main()
