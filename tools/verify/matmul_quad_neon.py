#!/usr/bin/env python3
"""AArch64 four-column matmul: independent FP oracle for both emitter paths."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
FIXTURES = ROOT / "test" / "driver"


def run(*args, env=None, capture=False):
    return subprocess.run(args, cwd=ROOT, env=env, check=True,
                          capture_output=capture, text=True).stdout


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--zerocc", default=str(ROOT / "build/bin/zerocc"))
    parser.add_argument("--cc", default="musl-gcc-aarch64")
    parser.add_argument("--qemu", default="qemu-aarch64-static")
    args = parser.parse_args()
    env = dict(os.environ, ZC_VERIFY_IR_MODE="aot", ZC_RAW_AOT="1")
    env.pop("ZC_TEXT_AOT", None)
    configs = traps = unavailable = 0
    with tempfile.TemporaryDirectory(prefix="zc-neon-quad-") as directory:
        work = Path(directory)
        for width in range(2, 12):
            define = f"-DMATMUL_COLS={width}"
            oracle = work / "oracle.o"
            run(args.cc, "-O2", "-ffp-contract=off", define, "-c",
                FIXTURES / "matmul_quad_neon_env.c", "-o", oracle)
            for level in range(4):
                for mode in ("raw", "gnu"):
                    suffix = "-c" if mode == "raw" else "-S"
                    obj = work / "kernel.o"
                    emitted = obj if mode == "raw" else work / "kernel.s"
                    run(args.zerocc, "--target", "aarch64", "-fverify-ir", f"-O{level}",
                        define, suffix, FIXTURES / "matmul_quad_kernel.c", "-o", emitted,
                        env=env)
                    if mode == "gnu":
                        run(args.cc, "-c", emitted, "-o", obj)
                    exe = work / "oracle"
                    run(args.cc, "-static", oracle, obj, "-o", exe)
                    out = run(args.qemu, exe, capture=True)
                    if "48 full-array FPCR/FPSR matches" not in out:
                        raise RuntimeError((width, level, mode, out))
                    if "FPCR.IOE RAZ" in out:
                        unavailable += 1
                    elif f"{width} SIGFPE cutoffs passed" in out:
                        traps += width
                    else:
                        raise RuntimeError((width, level, mode, out))
                    configs += 1
                    print(f"width {width:2} O{level} {mode}: {'; '.join(out.splitlines())}")
    print(f"{configs} configurations, {configs * 48} matrix/FP matches, "
          f"{traps} SIGFPE cutoffs, IOE unavailable in {unavailable} configurations")


if __name__ == "__main__":
    main()
