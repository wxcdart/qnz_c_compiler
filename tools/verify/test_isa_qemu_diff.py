#!/usr/bin/env python3
"""Sprint 986 fixture: isa_qemu_diff shard merge determinism.

Worker results arriving in any completion order must merge into the
exact serial output: ISA sections in request order, fixtures sorted,
counts per ISA. Run directly or via make check-claims.
"""
import random
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
from tools.verify.isa_qemu_diff import merge_results

ISAS = ["aarch64", "riscv64"]
TESTS = ["01_a.c", "02_b.c", "03_c.c"]
RESULTS = [
    ("aarch64", "01_a.c", "ok", "  ok         01_a.c rc=0"),
    ("aarch64", "02_b.c", "mismatch", "  MISMATCH   02_b.c zc=<1> ref=<0>"),
    ("aarch64", "03_c.c", "skip", "  skip(isa)  03_c.c"),
    ("riscv64", "01_a.c", "timeout", "  TIMEOUT    01_a.c"),
    ("riscv64", "02_b.c", "build-fail", "  BUILD-FAIL 02_b.c (boom)"),
    ("riscv64", "03_c.c", "ok", "  ok         03_c.c rc=0"),
]


def main():
    lines, counts = merge_results(ISAS, TESTS, RESULTS)
    assert counts["aarch64"] == {"ok": 1, "mismatch": 1, "timeout": 0,
                                  "build-fail": 0}, counts
    assert counts["riscv64"] == {"ok": 1, "mismatch": 0, "timeout": 1,
                                  "build-fail": 1}, counts
    body = [l for l in lines if l.startswith("  ") and "tests)" not in l]
    assert body == [r[3] for r in RESULTS], body
    # Any completion order merges identically.
    for seed in range(20):
        shuffled = RESULTS[:]
        random.Random(seed).shuffle(shuffled)
        lines2, counts2 = merge_results(ISAS, TESTS, shuffled)
        assert lines2 == lines and counts2 == counts, seed
    print("test_isa_qemu_diff: merge determinism ok (21 orders)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
