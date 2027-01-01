#!/usr/bin/env python3
"""Machine-checkable IR contract inventory (Sprint 747).

Quantifies the structural IR contracts Walter flagged and ratchets them:
any drift from BASELINE fails, so a fix (or a regression) must update the
baseline in the same commit. Structural items are layout/encoding facts
that need a redesign to change; cleanup items are stale comments and
duplicate definitions that a comment pass can remove.

Usage: python3 tools/verify/ir_contract_check.py [--json]
"""
import json, re, sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tools import find_repo_root

REPO = find_repo_root()
IR_H = REPO / "src/zero_cc/ir/ir.h"
IR_C = REPO / "src/zero_cc/ir/ir.c"
VERIFY_C = REPO / "src/zero_cc/ir/ir_verify.c"
VERIFY_H = REPO / "src/zero_cc/ir/ir_verify.h"
SIG_H = REPO / "src/zero_cc/ir/ir_opcode_sig.h"
ZIR_H = REPO / "src/zero_cc/ir/zir_print.h"

# Ratchet baseline: exact current facts. Update only with the change
# that moves a fact, and say in the commit which class it belongs to.
BASELINE = {
    # structural
    "opcode_count": 545,
    "instr_packed_bytes": 39,
    "instr_field_count": 16,
    "temp_field_bits": 32,
    "temp_tag_cap": None,  # Sprint 1527 (Joint 6): table grows, no cap
    "temp_type_ref": True,  # Sprint 1527 (Joint 6): ZcTypeRef API boundary
    "reg_flags_value": 1,
    "flags_none_value": 255,
    "reg_flags_distinct_from_none": True,  # Sprint 1506 (Joint 6.2): REG_FLAGS != FLAGS_NONE
    "zir_symbol_qualifiers": True,         # Sprint 1505 (Joint 6.1): ZcZirBinding + ZcZirVisibility
    "pseudo_ops": ["OP_ASM_ARG", "OP_ASM_LABEL", "OP_CALL_ARG",
                   "OP_CALL_FPSLOT", "OP_CALL_RANGE"],
    # Sprint 1532 (Joint 6): payload mask on ZcOpSig. Before: 545 rows,
    # 0 payload declarations, call payload contained only by HOSTED_V1's
    # both-must-be-0 rule. After: OP_CALL alone declares the call payload
    # and AOT_FULL enforces containment (ZC_V_PAYLOAD); the undeclared
    # count only moves down as later slices populate cond/width/alias/
    # imm64 bits. Sprint 1536 populated the alias bit on 17 rows (undeclared
    # 544 -> 528). Sprint 1538 populated the width bit on 23 rows (OP_CALL
    # already declared, so undeclared 528 -> 506).
    "payload_schema_bits": 5,
    "payload_width_ops": ["OP_ADD", "OP_AND", "OP_ASAN_CHECK", "OP_ASM",
                          "OP_ASM_ARG", "OP_CALL", "OP_CALL_ARG",
                          "OP_CALL_RANGE", "OP_CMP", "OP_CMP_ZERO", "OP_DIV",
                          "OP_JCOND", "OP_MOD", "OP_MUL", "OP_NEG", "OP_NOT",
                          "OP_OR", "OP_OVF_TRAP", "OP_SAR", "OP_SHL",
                          "OP_SHR", "OP_SUB", "OP_XOR"],
    "payload_call_ops": ["OP_CALL"],
    "payload_alias_ops": ["OP_CALL", "OP_DEREF", "OP_FLOAD", "OP_FSTORE",
                          "OP_LOAD_16", "OP_LOAD_32", "OP_LOAD_BYTE",
                          "OP_STORE_16", "OP_STORE_32", "OP_STORE_64",
                          "OP_STORE_BYTE", "OP_VLOADSD", "OP_VLOADSS",
                          "OP_VLOADSS_RAW", "OP_VSTORESD", "OP_VSTORESS",
                          "OP_VSTORESS_RAW"],
    "payload_enforced_aot_full": True,
    "payload_undeclared_ops": 506,
    "verifier_adjacency_refs": 5,  # pseudo ops named in ir_verify.c
    # cleanup (stale claims; Sprint 746 & Sprint 1506 cleared all stale comments)
    "stale_opcode_comment": None,
    "stale_instr_bytes_comment": None,
    "stale_temp_none_comments": 0,
    "duplicate_macro_defs": [],
}

FIELD_BYTES = {"uint8_t": 1, "int8_t": 1, "uint16_t": 2, "int16_t": 2,
               "uint32_t": 4, "int32_t": 4, "uint64_t": 8, "int64_t": 8}


