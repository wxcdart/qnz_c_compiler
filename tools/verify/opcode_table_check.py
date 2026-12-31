#!/usr/bin/env python3
"""Opcode registration-completeness check, stage 1 (Sprint 346).

Every Opcode enumerator in src/zero_cc/ir/ir.h must have exactly one row in
ir_opcode_name() (the descriptor switch), and nothing else may be in that
switch:
  * each enumerator except the OP__COUNT sentinel has one `case OP_X: return "X";`
  * the name is the enumerator without the OP_ prefix
  * no case for a name that is not an enumerator, no duplicate case
  * no `default:` (so -Wswitch flags a new opcode that has no row)
  * OP__COUNT is the last enumerator
Stage 3 (Sprint 407): ir_opcode_sig.h has exactly one signature row per opcode
(`case OP_X: return (ZcOpSig){...};`, no default, nine fields since
Sprint 1532 added the payload mask), and the rows
agree with ir_opcode_class.h and the review rules:
  * an opcode flagged IR_OPF_JMP or IR_OPF_CBRANCH (except the indirect and
    label-address jumps) has a label slot of REQ or OPT
  * an UNREVIEWED row sets no mode bit beyond ZC_SIG_MODES_INTERNAL, in
    particular it is not accepted in HOSTED_V1
Sprint 560 (signature-table completion): every row is reviewed - no
UNREVIEWED or DRAFT rows and no UNSEEN slots remain, so a new opcode
must land with a reviewed signature row, not a placeholder.
Stage 2 (Sprint 405, name freeze): tools/verify/opcode_names_baseline.txt lists every
opcode name, sorted, one per line, and only grows. The text IR format is
name-based, so a name that was ever in the baseline must stay in the enum:
  * a baseline name missing from the enum is a removal or rename: error
  * an enum name missing from the baseline is a new opcode: error until
    `--update-baseline` appends it (additions only, never edits or deletes)
Exit 1 with the list of problems. Usage: python3 tools/verify/opcode_table_check.py [ir.h] (ir_opcode_names.h is read from the same directory)
"""
import re, sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tools import find_repo_root

REPO = find_repo_root()

def sig_problems(real, ir_h):
    """Stage 3: ir_opcode_sig.h rows, one per opcode, consistent with the flags."""
    out = []
    sig_path = ir_h.with_name("ir_opcode_sig.h")
    if not sig_path.exists():
        return ["ir_opcode_sig.h is missing"]
    st = re.sub(r"/\*.*?\*/", "", sig_path.read_text(), flags=re.S)
    f = re.search(r"static inline ZcOpSig ir_opcode_sig\(Opcode op\) \{(.*?)\n\}\n", st, re.S)
    if not f:
        return ["cannot find ir_opcode_sig"]
    fn = f.group(1)
    if re.search(r"\bdefault\s*:", fn):
        out.append("ir_opcode_sig has a default: (hides missing rows from -Wswitch)")
    rows = re.findall(r"case (OP_[A-Z0-9_]+): return \(ZcOpSig\)\{([^}]*)\};", fn)
    seen = {}
    fields = {}
    for c, body in rows:
        seen[c] = seen.get(c, 0) + 1
        fields[c] = [x.strip() for x in body.split(",")]
        if len(fields[c]) != 9:
            out.append("sig row %s has %d fields, want 9" % (c, len(fields[c])))
    for c, k in seen.items():
        if k > 1: out.append("duplicate sig row %s" % c)
        if c not in real: out.append("sig row for non-opcode %s" % c)
    for e in real:
        if e not in seen: out.append("opcode %s has no signature row" % e)
    cls = ir_h.with_name("ir_opcode_class.h")
    jumps = set()
    if cls.exists():
        ct = re.sub(r"/\*.*?\*/", "", cls.read_text(), flags=re.S)
        for cases, flag in re.findall(r"((?:case OP_[A-Z0-9_]+:\s*)+)return (IR_OPF_[A-Z_]+);", ct):
            if flag in ("IR_OPF_JMP", "IR_OPF_CBRANCH"):
                jumps |= set(re.findall(r"case (OP_[A-Z0-9_]+):", cases))
        jumps -= {"OP_JMP_INDIRECT", "OP_JMP_LABEL"}
    for j in sorted(jumps):
        r = fields.get(j)
        if r and len(r) == 9 and r[3] not in ("ZC_SIG_REQ", "ZC_SIG_OPT"):
            out.append("jump %s has label slot %s, want REQ or OPT" % (j, r[3]))
    hl = ir_h.parent.parent.parent.parent / "tools/verify/hosted_v1_ops.txt"
    if hl.exists():
        want = {"OP_" + l.strip() for l in hl.read_text().splitlines() if l.strip() and not l.startswith("#")}
        have = {c for c, r in fields.items() if len(r) == 9 and "ZC_SIG_MODE_HOSTED_V1" in r[7]}
        for c in sorted(want - have): out.append("%s is in hosted_v1_ops.txt but its row has no HOSTED_V1 bit" % c)
        for c in sorted(have - want): out.append("%s has the HOSTED_V1 bit but is not in hosted_v1_ops.txt" % c)
    else:
        out.append("tools/verify/hosted_v1_ops.txt is missing")
    payload_bits = {"ZC_SIG_PAYLOAD_COND", "ZC_SIG_PAYLOAD_WIDTH",
                    "ZC_SIG_PAYLOAD_ALIAS", "ZC_SIG_PAYLOAD_CALL",
                    "ZC_SIG_PAYLOAD_IMM64"}
    for c, r in fields.items():
        if len(r) != 9:
            continue
        for tok in (t.strip() for t in r[8].split("|")):
            if tok != "0" and tok not in payload_bits:
                out.append("sig row %s payload %r is not 0 or a ZC_SIG_PAYLOAD_* bit" % (c, tok))
        if r[6] == "ZC_SIG_UNREVIEWED" and r[7] != "ZC_SIG_MODES_INTERNAL":
            out.append("unreviewed row %s sets modes %s, want only ZC_SIG_MODES_INTERNAL" % (c, r[7]))
        if r[6] in ("ZC_SIG_UNREVIEWED", "ZC_SIG_DRAFT"):
            out.append("sig row %s is %s; Sprint 560 completed the table, "
                       "new opcodes need a reviewed row" % (c, r[6][7:]))
        for k, slot in enumerate(("dest", "src1", "src2", "label", "imm")):
            if r[k] == "ZC_SIG_UNSEEN":
                out.append("sig row %s has UNSEEN %s slot; classify it" % (c, slot))
    return out

