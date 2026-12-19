#!/usr/bin/env python3
"""
Type-tag verifier (Sprint 118, type-system hardening #1, slice 1).

ZeroCC's IR is untyped: type flows through side channels (C99 width marks on
defining instructions, last_expr_is_float / last_expr_is_128 producer
flags, OP_OVF_TRAP check-width metadata).  Sprint 118 stamps every
lowered temp with the semantic type of its AST node (the frontend's
verdict) in a per-temp tag table, so those conventions become CHECKABLE
invariants instead of things enforced by memory.

This gate compiles the test corpus with zerocc -dump-ir and cross-checks
the backend's type conventions against the frontend's tags:

  I1  width-mark <-> tag: an instruction's C99 width mark (w in {1,2,4,8}
      signed, {9,10,12,16} unsigned) must agree with the dest temp's tag
      (class + width).  Exotic bit-field marks (w not in that set) skip.
  I2  OP_OVF_TRAP: check width in {4,8}; the checked temp's tag must be a
      SIGNED int of exactly that width. op code [ovf=0/1/2] (ADD/SUB/MUL,
      v1): the immediately-preceding instruction must be an unmarked
      ADD/SUB/MUL on the same temp (emission contract + clean-value
      invariant: the ALU op is never width-marked so the raw 64-bit result
      reaches the check). op code [ovf=3/4/5] (Sprint 166 follow-on:
      div-zero / rem-zero / shift-count): PRE-op check - the trap must sit
      immediately before its guarded DIV/MOD/SHL/SHR/SAR and check that op's
      src2 (the divisor/count temp). For [ovf=5] the count tag may be a
      signed int NARROWER than the check width (int count on a long shift);
      for [ovf=3/4] the divisor tag must match the check width exactly.
  I3  FP ops: value operands/dests of FP-producing ops must carry FLOAT
      tags (and conversions must go the right direction).
  I4  128-bit ops: *128 ops define/require int128/uint128 tags; 64-bit
      views (TRUNC/LO/HI) and 64<->128 extends carry width-8 int tags.
  I5  SEXT8/16/32 / ZEXT8/16/32: dest tag must be int/uint of the
      matching width.
  I6  tag <-> defining op: a FLOAT-tagged temp must not be defined by an
      integer op (and vice versa) - the Sprint 115l esz / Sprint 113
      vector-lane bug class.
  I7  OP_COND_SET: 0/1 result - a tagged dest must be int-family.
  I8  unsigned DIV/MOD (the [u] cond mark): a tagged dest must be UINT.
  I9  (slice 2) unmarked narrow-op population (coverage stat, no
      failures): UNmarked narrow-class ALU ops (ADD/SUB/MUL/DIV/MOD/
      AND/OR/XOR/NOT/NEG/SHL/SHR/SAR/ADD_IMM/SUB_IMM/INC/DEC) whose
      dest is tagged int/uint of width 1/2/4, classified by how the
      value is canonicalized: (a) OVF-adjacent - a same-temp
      OP_OVF_TRAP follows, the tag drives a deferred extend after the
      check (the slot-steal case); (b) pre-canonicalized - a same-temp
      in-place SEXTn/ZEXTn of matching direction and width follows
      (compound-assign / narrow-local-store pattern); (c) otherwise -
      left raw by design, canonicalized by the narrow load/store
      discipline (loads re-extend, stores truncate or 64-bit-slot
      values are re-extended on the next load). The stat keeps the
      population visible; (a) and (b) are the arrangements codegen
      acts on directly.
  I10 (slice 3) address-form aggregates: a temp tagged complex/vector
      holds a POINTER to the value's {re,im} / lane storage, never a
      scalar value - so it must never be the dest of a scalar FP or
      128-bit value op (those would treat the aggregate as one scalar,
      the Sprint 115l complex-esz / 113 vector-lane bug class). The
      complex/vector tag also carries the element size the frontend
      resolved (float complex = 4, double complex = 8, vector lane =
      1/2/4/8/16), so the esz side channel is now a checkable tag.

  FP retention pilot (Sprint 754, report only): at final scalar FP
      add/sub/mul/div source slots, count producer-attested user temp IDs
      that still have a tag and report eligible IDs without a final tag.
      This compares IDs, not value lifetimes; it does not change the gate.

A tag that disagrees with its producer is a violation. Missing I1/I2 tags
are split into IDs outside the tag table, producer-backed losses, and
unattributed user temps (including optimizer-generated or untyped temps).
Only a loss backed by a tag snapshot after temp compaction fails the gate.
This does not attribute gaps that already existed at the snapshot.

Usage:
  python3 tools/verify/type_tag_verifier.py --verify-all
  python3 tools/verify/type_tag_verifier.py --verify-all --levels 0 2 3
  python3 tools/verify/type_tag_verifier.py --ci --jobs 4
  python3 tools/type_tag_verifier.py --file test/jit/float_ops.c

--ci is the strict gate (Sprint 534): the full sweep corpus (test/jit,
test/aot, test/licm, test/inline_audit minus host-API embedding tests,
plus test/san under -fsanitize=undefined) and the pinned CI_CASES extras,
at -O0/-O2/-O3.  A compile failure, timeout, producer flag/tag mismatch
(the in-compiler "type-tag check:" line), missing tag dump, or verifier
violation all fail the gate; nothing is skipped silently.  --verify-all
keeps the exploratory behavior (compile failures are SKIP lines) for
local investigation.
"""
import sys
import tempfile
from collections import Counter
from pathlib import Path

