#!/usr/bin/env python3
"""Compile test/jit/*.c at -O0/-O2/-O3 with -fverify-ir and fail on any
IR-verifier finding that is not in KNOWN (documented findings; empty).

A compile that fails (nonzero exit or timeout) without a known finding is
also a gate failure: a compile that never finished was never verified, and
the verifier itself aborts with a nonzero exit after reporting findings, so
the exit code must be checked.

Sprint 528: the scan runs --jobs compiles in parallel (default: CPU count)
with a private object path per job, scheduled largest-file-first so the
heavy TUs (exe_test/jit_wx_test/regalloc_test preprocess to ~15k lines)
start immediately instead of tailing one shard.  The per-compile timeout
is --timeout seconds (default 180): the old sequential 60s budget turned
shard contention on those three files into nine false failures (each at
-O0/-O2/-O3) on a board where every one of the nine verifies clean."""
import argparse
import concurrent.futures
import glob
import os
import subprocess
import sys
import tempfile

# These lowering fixtures live in the five-ISA execution corpus, not in
# test/jit. Include them in the default strict AOT sweep so their producer
# shapes are directly checked even if no native fixture matches the idiom.
DEFAULT_GLOB = "test/jit/*.c"
STRICT_AOT_FIXTURES = (
    "test/isa_qemu/89_fib_one_edge.c",
    "test/isa_qemu/90_scalar_reduce.c",
    "test/isa_qemu/92_unsigned_hash_mix.c",
    "test/isa_qemu/93_byte_zero_branch.c",
    "test/isa_qemu/94_signed_comparator.c",
    "test/isa_qemu/96_scalar_matmul_nest.c",
    "test/isa_qemu/97_struct_conditional_addr.c",
    "test/isa_qemu/100_struct_scalar_refusals.c",
    "test/isa_qemu/101_adjacent_spill.c",
    "test/isa_qemu/103_scan_cursor.c",
    "test/driver/matmul_packed_kernel.c",
    "test/driver/matmul_quad_kernel.c",
)

# (file, stage) pairs that are real, understood findings. Currently none.
KNOWN = set()

# Files whose compile fails for pre-existing reasons unrelated to IR
# verification (the failure predates this gate, which previously never
# checked the exit code).  Each entry needs its own fix; keep this empty
# otherwise.
KNOWN_COMPILE_FAILURES = set()


def scan_one(job):
    f, opt, timeout, mode = job
    fd, obj = tempfile.mkstemp(prefix="verify_ir_scan_", suffix=".o")
    os.close(fd)
    try:
        try:
            env = dict(os.environ)
            if mode != "internal":
                env["ZC_VERIFY_IR_MODE"] = mode
            r = subprocess.run(["build/bin/zerocc", "-fverify-ir", opt, "-Iinclude", "-Isrc",
                                "-c", "-o", obj, f],
                               capture_output=True, text=True, timeout=timeout, env=env)
        except subprocess.TimeoutExpired:
            return (f, opt, [f"{f} {opt}: TIMEOUT after {timeout}s; compile was never verified"], 1, 0)
        notes = sum(1 for l in r.stderr.splitlines() if l.startswith("ir-verify-note["))
        lines = []
        findings = 0
        for line in r.stderr.splitlines():
            if not line.startswith("ir-verify[") or "problem(s)" in line:
                continue
            stage = line[len("ir-verify["):line.index("]")]
            if (f.split("/")[-1], stage) in KNOWN:
                continue
            lines.append(f"{f} {opt}: {line}")
            findings += 1
        bad = findings
        if r.returncode != 0 and findings == 0:
            tail = (r.stderr.strip().splitlines() or ["<no stderr>"])[-1]
            if f.split("/")[-1] in KNOWN_COMPILE_FAILURES:
                lines.append(f"{f} {opt}: known pre-existing compile failure: {tail}")
            else:
                lines.append(f"{f} {opt}: compile failed (exit {r.returncode}) "
                             f"without an ir-verify finding: {tail}")
                bad += 1
        return (f, opt, lines, bad, notes)
    finally:
        try:
            os.unlink(obj)
        except OSError:
            pass


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--glob", default=DEFAULT_GLOB,
                    help="test file glob (default: test/jit/*.c)")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 1,
                    help="parallel compiles (default: CPU count)")
    ap.add_argument("--timeout", type=int, default=180,
                    help="per-compile timeout in seconds (default: 180)")
    ap.add_argument("--mode", choices=("internal", "aot", "hosted"), default="internal",
                    help="verifier mode (default: internal; aot = AOT_FULL, "
                         "operand-shape/call/width checks on top of internal)")
    args = ap.parse_args()

    # Largest first: file size is the cost proxy that keeps one shard
    # from inheriting every heavy TU.
    files = glob.glob(args.glob)
    if args.mode == "aot" and args.glob == DEFAULT_GLOB:
        files.extend(STRICT_AOT_FIXTURES)
    files.sort(key=lambda f: -os.path.getsize(f))
    jobs = [(f, opt, args.timeout, args.mode) for f in files for opt in ("-O0", "-O2", "-O3")]
    bad = 0
    notes = 0
    results = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=max(1, args.jobs)) as pool:
        for result in pool.map(scan_one, jobs):
            results.append(result)
    for _f, _opt, lines, job_bad, job_notes in sorted(results):
        for line in lines:
            print(line)
        bad += job_bad
        notes += job_notes
    print(f"verify-ir scan ({args.mode}): {len(jobs)} compiles, {bad} unexpected findings, "
          f"{notes} flow-analysis fallback notes")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