def check(path, base_path, *, update_baseline=False):
    """Run the normal checks and return (exit status, validated opcode count)."""
    text = path.read_text()
    names_path = path.with_name("ir_opcode_names.h")
    names_text = names_path.read_text() if names_path.exists() else text
    m = re.search(r"typedef enum \{\s*/\* Data Movement.*?\} Opcode;", text, re.S)
    if not m:
        print("opcode_table_check: cannot find the Opcode enum"); return 2, None
    body = re.sub(r"/\*.*?\*/", "", m.group(0), flags=re.S)
    body = re.sub(r"//[^\n]*", "", body)
    enums = re.findall(r"\b(OP_[A-Z0-9_]+)\s*(?:=\s*[^,\n}]+)?\s*(?=,|\n\s*\})", body)
    f = re.search(r"static inline const char\* ir_opcode_name\(Opcode op\) \{(.*?)\n\}\n", names_text, re.S)
    if not f:
        print("opcode_table_check: cannot find ir_opcode_name"); return 2, None
    fn = re.sub(r"/\*.*?\*/", "", f.group(1), flags=re.S)
    cases = re.findall(r'case (OP_[A-Z0-9_]+): return "([^"]*)";', fn)
    problems = []
    if not enums or enums[-1] != "OP__COUNT":
        problems.append("OP__COUNT must be the last enumerator")
    real = [e for e in enums if e != "OP__COUNT"]
    seen = {}
    for c, n in cases:
        seen[c] = seen.get(c, 0) + 1
        if n != c[3:]:
            problems.append("name mismatch: %s returns \"%s\"" % (c, n))
    for c, k in seen.items():
        if k > 1: problems.append("duplicate case %s" % c)
        if c not in real: problems.append("case for non-opcode %s" % c)
    for e in real:
        if e not in seen: problems.append("opcode %s has no name row" % e)
    if re.search(r"\bdefault\s*:", fn):
        problems.append("ir_opcode_name has a default: (hides missing rows from -Wswitch)")
    problems += sig_problems(real, path)
    names = sorted(e[3:] for e in real)
    if update_baseline:
        old = base_path.read_text().split() if base_path.exists() else []
        gone = [n for n in old if n not in names]
        if gone:
            print("opcode_table_check: refusing to update, removed or renamed: " + ", ".join(gone)); return 1, None
        base_path.write_text("\n".join(sorted(set(old) | set(names))) + "\n")
        print("opcode_table_check: baseline now has %d names" % len(set(old) | set(names))); return 0, None
    if base_path.exists():
        base = base_path.read_text().split()
        for n in base:
            if n not in names:
                problems.append("baseline name %s is gone from the enum (removed or renamed; the text IR format is name-based)" % n)
        for n in names:
            if n not in base:
                problems.append("opcode %s is not in opcode_names_baseline.txt (run: python3 tools/verify/opcode_table_check.py --update-baseline)" % n)
    else:
        problems.append("tools/verify/opcode_names_baseline.txt is missing")
    if problems:
        print("opcode_table_check: %d problem(s)" % len(problems))
        for p in problems: print("  " + p)
        return 1, None
    print("opcode_table_check: %d opcodes, all have one name row, all in the frozen name baseline, all have a signature row" % len(real))
    return 0, len(real)


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    path = Path(args[0]) if args else REPO / "src/zero_cc/ir/ir.h"
    status, _ = check(path, REPO / "tools/verify/opcode_names_baseline.txt",
                      update_baseline="--update-baseline" in sys.argv)
    return status


if __name__ == "__main__":
    sys.exit(main())
