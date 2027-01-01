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
        assert chk.facts(ir_h=h)["duplicate_macro_defs"] == ["TEMP_NONE"]
        assert chk.facts(ir_h=h) != chk.BASELINE
        # Colliding REG_FLAGS with FLAGS_NONE is caught by the contract ratchet.
        h2 = Path(d) / "ir_collide.h"
        h2.write_text(chk.IR_H.read_text().replace("#define REG_FLAGS  1", "#define REG_FLAGS 255"))
        assert chk.facts(ir_h=h2)["reg_flags_distinct_from_none"] is False
        assert chk.facts(ir_h=h2) != chk.BASELINE
        # Sprint 1532: dropping OP_CALL's payload declaration, or the
        # AOT_FULL enforcement, moves the ratchet.
        sg = Path(d) / "ir_opcode_sig.h"
        sg.write_text(chk.SIG_H.read_text().replace(
            " | ZC_SIG_PAYLOAD_CALL", ""))
        assert chk.facts(sig_h=sg)["payload_call_ops"] == []
        assert chk.facts(sig_h=sg)["payload_undeclared_ops"] == 292
        assert chk.facts(sig_h=sg) != chk.BASELINE
        # Sprint 1536: dropping every alias declaration moves the ratchet
        # (7 alias-only rows become undeclared; the other 10 also carry
        # COND/WIDTH/CALL/IMM64).
        sg.write_text(chk.SIG_H.read_text()
                      .replace(" | ZC_SIG_PAYLOAD_ALIAS", "")
                      .replace("ZC_SIG_PAYLOAD_ALIAS | ", "")
                      .replace(", ZC_SIG_PAYLOAD_ALIAS};", ", 0};"))
        assert chk.facts(sig_h=sg)["payload_alias_ops"] == []
        assert chk.facts(sig_h=sg)["payload_undeclared_ops"] == 299
        assert chk.facts(sig_h=sg) != chk.BASELINE
        # Sprint 1538: dropping every width declaration moves the ratchet
        # (5 width-only rows become undeclared).
        sg.write_text(chk.SIG_H.read_text()
                      .replace("ZC_SIG_PAYLOAD_WIDTH | ", "")
                      .replace(" | ZC_SIG_PAYLOAD_WIDTH", "")
                      .replace(", ZC_SIG_PAYLOAD_WIDTH};", ", 0};"))
        assert chk.facts(sig_h=sg)["payload_width_ops"] == []
        assert chk.facts(sig_h=sg)["payload_undeclared_ops"] == 297
        assert chk.facts(sig_h=sg) != chk.BASELINE
        # Sprint 1539: dropping every cond declaration moves the ratchet
        # (140 cond-only rows become undeclared).
        sg.write_text(chk.SIG_H.read_text()
                      .replace("ZC_SIG_PAYLOAD_COND | ", "")
                      .replace(", ZC_SIG_PAYLOAD_COND};", ", 0};"))
        assert chk.facts(sig_h=sg)["payload_cond_ops"] == []
        assert chk.facts(sig_h=sg)["payload_undeclared_ops"] == 432
        assert chk.facts(sig_h=sg) != chk.BASELINE
        # Sprint 1540: dropping every imm64 declaration moves the ratchet
        # back to 344 (52 imm64-only rows become undeclared; Sprint 1591
        # shifted every derived count here by one).
        sg.write_text(chk.SIG_H.read_text()
                      .replace(" | ZC_SIG_PAYLOAD_IMM64", "")
                      .replace(", ZC_SIG_PAYLOAD_IMM64};", ", 0};"))
        assert chk.facts(sig_h=sg)["payload_imm64_ops"] == []
        assert chk.facts(sig_h=sg)["payload_undeclared_ops"] == 344
        assert chk.facts(sig_h=sg) != chk.BASELINE
        vc = Path(d) / "ir_verify.c"
        vc.write_text(chk.VERIFY_C.read_text().replace("ZC_V_PAYLOAD", "ZC_V_IMM_RANGE"))
        assert chk.facts(verify_c=vc)["payload_enforced_aot_full"] is False
        assert chk.facts(verify_c=vc) != chk.BASELINE
        # Sprint 1541: re-allowing the legacy 0xFE flags sentinel trips the ratchet.
        vc2 = Path(d) / "ir_verify_0xfe.c"
        vc2.write_text(chk.VERIFY_C.read_text().replace(
            "f == FLAGS_NONE;", "f == FLAGS_NONE || f == 0xFE;"))
        assert chk.facts(verify_c=vc2)["flags_legacy_0xfe_allowed"] is True
        assert chk.facts(verify_c=vc2) != chk.BASELINE
    print("test_ir_contract_check: ok")
    return 0

if __name__ == "__main__":
    sys.exit(main())
