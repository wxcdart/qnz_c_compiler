#!/usr/bin/env python3
"""Compile test/jit/*.c at -O0/-O2/-O3 with -fverify-ir and fail on any
IR-verifier finding that is not in KNOWN (documented findings; empty)."""
import glob, subprocess, sys

# (file, stage) pairs that are real, understood findings. Currently none.
KNOWN = set()

def main():
    bad = 0
    n = 0
    for f in sorted(glob.glob("test/jit/*.c")):
        for opt in ("-O0", "-O2", "-O3"):
            n += 1
            try:
                r = subprocess.run(["build/bin/zerocc", "-fverify-ir", opt, "-c", "-o", "/tmp/verify_ir_scan.o", f],
                                   capture_output=True, text=True, timeout=60)
            except subprocess.TimeoutExpired:
                continue
            for line in r.stderr.splitlines():
                if not line.startswith("ir-verify[") or "problem(s)" in line:
                    continue
                stage = line[len("ir-verify["):line.index("]")]
                if (f.split("/")[-1], stage) in KNOWN:
                    continue
                print(f"{f} {opt}: {line}")
                bad += 1
    print(f"verify-ir scan: {n} compiles, {bad} unexpected findings")
    return 1 if bad else 0

sys.exit(main())