# Make the tools package importable so we can use find_repo_root.
sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
from tools import find_repo_root

import argparse
import glob
import os
import re
import subprocess
import sys

ROOT = find_repo_root()
ZEROCC = os.path.join(ROOT, "build", "bin", "zerocc")
SWEEP_CORPUS = ["test/jit", "test/aot", "test/licm", "test/inline_audit"]
SAN_DIR = "test/san"
# Pinned extras beyond the sweep corpus (isa_qemu shapes); the corpus
# dirs above already cover the rest of this list's historical sample.
CI_CASES = [("test/jit/tag_driven_codegen.c", False),
            ("test/jit/int128_arith.c", False),
            ("test/jit/float_arithmetic.c", False),
            ("test/jit/float_complex_extabi.c", False),
            ("test/jit/bitfield_sroa_test.c", False),
            ("test/jit/signed_shr_assign.c", False),
            ("test/jit/licm_hoist_placement_test.c", False),
            ("test/jit/sccp_nonlocal_goto_label_test.c", False),
            ("test/isa_qemu/44_promote_locals.c", False),
            ("test/isa_qemu/45_use_at_distance.c", False),
            ("test/isa_qemu/46_bool_normalize.c", False),
            ("test/isa_qemu/47_va_arg_complex.c", False),
            ("test/isa_qemu/62_loop_idiom_proof.c", False),
            ("test/san/san_ok_tagdriven.c", True),
            ("test/san/san_trap_add.c", True),
            ("test/san/san_ok_divshift.c", True)]

IR_LINE = re.compile(r"^\s*(\d+):\s+(\S+)\s*(.*)$")
FN_LINE = re.compile(r"^=== IR for function '(.+)' ===\s*$")
TAG_LINE = re.compile(r"^# temp tags:\s*(.*)$")
PRODUCER_LINE = re.compile(r"^# producer temp IDs for '(.+)':((?: [0-9]+)*)$")
TAG_ITEM = re.compile(r"r(\d+)=([a-z0-9_]+)(?:,(\d+))?\b")
WIDTH_ANN = re.compile(r"\[w=(\d+)\]")
UNSIGNED_ANN = re.compile(r"\[u\]")
FLAGS_ANN = re.compile(r"\[flags_out=.*$")
OVF_OP_ANN = re.compile(r"\[ovf=(\d+)\]")
# Sprint 166 follow-on: OVF_TRAP op codes that are PRE-op checks, and the
# guarded op(s) each one must immediately precede (its src2 = divisor/count).
OVF_PREOP_GUARD = {3: ("DIV",), 4: ("MOD",), 5: ("SHL", "SHR", "SAR")}
REG_TOKEN = re.compile(r"\b(?:r|xmm)(\d+)\b")
FIRST_REG = re.compile(r"^(?:r|xmm)(\d+)")
FP_RETENTION_OPS = frozenset((
    "FADD", "FSUB", "FMUL", "FDIV",
    "VADDSS", "VSUBSS", "VMULSS", "VDIVSS",
    "VADDSD", "VSUBSD", "VMULSD", "VDIVSD",
))
FP_RETENTION_ARGS = re.compile(r"xmm[0-9]+, xmm([0-9]+), xmm([0-9]+)")
REPORT_TAG_ITEM = re.compile(r"r([0-9]+)=(?:[a-z0-9_]+|\?)(?:,[0-9]+)?")


# --- opcode operand semantics (from ir.h / the emitters) -------------------

# op: (dest_kind, [src kinds]) where kind in
#   F=FLOAT value, I=any int/ptr value, S=128 value, A=address (int/ptr),
#   C=shift count (int), -=no operand, X=anything (copy-neutral).
# dest/src kind None = no check.  Only temps >= 16 (user temps) are checked;
# untagged temps are coverage stats, not failures (except where noted).
FP_VALUE_OPS = {
    "FADD": ("F", ["F", "F"]), "FSUB": ("F", ["F", "F"]),
    "FMUL": ("F", ["F", "F"]), "FDIV": ("F", ["F", "F"]),
    "FMOV": ("F", ["F"]), "FMOV_IMM": ("F", []), "FLOAD": ("F", ["A"]),
    "VADDSS": ("F", ["F", "F"]), "VSUBSS": ("F", ["F", "F"]),
    "VMULSS": ("F", ["F", "F"]), "VDIVSS": ("F", ["F", "F"]),
    "VADDSD": ("F", ["F", "F"]), "VSUBSD": ("F", ["F", "F"]),
    "VMULSD": ("F", ["F", "F"]), "VDIVSD": ("F", ["F", "F"]),
    "VMOV": ("F", ["F"]), "VMOVSS": ("F", ["F"]), "VMOVSD": ("F", ["F"]),
    "VLOAD": ("F", ["A"]), "VLOADSS": ("F", ["A"]), "VLOADSD": ("F", ["A"]),
    "VLOADSS_RAW": ("F", ["A"]),
    "VCVT_SI2SS": ("F", ["I"]), "VCVT_SI2SD": ("F", ["I"]),
    "CVTSI2SD": ("F", ["I"]),
    "CVTSS2SD": ("F", ["F"]), "CVTSD2SS": ("F", ["F"]),
    "CVTTSD2SS": ("F", ["F"]),
    "VCMPSS": (None, ["F", "F"]), "VCMPSD": (None, ["F", "F"]),
}
# int-producing FP conversions (dest must be int, src must be float)
FP_TO_INT_OPS = {"CVTTSD2SI": "F", "VCVT_SS2SI": "F", "VCVT_SD2SI": "F"}
# FP stores: (addr, value)
FP_STORE_OPS = {
    "FSTORE": None, "VSTORE": None, "VSTORESS": None, "VSTORESD": None,
    "VSTORESS_RAW": None,
}

