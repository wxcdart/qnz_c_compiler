#!/usr/bin/env python3
"""Focused tests for ir_contract_check (Sprint 747)."""
import sys, tempfile
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
import ir_contract_check as chk

def main():
    got = chk.facts()
    assert got == chk.BASELINE, (got, chk.BASELINE)
    # A duplicate macro definition is detected, not silently accepted.
    with tempfile.TemporaryDirectory() as d:
        h = Path(d) / "ir.h"
        h.write_text(chk.IR_H.read_text() + "\n#define TEMP_NONE 0\n")
        assert chk.facts(ir_h=h)["duplicate_macro_defs"] == ["REG_FLAGS", "TEMP_NONE"]
        assert chk.facts(ir_h=h) != chk.BASELINE
    print("test_ir_contract_check: ok")
    return 0

if __name__ == "__main__":
    sys.exit(main())
