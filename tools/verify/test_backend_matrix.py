#!/usr/bin/env python3
"""Focused tests for backend_matrix (Sprint 748)."""
import sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
import backend_matrix as bm

def main():
    m = bm.matrix()
    assert set(m) == {"x86-64", "aarch64", "aarch32", "riscv64", "riscv32"}
    assert all("core" in v for v in m.values())
    assert "avx512" in m["x86-64"] and "avx512" not in m["aarch64"]
    assert "sve" in m["aarch64"] and "sve" not in m["x86-64"]
    assert m["riscv32"] >= m["riscv64"]  # inheritance
    assert bm.render(m).count("\n") == 8
    print("test_backend_matrix: ok")
    return 0

if __name__ == "__main__":
    sys.exit(main())