# 128-bit ops: dest kind S, src kinds
OPS128 = {
    "ADD128": ("S", ["S", "S"]), "SUB128": ("S", ["S", "S"]),
    "MUL128": ("S", ["S", "S"]), "AND128": ("S", ["S", "S"]),
    "OR128": ("S", ["S", "S"]), "XOR128": ("S", ["S", "S"]),
    "NOT128": ("S", ["S"]), "NEG128": ("S", ["S"]),
    "MOV128": ("S", ["S"]), "MOV128_IMM": ("S", []),
    "LOAD128": ("S", ["A"]), "CMP128": (None, ["S", "S"]),
    "SHL128": ("S", ["S", "C"]), "SHR128": ("S", ["S", "C"]),
    "SAR128": ("S", ["S", "C"]),
    "ZEXT64_128": ("S", ["I"]), "SEXT64_128": ("S", ["I"]),
    "TRUNC128_64": ("I", ["S"]), "LO128": ("I", ["S"]), "HI128": ("I", ["S"]),
    "MK128": ("S", ["I", "I"]),
}
OP_STORE128 = "STORE128"  # (value=S, addr=A)

# SEXTn/ZEXTn: width in bytes from the op name (IN-PLACE on the printed reg)
EXTEND_OPS = {
    "SEXT8": (1, True), "SEXT16": (2, True), "SEXT32": (4, True),
    "ZEXT8": (1, False), "ZEXT16": (2, False), "ZEXT32": (4, False),
}

# Slice 2: the ops codegen canonicalizes via the tag gap-fill when no
# C99 width mark is present (mirrors zc_op_can_define_narrow_int in ir.h).
NARROW_ALU_OPS = {
    "ADD", "SUB", "MUL", "DIV", "MOD", "AND", "OR", "XOR", "NOT", "NEG",
    "SHL", "SHR", "SAR", "ADD_IMM", "SUB_IMM", "INC", "DEC",
}

# Integer ops that DEFINE a value (for I6: a FLOAT-tagged temp must not be
# defined by one; MOV/MOV_REG/LEA/LOAD are deliberately excluded - they are
# copy/address/neutral, and float locals load through FLOAD).
INT_DEF_OPS = {
    "ADD", "SUB", "MUL", "DIV", "MOD", "AND", "OR", "XOR", "NOT", "NEG",
    "INC", "DEC", "ADD_IMM", "SUB_IMM", "SHL", "SHR", "SAR",
    "SEXT8", "SEXT16", "SEXT32", "ZEXT8", "ZEXT16", "ZEXT32",
    "CMP", "CMP_ZERO", "COND_SET", "LOAD_16", "LOAD_32", "LOAD_BYTE",
    "DEREF", "MOV_GLOBAL", "MOV_IMM",
}
# FP ops that DEFINE a FLOAT value (for I6 the other direction)
FP_DEF_OPS = set(FP_VALUE_OPS) - set(FP_TO_INT_OPS) - {"VCMPSS", "VCMPSD"}

# Mark encodings: w in 1,2,4,8 = signed N-bit; w in 9,10,12,16 = unsigned.
MARK_SIGNED = {1: 1, 2: 2, 4: 4, 8: 8}
MARK_UNSIGNED = {9: 1, 10: 2, 12: 4, 16: 8}

# Ops whose FIRST register token in the dump is NOT a destination (it is a
# source/condition operand): I6's "defined by" mapping must skip them.
NO_DEST_OPS = {
    "CMP", "CMP_ZERO", "CMP128", "VCMPSS", "VCMPSD",
    "JE", "JNE", "JL", "JLE", "JG", "JCOND", "JMP", "JMP_LABEL",
    "JMP_INDIRECT",
    "FSTORE", "VSTORE", "VSTORESS", "VSTORESD", "VSTORESS_RAW",
    "STORE_16", "STORE_32", "STORE_64", "STORE_BYTE", "STORE128",
    "MOV_MEM", "PUSH", "SETJMP", "LONGJMP", "NONLOCAL_GOTO", "OVF_TRAP",
}

