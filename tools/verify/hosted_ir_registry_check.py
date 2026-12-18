#!/usr/bin/env python3
"""Hosted textual-IR registry check (Sprint 630, M1 slice 1).

tools/verify/hosted_ir_registry.tsv is the producer-facing spec table for
the HOSTED_V1 opcode subset: exposure (producer vs loader-internal), dest
class, operand kinds in syntax order, one semantics line. This check keeps
it from drifting from the two existing sources of truth:

  * the row set equals tools/verify/hosted_v1_ops.txt exactly;
  * every row is consistent with its ir_opcode_sig.h signature row:
    a registry operand never occupies a ZC_SIG_NONE slot, every
    ZC_SIG_REQ temp/label/imm slot is covered by a registry operand,
    and the dest class matches dest_class (one documented exception:
    CVTTSD2SI, whose sig class hint is FP for the source while the
    destination temp is integer);
  * operand kinds/slots come from the fixed vocabulary, exposure is
    producer|internal, semantics is non-empty;
  * the frame/ABI ops the loader synthesizes (PARAM_*, frame MOV/LEA/
    FLOAD/FSTORE/MOV_MEM, CALL_ARG) are marked internal, so producer
    text can never name a frame offset or parameter slot;
  * every ```zir example in docs/ir_text_format.md starts with the
    version header and names only producer opcodes;
  * the canonical printer (src/zero_cc/ir/zir_print.c, Sprint 631) and
    its golden test name every producer opcode, so a registry addition
    cannot land without printer + corpus coverage;
  * the M1 parity corpus (test/driver/*.zir + test/zir_parity/*.zir,
    Sprint 639) names every producer opcode, so execution coverage
    cannot silently shrink.

Exit 1 with the list of problems.
"""
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tools import find_repo_root

REPO = find_repo_root()
KINDS = {"temp", "imm", "fimm", "label", "symbol", "cc", "width", "callargs"}
SLOTS = {"src1", "src2", "label", "imm", "cond", "width", "ret"}
INTERNAL = {"MOV_MEM", "MOV", "LEA", "CALL_ARG", "PARAM_SAVE_INT",
            "PARAM_SAVE_FP", "PARAM_LOAD", "FLOAD", "FSTORE"}
DEST_CLASS = {"none": "ZC_SIGC_NONE", "int": "ZC_SIGC_INT", "fp": "ZC_SIGC_FP"}
DEST_CLASS_EXCEPTION = {"CVTTSD2SI"}  # sig hint classes the FP source


def sig_rows(repo):
    text = (repo / "src/zero_cc/ir/ir_opcode_sig.h").read_text()
    rows = {}
    for op, body in re.findall(
            r"case (OP_[A-Z0-9_]+): return \(ZcOpSig\)\{([^}]*)\};", text):
        rows[op[3:]] = [x.strip() for x in body.split(",")]
    return rows