def facts(ir_h=IR_H, ir_c=IR_C, verify_c=VERIFY_C, zir_h=ZIR_H,
          verify_h=VERIFY_H, sig_h=SIG_H):
    h = ir_h.read_text()
    c = ir_c.read_text()
    v = verify_c.read_text()
    z = zir_h.read_text() if zir_h.exists() else ""
    vh = verify_h.read_text() if verify_h.exists() else ""
    sig = sig_h.read_text() if sig_h.exists() else ""
    sig_rows = re.findall(r"case (OP_[A-Z0-9_]+): return \(ZcOpSig\)\{([^}]*)\};", sig)
    payload_declared = [op for op, body in sig_rows
                        if len(body.split(",")) == 9 and "ZC_SIG_PAYLOAD_" in body.split(",")[8]]
    enum = re.search(r"typedef enum \{(.*?)\n\} Opcode;", h, re.S)
    body_enum = re.sub(r"/\*.*?\*/", "", enum.group(1), flags=re.S) if enum else ""
    ops = re.findall(r"\b(OP_[A-Z0-9_]+)\b", body_enum)
    ops = [o for o in ops if o != "OP__COUNT"]
    body = re.search(r"typedef struct __attribute__\(\(packed\)\) \{(.*?)\n\} Instr;", h, re.S)
    fields = re.findall(r"^\s+(\w+_t)\s+(\w+);", body.group(1), re.M) if body else []
    macros = re.findall(r"^#define\s+([A-Z0-9_]+)\s", h, re.M)
    dup = sorted({m for m in macros if macros.count(m) > 1})
    pseudo = sorted(o for o in ops if o in BASELINE["pseudo_ops"])
    def grab(pat, text, cast=int):
        m = re.search(pat, text)
        return cast(m.group(1)) if m else None
    reg_flags = grab(r"#define\s+REG_FLAGS\s+(\d+)", h)
    flags_none_raw = grab(r"#define\s+FLAGS_NONE\s+(0x[0-9A-Fa-f]+|\d+)", h, str)
    flags_none = int(flags_none_raw, 0) if flags_none_raw else 0xFF
    return {
        "opcode_count": len(ops),
        "instr_packed_bytes": sum(FIELD_BYTES[t] for t, _ in fields),
        "instr_field_count": len(fields),
        "temp_field_bits": 8 * FIELD_BYTES[dict((n, t) for t, n in fields)["temp_dest"]],
        "temp_tag_cap": grab(r"ids >= (\d+) have no tag", h),
        "temp_type_ref": ("typedef uint8_t ZcTypeRef;" in h
                          and "ZcTypeRef zc_temp_tag" in h),
        "reg_flags_value": reg_flags,
        "flags_none_value": flags_none,
        "reg_flags_distinct_from_none": (reg_flags is not None and reg_flags != 0 and reg_flags != flags_none),
        "zir_symbol_qualifiers": ("ZcZirBinding" in z and "ZcZirVisibility" in z),
        "pseudo_ops": pseudo,
        "payload_schema_bits": len(re.findall(r"#define\s+ZC_SIG_PAYLOAD_\w+", sig)),
        "payload_width_ops": sorted(op for op, body in sig_rows
                                    if len(body.split(",")) == 9
                                    and "ZC_SIG_PAYLOAD_WIDTH" in body.split(",")[8]),
        "payload_call_ops": sorted(op for op, body in sig_rows
                                   if len(body.split(",")) == 9
                                   and "ZC_SIG_PAYLOAD_CALL" in body.split(",")[8]),
        "payload_alias_ops": sorted(op for op, body in sig_rows
                                    if len(body.split(",")) == 9
                                    and "ZC_SIG_PAYLOAD_ALIAS" in body.split(",")[8]),
        "payload_enforced_aot_full": ("ZC_V_PAYLOAD" in vh and "ZC_V_PAYLOAD" in v),
        "payload_undeclared_ops": len(sig_rows) - len(payload_declared),
        "verifier_adjacency_refs": sum(1 for o in pseudo if o in v),
        "stale_opcode_comment": grab(r"Opcode definitions - (\d+) opcodes", h),
        "stale_instr_bytes_comment": grab(r"Instruction structure - (\d+) bytes", h),
        "stale_temp_none_comments": len(re.findall(r"TEMP_NONE \(0xFFFF\)", h)),
        "duplicate_macro_defs": dup,
    }


def main():
    got = facts()
    if "--json" in sys.argv:
        print(json.dumps(got, indent=2, sort_keys=True))
    problems = []
    for k, want in BASELINE.items():
        if got.get(k) != want:
            problems.append("%s: baseline %r, found %r" % (k, want, got.get(k)))
    for k in sorted(got):
        print("%-28s %r" % (k, got[k]))
    if problems:
        print("ir_contract_check: contract drift (update BASELINE with the change):")
        for p in problems:
            print("  " + p)
        return 1
    print("ir_contract_check: %d contracts at baseline" % len(BASELINE))
    return 0


if __name__ == "__main__":
    sys.exit(main())