# I10 (slice 3): ops that write a SCALAR FP or 128-bit VALUE to their dest.
# A complex/vector temp is address-form (a pointer to {re,im}/lane storage),
# so it must never be the dest of one - that would treat the aggregate as a
# single scalar value (the Sprint 115l / 113 bug class).
SCALAR_FP128_OPS = {op for op, (dk, _) in FP_VALUE_OPS.items() if dk == "F"}
SCALAR_FP128_OPS |= {op for op, (dk, _) in OPS128.items() if dk == "S"}


def parse_dump(text):
    """Parse -dump-ir stderr into [(fn, instrs, tags)] where instrs is
    [(idx, op, rest, width_mark, unsigned_div)] and tags is {id: (cls, wb)}."""
    fns = []
    cur = None
    pending = None
    report_pending = None
    for line in text.splitlines():
        m = PRODUCER_LINE.match(line)
        if m:
            pending = (m.group(1), frozenset(map(int, m.group(2).split())))
            report_pending = pending
            continue
        if line.startswith("# producer temp IDs"):
            report_pending = None
        m = FN_LINE.match(line)
        if m:
            name = m.group(1)
            provenance = pending[1] if pending and pending[0] == name else None
            pending = None
            report_ids = report_pending[1] if report_pending and report_pending[0] == name else None
            if report_ids is not None and any(not 16 <= t < 65535 for t in report_ids):
                report_ids = None
            report_pending = None
            cur = {"fn": name, "ins": [], "tags": {}, "producer_tags": provenance,
                   "fp_report_producer": report_ids, "fp_report_final": set()}
            fns.append(cur)
            continue
        if cur is None:
            continue
        m = TAG_LINE.match(line)
        if m:
            if cur["fp_report_final"] is not None:
                items = [REPORT_TAG_ITEM.fullmatch(t) for t in m.group(1).split()]
                if any(t is None for t in items):
                    cur["fp_report_final"] = None
                else:
                    cur["fp_report_final"].update(int(t.group(1)) for t in items)
            for t in TAG_ITEM.finditer(m.group(1)):
                cur["tags"][int(t.group(1))] = (t.group(2),
                                                int(t.group(3) or 0))
            continue
        if line.startswith("=== Allocated Intervals"):
            continue
        m = IR_LINE.match(line)
        if not m:
            continue
        idx, op, rest = int(m.group(1)), m.group(2), m.group(3)
        wm = WIDTH_ANN.search(rest)
        ud = bool(UNSIGNED_ANN.search(rest))
        cur["ins"].append((idx, op, rest,
                           int(wm.group(1)) if wm else 0, ud))
    return fns


def cls_of(tag):
    return tag[0] if tag else None


def is_int_family(cls):
    return cls in ("int", "uint")


def is_128(cls):
    return cls in ("int128", "uint128")


def count_missing_tag(stats, check, temp, producer_tags):
    """Only a previously tagged, still-used ID is evidence of tag loss."""
    stats[f"{check}_untagged"] += 1
    if temp is None or not 16 <= temp < 65536:  # vregs.h / ir.c tag table
        kind = "untracked"
    elif producer_tags is not None and temp in producer_tags:
        kind = "lost"
    else:
        kind = "unattributed"
    stats[f"{check}_{kind}"] += 1
    return kind == "lost"