def check(repo):
    """Run the normal checks and return (exit status, total/producer/internal counts)."""
    problems = []
    hosted = [l.strip() for l in
              (repo / "tools/verify/hosted_v1_ops.txt").read_text().splitlines()
              if l.strip() and not l.startswith("#")]
    sig = sig_rows(repo)
    rows = {}
    for lineno, line in enumerate(
            (repo / "tools/verify/hosted_ir_registry.tsv")
            .read_text().splitlines(), 1):
        if not line.strip() or line.startswith("#") or line.startswith("op\t"):
            continue
        parts = line.split("\t")
        if len(parts) != 5:
            problems.append("registry line %d: %d fields, want 5"
                            % (lineno, len(parts)))
            continue
        op, exposure, dest, operands, semantics = parts
        if op in rows:
            problems.append("registry: duplicate row %s" % op)
        rows[op] = (exposure, dest, operands, semantics)
    for op in sorted(set(hosted) - set(rows)):
        problems.append("%s is in hosted_v1_ops.txt but has no registry row" % op)
    for op in sorted(set(rows) - set(hosted)):
        problems.append("%s has a registry row but is not in hosted_v1_ops.txt" % op)
    for op, (exposure, dest, operands, semantics) in sorted(rows.items()):
        if exposure not in ("producer", "internal"):
            problems.append("%s: exposure %r, want producer|internal" % (op, exposure))
        if (op in INTERNAL) != (exposure == "internal"):
            problems.append("%s: exposure %s, want %s (frame/ABI ops are "
                            "loader-internal)" % (op, exposure,
                            "internal" if op in INTERNAL else "producer"))
        if dest not in DEST_CLASS:
            problems.append("%s: dest %r, want none|int|fp" % (op, dest))
        if not semantics.strip():
            problems.append("%s: empty semantics" % op)
        pairs = [] if operands == "-" else [p.split(":") for p in operands.split(",")]
        covered = set()
        for pair in pairs:
            if len(pair) != 2 or pair[0] not in KINDS or pair[1] not in SLOTS:
                problems.append("%s: bad operand %r" % (op, ":".join(pair)))
                continue
            covered.add(pair[1])
        row = sig.get(op)
        if row is None or len(row) != 8:
            problems.append("%s: no signature row" % op)
            continue
        slot_sig = dict(zip(("dest", "src1", "src2", "label", "imm"), row[:5]))
        if dest == "none" and slot_sig["dest"] == "ZC_SIG_REQ":
            problems.append("%s: registry dest none but sig dest is REQ" % op)
        if dest != "none" and slot_sig["dest"] == "ZC_SIG_NONE":
            problems.append("%s: registry dest %s but sig dest is NONE" % (op, dest))
        if (dest in DEST_CLASS and op not in DEST_CLASS_EXCEPTION
                and row[5] != DEST_CLASS[dest]):
            problems.append("%s: registry dest %s but sig dest_class is %s"
                            % (op, dest, row[5]))
        for slot in ("src1", "src2", "label", "imm"):
            if slot in covered and slot_sig[slot] == "ZC_SIG_NONE":
                problems.append("%s: registry operand in %s but sig slot is NONE"
                                % (op, slot))
            if slot not in covered and slot_sig[slot] == "ZC_SIG_REQ":
                problems.append("%s: sig %s is REQ but registry has no operand "
                                "for it" % (op, slot))
    spec = repo / "docs/ir_text_format.md"
    if not spec.exists():
        problems.append("docs/ir_text_format.md is missing")
    else:
        producer = {op for op, r in rows.items() if r[0] == "producer"}
        for block in re.findall(r"```zir\n(.*?)```", spec.read_text(), re.S):
            lines = [l.strip() for l in block.splitlines()
                     if l.strip() and not l.strip().startswith(";")]
            if not lines or not re.fullmatch(r"zir \d+\.\d+", lines[0]):
                problems.append("spec example does not start with 'zir MAJOR.MINOR'")
            for token in re.findall(r"\b[A-Z][A-Z0-9_]{2,}\b", block):
                if token in rows and token not in producer:
                    problems.append("spec example uses internal opcode %s" % token)
    producer = {op for op, r in rows.items() if r[0] == "producer"}
    for rel in ("src/zero_cc/ir/zir_print.c", "test/unit/zir_print_test.c",
                "src/zero_cc/ir/zir_ops.h"):
        path = repo / rel
        if not path.exists():
            problems.append("%s is missing (printer/loader, Sprints 631/634)" % rel)
            continue
        named = set(re.findall(r"\bOP_([A-Z0-9_]+)\b", path.read_text()))
        for op in sorted(producer - named):
            problems.append("%s does not name producer opcode OP_%s" % (rel, op))
    corpus = ""
    for rel in ("test/driver/fib.zir", "test/driver/mixed.zir",
                "test/zir_parity/int_ops.zir", "test/zir_parity/fp_ops.zir"):
        path = repo / rel
        if not path.exists():
            problems.append("%s is missing (M1 parity corpus, Sprint 639)" % rel)
        else:
            corpus += path.read_text() + "\n"
    for op in sorted(producer):
        if op == "LABEL":
            covered = re.search(r"(?m)^[A-Za-z_][A-Za-z0-9_]*:\s*$", corpus)
        else:
            covered = re.search(r"(?m)(?:^|\s|=)" + op + r"(?:\s|$)", corpus)
        if not covered:
            problems.append("parity corpus does not cover producer opcode %s" % op)
    if problems:
        print("hosted_ir_registry_check: %d problem(s)" % len(problems))
        for p in problems:
            print("  " + p)
        return 1, None
    counts = len(rows), len(producer), len(rows) - len(producer)
    print("hosted_ir_registry_check: %d hosted ops, registry == hosted list, "
          "all rows sig-consistent, %d producer / %d internal"
          % counts)
    return 0, counts


def main():
    status, _ = check(REPO)
    return status


if __name__ == "__main__":
    sys.exit(main())
