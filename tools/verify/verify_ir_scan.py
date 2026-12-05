#!/usr/bin/env python3
"""Compile test/jit/*.c at -O0/-O2/-O3 with -fverify-ir and fail on any
IR-verifier finding that is not in KNOWN (documented findings; empty).

A compile that fails (nonzero exit or timeout) without a known finding is
also a gate failure: a compile that never finished was never verified, and
the verifier itself aborts with a nonzero exit after reporting findings, so
the exit code must be checked."""
import argparse
import glob
import subprocess
import sys

# (file, stage) pairs that are real, understood findings. Currently none.
KNOWN = set()

# Files whose compile fails for pre-existing reasons unrelated to IR
# verification (the failure predates this gate, which previously never
# checked the exit code).  Each entry needs its own fix; keep this empty
# otherwise.
KNOWN_COMPILE_FAILURES = {
    # zerocc's <signal.h> handling never defines SIGBUS for this file
    # (fails identically on the base compiler, with or without -fverify-ir).
    "jit_wx_test.c",
}

def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--glob", default="test/jit/*.c",
                    help="test file glob (default: test/jit/*.c)")
    args = ap.parse_args()

    bad = 0
    n = 0
    for f in sorted(glob.glob(args.glob)):
        for opt in ("-O0", "-O2", "-O3"):
            n += 1
            try:
                r = subprocess.run(["build/bin/zerocc", "-fverify-ir", opt, "-Iinclude", "-Isrc", "-c", "-o", "/tmp/verify_ir_scan.o", f],
                                   capture_output=True, text=True, timeout=60)
            except subprocess.TimeoutExpired:
                print(f"{f} {opt}: TIMEOUT after 60s; compile was never verified")
                bad += 1
                continue
            findings = 0
            for line in r.stderr.splitlines():
                if not line.startswith("ir-verify[") or "problem(s)" in line:
                    continue
                stage = line[len("ir-verify["):line.index("]")]
                if (f.split("/")[-1], stage) in KNOWN:
                    continue
                print(f"{f} {opt}: {line}")
                findings += 1
            bad += findings
            if r.returncode != 0 and findings == 0:
                tail = (r.stderr.strip().splitlines() or ["<no stderr>"])[-1]
                if f.split("/")[-1] in KNOWN_COMPILE_FAILURES:
                    print(f"{f} {opt}: known pre-existing compile failure: {tail}")
                    continue
                print(f"{f} {opt}: compile failed (exit {r.returncode}) without an ir-verify finding: {tail}")
                bad += 1
    print(f"verify-ir scan: {n} compiles, {bad} unexpected findings")
    return 1 if bad else 0

sys.exit(main())
