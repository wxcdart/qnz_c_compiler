#!/usr/bin/env python3
"""Joint 12.1 aggregate representation differential gate (Sprint 1523).

Runs test/jit/joint12_repr_corpus.c under GCC (reference) and zerocc
AOT + JIT at -O0..-O3, diffing exit code and stdout. The corpus drives
record/union values through every producer form in
docs/joint-12-value-repr-inventory.md across size classes and leaf
mixes; a representation disagreement between producer and consumer
shows up as a FAIL line or a crash in exactly one configuration.
"""
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
from tools import find_repo_root  # noqa: E402

ROOT = find_repo_root()
CORPUS = ROOT / "test" / "jit" / "joint12_repr_corpus.c"
ZEROCC = ROOT / "build" / "bin" / "zerocc"


def run(cmd, timeout=120):
    try:
        p = subprocess.run(cmd, capture_output=True, text=True,
                           timeout=timeout)
        return p.returncode, p.stdout, p.stderr
    except subprocess.TimeoutExpired:
        return -999, "", "timeout"


def main():
    gcc = os.environ.get("JOINT12_GCC") or shutil.which("gcc-15") \
        or shutil.which("gcc")
    if not gcc:
        print("joint12_repr_diff: no gcc reference found", file=sys.stderr)
        return 1
    if not ZEROCC.exists():
        print("joint12_repr_diff: build/bin/zerocc missing; build first",
              file=sys.stderr)
        return 1
    failures = 0
    runs = 0
    with tempfile.TemporaryDirectory(prefix="joint12-") as td:
        ref_bin = str(Path(td) / "ref")
        rc, out, err = run([gcc, "-std=gnu11", "-O2", "-o", ref_bin,
                            str(CORPUS)])
        if rc != 0:
            print(f"joint12_repr_diff: gcc reference build failed\n{err}")
            return 1
        ref = run([ref_bin])[:2]
        if ref[0] != 0:
            print(f"joint12_repr_diff: gcc reference itself fails {ref}")
            return 1
        for level in (0, 1, 2, 3):
            for mode in ("aot", "jit"):
                runs += 1
                if mode == "aot":
                    exe = str(Path(td) / f"z{level}")
                    rc, out, err = run([str(ZEROCC), f"-O{level}",
                                        str(CORPUS), "-o", exe])
                    got = run([exe])[:2] if rc == 0 else (rc, out)
                    detail = err
                else:
                    rc, out, err = run([str(ZEROCC), "--run",
                                        f"-O{level}", str(CORPUS)])
                    got = (rc, out)
                    detail = err
                if got != ref:
                    failures += 1
                    print(f"FAIL -O{level} {mode}: got rc={got[0]} "
                          f"out={got[1]!r} want rc={ref[0]} "
                          f"out={ref[1]!r} {detail.strip()[:200]}")
    print(f"joint12_repr_diff: {runs - failures}/{runs} runs match gcc")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