def check_function(fn, ins, tags, stats, producer_tags=None):
    v = []
    by_idx = {i[0]: i for i in ins}

    for idx, op, rest, wmark, udiv in ins:
        # Strip the flag annotations so their r0 markers are not scanned as
        # temp operands; FP temps are printed as xmm<N>, int temps as r<N>.
        body = FLAGS_ANN.split(rest, 1)[0].strip()
        dest = None
        srcs = []
        if op not in NO_DEST_OPS:
            dm = FIRST_REG.match(body)
            if dm:
                dest = int(dm.group(1))
            srcs = [int(x) for x in REG_TOKEN.findall(body)]
            # dest may also appear in the src list (dump prints it first)
            if dest is not None and srcs and srcs[0] == dest:
                srcs = srcs[1:]
        else:
            srcs = [int(x) for x in REG_TOKEN.findall(body)]

        # --- I1: width mark <-> tag -----------------------------------
        if wmark and op != "OVF_TRAP" and dest is not None:
            nbytes = MARK_SIGNED.get(wmark) if wmark < 8 else \
                MARK_UNSIGNED.get(wmark)
            signed = wmark < 8
            if nbytes is not None:
                stats["i1_marks"] += 1
                tag = tags.get(dest)
                if tag is None:
                    if count_missing_tag(stats, "i1", dest, producer_tags):
                        v.append(f"I1 r{dest}: producer tag lost before final width check")
                else:
                    want_cls = "int" if signed else "uint"
                    if cls_of(tag) != want_cls or tag[1] != nbytes:
                        v.append("I1 r%d: mark w=%d (%s %dB) but tag=%s,%d"
                                 % (dest, wmark, want_cls, nbytes,
                                    tag[0], tag[1]))

        # --- I2: OVF_TRAP ---------------------------------------------
        if op == "OVF_TRAP":
            stats["i2_traps"] += 1
            cw = wmark
            t = srcs[0] if srcs else dest
            tag = tags.get(t) if t is not None else None
            om = OVF_OP_ANN.search(rest)
            ovf = int(om.group(1)) if om else 0
            if cw not in (4, 8):
                v.append("I2 r%s: OVF_TRAP check width %d not in {4,8}"
                         % (t, cw))
            elif tag is None:
                if count_missing_tag(stats, "i2", t, producer_tags):
                    v.append(f"I2 r{t}: producer tag lost before final trap check")
            elif ovf == 5:
                # Shift-count: the checked temp is the COUNT - its type is
                # the (integer-promoted) count expression, which may be
                # narrower than the shifted operand (int count on a long
                # shift) - so any signed-int width is valid, not just cw.
                if cls_of(tag) != "int":
                    v.append("I2 r%s: OVF_TRAP [ovf=5] count tag=%s,%d "
                             "(must be a signed int)"
                             % (t, tag[0], tag[1]))
            elif ovf in (6, 7, 8, 9):
                # UBSan checks (Sprint 266): null ptr, ptr overflow, vla bound, bool
                pass
            elif cls_of(tag) != "int" or tag[1] != cw:
                v.append("I2 r%s: OVF_TRAP width %d but tag=%s,%d "
                         "(must be signed int of the check width)"
                         % (t, cw, tag[0], tag[1]))
            if ovf in (3, 4, 5):
                # Sprint 166 follow-on: div-zero / rem-zero / shift-count
                # checks are PRE-op: the trap sits immediately before the
                # guarded DIV/MOD/SHL/SHR/SAR and checks its src2
                # (divisor/count). The checked temp's own value is tested,
                # so no ADD/SUB/MUL adjacency is required.
                nxt = by_idx.get(idx + 1)
                want = OVF_PREOP_GUARD.get(ovf)
                if nxt is None or nxt[1] not in want or nxt[0] != idx + 1:
                    v.append("I2 r%s: OVF_TRAP [ovf=%d] not immediately "
                             "before its guarded op %s (got %s)"
                             % (t, ovf, "/".join(want),
                                nxt[1] if nxt else "<none>"))
                else:
                    ns = re.findall(r"\br(\d+)\b", nxt[2].split("[", 1)[0])
                    if len(ns) >= 3 and int(ns[2]) != t:
                        v.append("I2 r%s: OVF_TRAP [ovf=%d] temp != "
                                 "guarded op's src2 r%s"
                                 % (t, ovf, ns[2]))
            elif ovf in (6, 7, 8, 9):
                # Sprint 266 UBSan standalone checks: null ptr, ptr overflow, vla bound, bool
                pass
            else:
                prev = by_idx.get(idx - 1)
                if prev is None or prev[1] not in ("ADD", "SUB", "MUL") \
                        or prev[0] + 1 != idx:
                    v.append("I2 r%s: OVF_TRAP not immediately after an "
                             "ADD/SUB/MUL (got %s)"
                             % (t, prev[1] if prev else "<none>"))
                elif prev[3] != 0:
                    v.append("I2 r%s: checked ALU op is width-marked (w=%d) - "
                             "clean-value invariant broken"
                             % (t, prev[3]))
                elif prev[1] in ("ADD", "SUB", "MUL"):
                    pm = re.match(r"^r(\d+),?", prev[2])
                    if pm and int(pm.group(1)) != t:
                        v.append("I2 r%s: OVF_TRAP temp != ALU dest r%s"
                                 % (t, pm.group(1)))

        # --- I3: FP ops -------------------------------------------------
        if op in FP_VALUE_OPS:
            dk, sk = FP_VALUE_OPS[op]
            if dk == "F" and dest is not None:
                tag = tags.get(dest)
                if tag is not None and cls_of(tag) != "float":
                    v.append("I3 %s r%d: FP dest tagged %s,%d"
                             % (op, dest, tag[0], tag[1]))
            for s, kind in zip(srcs, sk):
                if kind == "F":
                    tag = tags.get(s)
                    if tag is not None and cls_of(tag) != "float":
                        v.append("I3 %s r%d: FP src tagged %s,%d"
                                 % (op, s, tag[0], tag[1]))
                elif kind == "I":
                    tag = tags.get(s)
                    if tag is not None and not is_int_family(cls_of(tag)):
                        v.append("I3 %s r%d: int src tagged %s,%d"
                                 % (op, s, tag[0], tag[1]))
        if op in FP_TO_INT_OPS and dest is not None:
            tag = tags.get(dest)
            if tag is not None and not is_int_family(cls_of(tag)):
                v.append("I3 %s r%d: int dest tagged %s,%d"
                         % (op, dest, tag[0], tag[1]))
            if srcs:
                tag = tags.get(srcs[0])
                if tag is not None and cls_of(tag) != "float":
                    v.append("I3 %s r%d: float src tagged %s,%d"
                             % (op, srcs[0], tag[0], tag[1]))
        if op in FP_STORE_OPS:
            vm = re.search(r"xmm(\d+)", body)
            if vm:
                tag = tags.get(int(vm.group(1)))
                if tag is not None and cls_of(tag) != "float":
                    v.append("I3 %s r%d: FP value src tagged %s,%d"
                             % (op, int(vm.group(1)), tag[0], tag[1]))

        # --- I4: 128-bit ops --------------------------------------------
        if op in OPS128:
            dk, sk = OPS128[op]
            if dk == "S" and dest is not None:
                tag = tags.get(dest)
                if tag is not None and not is_128(cls_of(tag)):
                    v.append("I4 %s r%d: 128 dest tagged %s"
                             % (op, dest, tag[0]))
            elif dk == "I" and dest is not None:
                tag = tags.get(dest)
                if tag is not None and not is_int_family(cls_of(tag)):
                    v.append("I4 %s r%d: int dest tagged %s,%d"
                             % (op, dest, tag[0], tag[1]))
            for s, kind in zip(srcs, sk):
                if kind == "S":
                    tag = tags.get(s)
                    if tag is not None and not is_128(cls_of(tag)):
                        v.append("I4 %s r%d: 128 src tagged %s"
                                 % (op, s, tag[0]))
                elif kind == "I":
                    tag = tags.get(s)
                    if tag is not None and not is_int_family(cls_of(tag)):
                        v.append("I4 %s r%d: int src tagged %s,%d"
                                 % (op, s, tag[0], tag[1]))
                elif kind == "C":
                    tag = tags.get(s)
                    if tag is not None and not is_int_family(cls_of(tag)):
                        v.append("I4 %s r%d: shift count tagged %s"
                                 % (op, s, tag[0]))
        if op == OP_STORE128 and len(srcs) >= 2:
            # dump: STORE128 [r<addr>], r<val> -> value is the 2nd reg
            tag = tags.get(srcs[1])
            if tag is not None and not is_128(cls_of(tag)):
                v.append("I4 STORE128 r%d: 128 value tagged %s"
                         % (srcs[1], tag[0]))

        # --- I5: SEXTn / ZEXTn (IN-PLACE on the printed reg) -------------
        # The printed reg is temp_src1: the value temp, extended in place.
        # Its tag is the C type of the value BEFORE the in-place op.  Any
        # int-family width is legal in place: tag width == n is the normal
        # N-bit value, tag width > n is a deliberate narrowing conversion
        # (return truncation, param narrowing, bit-field reduction), and
        # tag width < n is a mathematical no-op (the value is already
        # sign/zero-extended to 64 bits by its producer).  The violation
        # is a CLASS mismatch: a float/128/ptr value through an integer
        # extend op.
        if op in EXTEND_OPS:
            nbytes, signed = EXTEND_OPS[op]
            t = dest  # parser: first reg of an in-place op
            tag = tags.get(t) if t is not None else None
            if tag is not None:
                if not is_int_family(cls_of(tag)):
                    v.append("I5 %s r%d: dest tagged %s (want int/uint)"
                             % (op, t, tag[0]))

        # --- I7: COND_SET -------------------------------------------------
        if op == "COND_SET" and dest is not None:
            tag = tags.get(dest)
            if tag is not None and not is_int_family(cls_of(tag)):
                v.append("I7 r%d: COND_SET dest tagged %s (want int 0/1)"
                         % (dest, tag[0]))

        # --- I8: unsigned DIV/MOD ------------------------------------------
        if udiv and op in ("DIV", "MOD") and dest is not None:
            tag = tags.get(dest)
            if tag is not None and cls_of(tag) != "uint":
                v.append("I8 r%d: unsigned DIV/MOD dest tagged %s (want uint)"
                         % (dest, tag[0]))

        # --- I9: unmarked narrow-op population (coverage stat, slice 2) -----
        # No failures: unmarked narrow-class ALU ops on a narrow tagged dest
        # are left unextended by codegen except the OVF-adjacent deferral;
        # the stat keeps the population and its canonicalization arrangements
        # visible (mirrors the slice-2 extend rule in ir.h).
        if (op in NARROW_ALU_OPS and not wmark and dest is not None):
            tag = tags.get(dest)
            if tag is not None and is_int_family(cls_of(tag)) \
                    and tag[1] in (1, 2, 4):
                nxt = by_idx.get(idx + 1)
                nxt_op = nxt[1] if nxt else None
                m = FIRST_REG.search(FLAGS_ANN.split(nxt[2], 1)[0]) \
                    if nxt else None
                same_temp = bool(m) and int(m.group(1)) == dest
                if nxt_op == "OVF_TRAP" and same_temp:
                    stats["i9_deferred"] += 1
                elif nxt_op in EXTEND_OPS and same_temp and \
                        EXTEND_OPS[nxt_op][0] == tag[1] and \
                        (EXTEND_OPS[nxt_op][1] == (cls_of(tag) == "int")):
                    stats["i9_precan"] += 1
                else:
                    stats["i9_discipline"] += 1

        # --- I10: address-form aggregates (slice 3) -------------------------
        # A complex/vector temp holds a pointer to the value's {re,im}/lane
        # storage, never a scalar value. It must never be the dest of a
        # scalar FP/128 value op (that would treat the aggregate as one
        # scalar - the Sprint 115l esz / 113 vector-lane bug class).
        if dest is not None and op in SCALAR_FP128_OPS:
            tag = tags.get(dest)
            if tag is not None and cls_of(tag) in ("complex", "vector"):
                v.append("I10 r%d: %s temp is dest of scalar %s (address-"
                         "form, not a scalar value)"
                         % (dest, cls_of(tag), op))

    # --- I6: tag <-> defining op -------------------------------------------
    defined_by = {}
    for idx, op, rest, wmark, udiv in ins:
        if op in NO_DEST_OPS:
            continue
        body = FLAGS_ANN.split(rest, 1)[0].strip()
        dm = FIRST_REG.match(body)
        if dm:
            d = int(dm.group(1))
            defined_by.setdefault(d, []).append(op)
    for tid, ops in defined_by.items():
        tag = tags.get(tid)
        if tag is None:
            continue
        cls = cls_of(tag)
        for op in ops:
            if cls == "float" and op in INT_DEF_OPS:
                v.append("I6 r%d: float temp defined by %s" % (tid, op))
            elif (is_int_family(cls) or is_128(cls)) and op in FP_DEF_OPS:
                v.append("I6 r%d: %s temp defined by FP op %s"
                         % (tid, cls, op))
    return v


