#!/usr/bin/env python3
"""Generate src/zero_cc/ir/ir_opcode_sig.h from tools/verify/opcode_usage.txt.

The usage file records, per opcode, how the compiler's own lowering filled
each Instr operand over the test corpus (see its header).  This script turns
that evidence into one signature row per opcode:
  slot rules  NONE (never set when seen), REQ (always set), OPT (both), UNSEEN
              (label and imm are never NONE: 0 is a legal value)
  review      CORPUS (seen 3+ times), DRAFT (seen 1-2 times), UNREVIEWED (never seen)
  modes       INTERNAL and AOT_FULL for every opcode. WARNING: since Sprint 408 the table has hand edits
              and since Sprint 410 HOSTED_V1 bits (tools/verify/hosted_v1_ops.txt); do not rerun this script over it.
              (the frozen scalar core is chosen in a later sprint)
This is the first-draft generator: once rows are edited by hand, do not rerun it
(it would overwrite them). tools/verify/opcode_table_check.py checks
the table, not this script.  Usage: python3 tools/verify/gen_opcode_sig.py
"""
from pathlib import Path
REPO = Path(__file__).resolve().parent.parent.parent

def slot(cnt, seen):
    if seen == 0: return "ZC_SIG_UNSEEN" if cnt == 0 else "ZC_SIG_NONE"
    return "ZC_SIG_REQ" if seen == cnt else "ZC_SIG_OPT"

def main():
    rows = []
    for l in (REPO / "tools/verify/opcode_usage.txt").read_text().splitlines():
        if l.startswith("#") or not l.strip(): continue
        n, cnt, d, s1, s2, lb, im, fl, sd, ev, flags = l.split()
        cnt, d, s1, s2, lb, im, fl, sd = map(int, (cnt, d, s1, s2, lb, im, fl, sd))
        dest, src1, src2 = slot(cnt, d), slot(cnt, s1), slot(cnt, s2)
        # label 0 and imm 0 are legal values, so "never set" is not evidence that
        # the field is unused: these two slots are never NONE, only REQ/OPT/UNSEEN.
        label = "ZC_SIG_REQ" if cnt and lb == cnt else ("ZC_SIG_OPT" if lb else "ZC_SIG_UNSEEN")
        imm = "ZC_SIG_REQ" if cnt and im == cnt else ("ZC_SIG_OPT" if im else "ZC_SIG_UNSEEN")
        # A direct jump or conditional branch (IR_OPF_JMP / IR_OPF_CBRANCH) names its
        # target in label_idx by definition, whether or not the corpus used it.
        if (int(flags) & 0x18000000) and n not in ("JMP_INDIRECT", "JMP_LABEL") and label == "ZC_SIG_UNSEEN":
            label = "ZC_SIG_REQ"
        if dest != "ZC_SIG_REQ": cls = "ZC_SIGC_NONE"
        else: cls = "ZC_SIGC_VEC" if sd else ("ZC_SIGC_FP" if fl else "ZC_SIGC_INT")
        rev = "ZC_SIG_UNREVIEWED" if cnt == 0 else ("ZC_SIG_CORPUS" if cnt >= 3 else "ZC_SIG_DRAFT")
        width_ops = {"ADD", "SUB", "MUL", "DIV", "MOD", "AND", "OR", "XOR",
                     "SHL", "SHR", "SAR", "NEG", "NOT", "CMP", "CMP_ZERO",
                     "CALL", "CALL_ARG", "CALL_RANGE", "ASM", "ASM_ARG",
                     "OVF_TRAP", "ASAN_CHECK", "JCOND"}
        alias_ops = {"CALL", "DEREF", "LOAD_BYTE", "LOAD_16", "LOAD_32",
                     "STORE_BYTE", "STORE_16", "STORE_32", "STORE_64",
                     "VLOADSS", "VLOADSD", "VSTORESS", "VSTORESD",
                     "FLOAD", "FSTORE", "VLOADSS_RAW", "VSTORESS_RAW"}
        bits = []
        if n in width_ops:
            bits.append("ZC_SIG_PAYLOAD_WIDTH")
        if n in alias_ops:
            bits.append("ZC_SIG_PAYLOAD_ALIAS")
        if n == "CALL":
            bits.append("ZC_SIG_PAYLOAD_CALL")
        payload = " | ".join(bits) if bits else "0"
        rows.append("        case OP_%s: return (ZcOpSig){%s, %s, %s, %s, %s, %s, %s, ZC_SIG_MODES_INTERNAL, %s};" %
                    (n, dest, src1, src2, label, imm, cls, rev, payload))
    hdr = '''#ifndef ZERO_CC_IR_OPCODE_SIG_H
#define ZERO_CC_IR_OPCODE_SIG_H

/* Opcode signature rows (Sprint 407, V2 of the hosted-verifier plan): one
 * `case` per Opcode in ir.h, no default so -Wswitch flags a new opcode with no
 * row.  Included by ir_verify.c.  Generated as a first draft by
 * tools/verify/gen_opcode_sig.py from tools/verify/opcode_usage.txt (how the
 * lowering filled each operand over the test corpus); edit rows by hand as they
 * are reviewed.  tools/verify/opcode_table_check.py checks the table.
 *
 * Slot rules: NONE = the temp field must be TEMP_NONE, REQ = always set, OPT =
 * either, UNSEEN = no evidence yet.  Label and imm are never NONE (0 is a legal
 * value).  The class is a hint for the destination of rows whose dest is REQ
 * (int, fp, vec), not a checked rule yet. */

typedef enum { ZC_SIG_UNSEEN = 0, ZC_SIG_NONE, ZC_SIG_REQ, ZC_SIG_OPT } ZcSigSlot;
typedef enum { ZC_SIGC_NONE = 0, ZC_SIGC_INT, ZC_SIGC_FP, ZC_SIGC_VEC } ZcSigClass;
typedef enum { ZC_SIG_UNREVIEWED = 0, ZC_SIG_DRAFT, ZC_SIG_CORPUS, ZC_SIG_HAND } ZcSigReview;
#define ZC_SIG_MODES_INTERNAL 0x3u   /* INTERNAL | AOT_FULL; HOSTED_V1 is bit 0x4, unused so far */
#define ZC_SIG_MODE_HOSTED_V1 0x4u
#define ZC_SIG_PAYLOAD_COND  0x01u
#define ZC_SIG_PAYLOAD_WIDTH 0x02u
#define ZC_SIG_PAYLOAD_ALIAS 0x04u
#define ZC_SIG_PAYLOAD_CALL  0x08u
#define ZC_SIG_PAYLOAD_IMM64 0x10u

typedef struct {
    uint8_t dest, src1, src2, label, imm;
    uint8_t dest_class;
    uint8_t review;
    uint8_t modes;
    uint8_t payload;
} ZcOpSig;

static inline ZcOpSig ir_opcode_sig(Opcode op) {
    switch (op) {
'''
    ftr = '''        case OP__COUNT: break;
    }
    return (ZcOpSig){0};
}

#endif
'''
    (REPO / "src/zero_cc/ir/ir_opcode_sig.h").write_text(hdr + "\n".join(rows) + "\n" + ftr)
    print("wrote %d rows" % len(rows))

if __name__ == "__main__":
    main()