def fp_tag_retention(fn):
    """Report same-ID retention only, counting live printed source slots."""
    producer = fn["fp_report_producer"]
    final = fn["fp_report_final"]
    counts = Counter()
    findings = []
    for idx, op, rest, _, _ in fn["ins"]:
        if op not in FP_RETENTION_OPS:
            continue
        args = FP_RETENTION_ARGS.fullmatch(FLAGS_ANN.split(rest, 1)[0].strip())
        if args is None:
            counts["unparsed"] += 1
            continue
        for slot, t in enumerate(map(int, args.groups()), 1):
            # The runtime table has 65536 cells; 65535 is TEMP_NONE.
            if not 16 <= t < 65535:
                counts["out_of_range"] += 1
            elif producer is None or final is None:
                counts["unverified"] += 1
            elif t not in producer:
                counts["unattested"] += 1
            else:
                counts["eligible"] += 1
                if t in final:
                    counts["retained"] += 1
                else:
                    counts["absent"] += 1
                    findings.append(f"{fn['fn']} #{idx} {op} src{slot} xmm{t}: "
                                    "producer-tagged ID has no final tag")
    return counts, findings


def run_one(src, level, zero_san, timeout=60, strict=False):
    with tempfile.TemporaryDirectory(prefix="zc-tag-") as tmp:
        cmd = [ZEROCC, "-dump-ir", "-O%d" % level, "-Iinclude", "-Isrc", src,
               "-c", "-o", os.path.join(tmp, "check.o")]
        if zero_san:
            cmd.insert(1, "-fsanitize=undefined")
        env = dict(os.environ, ZC_DUMP_TYPE_TAG_PROVENANCE="1")
        out = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout, env=env)
    if out.returncode != 0:
        raise RuntimeError("compile failed rc=%d: %s"
                           % (out.returncode, out.stderr[-300:]))
    fns = parse_dump(out.stderr)
    if strict:
        mismatch = next((l for l in out.stderr.splitlines() if l.startswith("type-tag check:")), None)
        if mismatch:
            raise RuntimeError(mismatch)
        if not any(f["tags"] for f in fns):
            raise RuntimeError("compiler emitted no tagged functions")
        if any(f["producer_tags"] is None for f in fns):
            raise RuntimeError("compiler omitted a function's producer-tag snapshot")
    return fns


def _is_embedding_test(path):
    """Return True for host-API embedding tests that link zerocc internals."""
    try:
        with open(path, encoding="utf-8", errors="replace") as fh:
            return bool(re.search(r'#include\s+"(zero_cc\.h|zero_cc/)',
                                  fh.read()))
    except OSError:
        return False


def sweep_files():
    """Full sweep corpus: corpus dirs minus embedding tests, plus san."""
    files = []
    for d in SWEEP_CORPUS:
        files += [(f, False) for f in
                  sorted(glob.glob(os.path.join(ROOT, d, "*.c")))
                  if not _is_embedding_test(f)]
    files += [(f, True) for f in
              sorted(glob.glob(os.path.join(ROOT, SAN_DIR, "*.c")))]
    return files


def _empty_stats():
    return {"i1_marks": 0, "i1_untagged": 0,
            "i1_untracked": 0, "i1_unattributed": 0, "i1_lost": 0,
            "i2_traps": 0, "i2_untagged": 0,
            "i2_untracked": 0, "i2_unattributed": 0, "i2_lost": 0,
            "i9_deferred": 0, "i9_precan": 0, "i9_discipline": 0,
            "i10_cxvec": 0, "fns": 0, "tags": 0}


def _check_one(task):
    """One (src, level, zero_san, timeout, strict) compile+check.

    Returns (src, level, zero_san, error, violations, stats, fp_counts, fp_findings); error is
    the compile/strict failure text or None."""
    src, level, zero_san, timeout, strict = task
    stats = _empty_stats()
    try:
        fns = run_one(src, level, zero_san, timeout, strict=strict)
    except (RuntimeError, subprocess.TimeoutExpired) as e:
        return (src, level, zero_san, str(e), [], stats, Counter(), [])
    fviol = []
    fp_counts = Counter()
    fp_findings = []
    for fn in fns:
        counts, findings = fp_tag_retention(fn)
        fp_counts.update(counts)
        fp_findings.extend(findings)
        stats["fns"] += 1
        stats["tags"] += len(fn["tags"])
        stats["i10_cxvec"] += sum(1 for t in fn["tags"].values()
                                  if t[0] in ("complex", "vector"))
        fviol += check_function(fn["fn"], fn["ins"], fn["tags"], stats,
                                producer_tags=fn["producer_tags"])
    return (src, level, zero_san, None, fviol, stats, fp_counts, fp_findings)


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[1])
    mode = ap.add_mutually_exclusive_group()
    mode.add_argument("--verify-all", action="store_true")
    mode.add_argument("--file")
    mode.add_argument("--ci", action="store_true",
                      help="strict full-corpus gate (Sprint 534)")
    ap.add_argument("--levels", default="0 2 3",
                    help="space-separated -O levels (default: 0 2 3)")
    ap.add_argument("--timeout", type=int, default=60)
    ap.add_argument("--jobs", type=int, default=1,
                    help="parallel compiles (default: 1)")
    args = ap.parse_args()

    if not os.path.exists(ZEROCC):
        sys.exit("build/bin/zerocc missing - run `make all` first")
    levels = [int(x) for x in args.levels.split()]
    if args.ci and (levels != [0, 2, 3] or args.timeout < 1):
        ap.error("--ci requires -O0, -O2 and -O3 and a positive timeout")
    if args.jobs < 1:
        ap.error("--jobs must be positive")

    if args.file:
        files = [(args.file, False)]
    elif args.ci:
        files = sweep_files()
        seen = {os.path.abspath(f) for f, _ in files}
        files += [(f, s) for f, s in CI_CASES
                  if os.path.abspath(os.path.join(ROOT, f)) not in seen]
    elif args.verify_all:
        files = sweep_files()
    else:
        ap.print_help()
        return 1

    tasks = [(src, level, zero_san, args.timeout, args.ci)
             for src, zero_san in files for level in levels]
    if args.jobs > 1:
        from concurrent.futures import ThreadPoolExecutor
        with ThreadPoolExecutor(max_workers=args.jobs) as pool:
            results = list(pool.map(_check_one, tasks))
    else:
        results = [_check_one(t) for t in tasks]

    stats = _empty_stats()
    total_v = 0
    failed = 0
    unverified = 0
    skipped = 0
    fp_by_level = {level: Counter() for level in levels}
    for src, level, zero_san, error, fviol, one, fp_counts, fp_findings in results:
        fp_total = fp_by_level[level]
        fp_total["attempted"] += 1
        for k in stats:
            stats[k] += one[k]
        if error is not None:
            if args.ci:
                unverified += 1
            else:
                skipped += 1
            print("%s %s -O%d%s: %s"
                  % ("FAIL" if args.ci else "SKIP", src, level,
                     " +san" if zero_san else "", error), flush=True)
            continue
        fp_total["observed"] += 1
        fp_total.update(fp_counts)
        for finding in fp_findings:
            print(f"FP retention REPORT {os.path.relpath(src, ROOT)} -O{level}"
                  f"{' +san' if zero_san else ''}: {finding}")
        if fviol:
            failed += 1
            total_v += len(fviol)
            print("FAIL %s -O%d%s (%d):" % (src, level,
                                             " +san" if zero_san else "",
                                             len(fviol)), flush=True)
            for msg in fviol[:12]:
                print("   %s" % msg)
            if len(fviol) > 12:
                print("   ... and %d more" % (len(fviol) - 12))
    print("type-tag verifier: %d files x levels %s | %d functions, "
          "%d tagged temps, %d marks checked (%d untagged), "
          "%d OVF_TRAPs (%d untagged) | I9 unmarked narrow ops: %d "
          "OVF-deferred, %d pre-canonicalized, %d load/store-discipline | "
          "I10 complex/vector temps: %d | %d skipped"
          % (len(files), levels, stats["fns"], stats["tags"],
             stats["i1_marks"], stats["i1_untagged"],
             stats["i2_traps"], stats["i2_untagged"],
             stats["i9_deferred"], stats["i9_precan"],
             stats["i9_discipline"], stats["i10_cxvec"], skipped))
    for check in ("i1", "i2"):
        print(f"{check.upper()} missing tags: {stats[check + '_untracked']} outside table, "
              f"{stats[check + '_unattributed']} without producer evidence, "
              f"{stats[check + '_lost']} producer-backed losses")
    for level, counts in fp_by_level.items():
        print(f"FP retention REPORT -O{level}: " + ", ".join(f"{key}={counts[key]}" for key in (
            "attempted", "observed", "eligible", "retained", "absent", "unattested",
            "out_of_range", "unverified", "unparsed")))
    if failed or unverified:
        print("RESULT: FAIL (%d violations in %d file-runs, %d unverified)"
              % (total_v, failed, unverified))
        return 1
    print("RESULT: OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
