#!/usr/bin/env python3
"""ILP32 differential fuzzer.

Generates small random C programs (mixed-type expressions, long call
signatures, varargs, bit-field structs, by-value struct passing) and diffs
the runtime output of zerocc's raw emitters against the musl-gcc reference
for the same ISA, both run under qemu-user. Built for the 32-bit targets
(aarch32, riscv32) where 64-bit values need register pairs, but every ISA
works, so a failure that also shows on a 64-bit ISA points at the front end.

Usage:
    python3 tools/verify/ilp32_fuzz.py                       # aarch32 + riscv32, 200 cases
    python3 tools/verify/ilp32_fuzz.py --isa riscv32 --n 50 --seed 7
    python3 tools/verify/ilp32_fuzz.py --kind expr,call      # subset of kinds
    python3 tools/verify/ilp32_fuzz.py --keep DIR            # keep failing sources

Every program is a pure function of (seed, kind, index), so a failure is
reproduced with the same flags. Exit code is 1 if any case differs.
"""
import argparse
import os
import random
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
from tools import find_repo_root

REPO = find_repo_root()
ZEROC = REPO / "build" / "bin" / "zerocc"

ISAS = {
    "x86_64":  ("x86-64",  "musl-gcc-x86_64",  "qemu-x86_64-static"),
    "aarch64": ("aarch64", "musl-gcc-aarch64", "qemu-aarch64-static"),
    "aarch32": ("aarch32", "musl-gcc-aarch32", "qemu-arm-static"),
    "riscv64": ("riscv64", "musl-gcc-riscv64", "qemu-riscv64-static"),
    "riscv32": ("riscv32", "musl-gcc-riscv32", "qemu-riscv32-static"),
}

# name, c type, class, bytes, signed. Plain char is left out on purpose: its
# signedness is per-ABI and covered by test/isa_qemu/32_plain_char_signedness.c.
TYPES = [
    ("sc", "signed char", "int", 1, True),
    ("uc", "unsigned char", "int", 1, False),
    ("ss", "short", "int", 2, True),
    ("us", "unsigned short", "int", 2, False),
    ("si", "int", "int", 4, True),
    ("ui", "unsigned int", "int", 4, False),
    ("sl", "long long", "int", 8, True),
    ("ul", "unsigned long long", "int", 8, False),
    ("f", "float", "flt", 4, True),
    ("d", "double", "flt", 8, True),
]
T = {t[0]: t for t in TYPES}
INT_VALS = [0, 1, 2, 3, 7, 100, 127, 128, 200, 255, 256, 1000, 32767, 32768,
            65535, 65536, 0x7fffffff, 0x80000000, 0xffffffff, 0x100000007,
            0x123456789a, 0x7fffffffffffffff, -1, -2, -100, -128, -129,
            -32768, -65537, -0x80000000, -0x100000007]
FLT_VALS = ["0.0", "1.0", "-1.0", "0.5", "2.5", "-3.25", "100.125", "1e3",
            "-7.75e2", "0.1", "123456.789", "3.0e9", "-2.5e9", "1e-3"]


def promote(a, b):
    """Usual arithmetic conversions on type names."""
    ta, tb = T[a], T[b]
    if ta[2] == "flt" or tb[2] == "flt":
        if a == "d" or b == "d":
            return "d"
        return "f"
    def pi(t):
        return "si" if t[3] < 4 else t[0]
    a, b = pi(ta), pi(tb)
    ta, tb = T[a], T[b]
    if a == b:
        return a
    if ta[3] != tb[3]:
        return a if ta[3] > tb[3] else b
    return a if not ta[4] else b  # same size: unsigned wins


class Gen:
    def __init__(self, rnd):
        self.r = rnd

    def lit(self, t):
        ty = T[t]
        if ty[2] == "flt":
            v = self.r.choice(FLT_VALS)
            return v + ("f" if t == "f" else "")
        v = self.r.choice(INT_VALS)
        return "(%s)%sLL" % (ty[1], v) if v >= 0 else "(%s)(%sLL)" % (ty[1], v)

    def expr(self, params, depth):
        """Return (c_text, type_name)."""
        r = self.r
        if depth <= 0 or r.random() < 0.25:
            if params and r.random() < 0.8:
                i = r.randrange(len(params))
                return "p%d" % i, params[i]
            t = r.choice(TYPES)[0]
            return self.lit(t), t
        k = r.random()
        if k < 0.12:
            e, t = self.expr(params, depth - 1)
            dst = r.choice(TYPES)[0]
            if T[t][2] == "flt" and T[dst][2] == "int":
                return "(%s)f2i(%s)" % (T[dst][1], e), dst
            return "(%s)(%s)" % (T[dst][1], e), dst
        if k < 0.20:
            e, t = self.expr(params, depth - 1)
            if T[t][2] == "int" and r.random() < 0.5:
                return "(~(%s))" % e, promote(t, "si")
            return "(-(%s))" % e, promote(t, "si") if T[t][2] == "int" else t
        if k < 0.30:
            c, _ = self.expr(params, depth - 1)
            a, ta = self.expr(params, depth - 1)
            b, tb = self.expr(params, depth - 1)
            return "((%s) ? (%s) : (%s))" % (c, a, b), promote(ta, tb)
        a, ta = self.expr(params, depth - 1)
        b, tb = self.expr(params, depth - 1)
        pt = promote(ta, tb)
        isf = T[pt][2] == "flt"
        if r.random() < 0.15:
            op = r.choice(["<", "<=", ">", ">=", "==", "!="])
            return "((%s) %s (%s))" % (a, op, b), "si"
        ops = ["+", "-", "*", "/"] if isf else ["+", "-", "*", "/", "%", "&", "|", "^", "<<", ">>"]
        op = r.choice(ops)
        if op in ("/", "%"):
            if isf:
                return "((%s) / ((%s)*(%s)+1.0))" % (a, b, b), pt
            return "((%s) %s (((%s) & 15) + 1))" % (a, op, b), pt
        if op in ("<<", ">>"):
            if T[ta][2] != "int" or T[tb][2] != "int":
                return "((%s) + (%s))" % (a, b), pt
            return "((%s) %s ((%s) & 15))" % (a, op, b), promote(ta, "si")
        return "((%s) %s (%s))" % (a, op, b), pt


def val_for(g, t):
    return g.lit(t)


def printer(var, t):
    """Statements printing a value of type t reproducibly."""
    ty = T[t]
    if ty[2] == "flt":
        if t == "f":
            return ('{ union { float x; unsigned u; } c; c.x = %s; '
                    'printf("%%08x\\n", c.u); }' % var)
        return ('{ union { double x; unsigned long long u; } c; c.x = %s; '
                'printf("%%016llx\\n", c.u); }' % var)
    if ty[4]:
        return 'printf("%%lld\\n", (long long)(%s));' % var
    return 'printf("%%llu\\n", (unsigned long long)(%s));' % var


PRE = """#include <stdio.h>
#include <string.h>
#include <stdarg.h>
static long long f2i(double x) { if (!(x > -1e9 && x < 1e9)) return 0; return (long long)x; }
"""


def case_expr(g):
    """One function with a random signature returning a random expression."""
    r = g.r
    n = r.randint(1, 4)
    params = [r.choice(TYPES)[0] for _ in range(n)]
    e, t = g.expr(params, r.randint(1, 3))
    sig = ", ".join("%s p%d" % (T[p][1], i) for i, p in enumerate(params))
    s = PRE
    s += "__attribute__((noinline)) %s f(%s) { return %s; }\n" % (T[t][1], sig, e)
    s += "int main(void) {\n"
    for i, p in enumerate(params):
        s += "  volatile %s a%d = %s;\n" % (T[p][1], i, val_for(g, p))
    s += "  %s r = f(%s);\n" % (T[t][1], ", ".join("a%d" % i for i in range(n)))
    s += "  " + printer("r", t) + "\n  return 0;\n}\n"
    return s


def case_call(g):
    """Long mixed signatures: register and stack argument passing."""
    r = g.r
    n = r.randint(5, 14)
    params = [r.choice(TYPES)[0] for _ in range(n)]
    sig = ", ".join("%s p%d" % (T[p][1], i) for i, p in enumerate(params))
    body = "  double acc = 0;\n"
    for i, p in enumerate(params):
        body += "  acc = acc * 3.0 + (double)p%d;\n" % i
    body += "  return acc;\n"
    s = PRE + "__attribute__((noinline)) double f(%s) {\n%s}\n" % (sig, body)
    s += "int main(void) {\n"
    for i, p in enumerate(params):
        s += "  volatile %s a%d = %s;\n" % (T[p][1], i, val_for(g, p))
    s += "  double r = f(%s);\n" % ", ".join("a%d" % i for i in range(n))
    s += "  " + printer("r", "d") + "\n  return 0;\n}\n"
    # also check each parameter individually survives the call
    s2 = ""
    for i, p in enumerate(params):
        s2 += "__attribute__((noinline)) %s g%d(%s) { return p%d; }\n" % (T[p][1], i, sig, i)
    s = s.replace("int main(void) {\n", s2 + "int main(void) {\n")
    tail = ""
    for i, p in enumerate(params):
        tail += "  { %s v = g%d(%s); %s }\n" % (
            T[p][1], i, ", ".join("a%d" % j for j in range(n)), printer("v", p))
    s = s.replace("  return 0;\n}\n", tail + "  return 0;\n}\n")
    return s


def case_varargs(g):
    r = g.r
    n = r.randint(1, 8)
    kinds = [r.choice(["si", "ui", "sl", "ul", "d", "ss", "uc", "S8", "S12"]) for _ in range(n)]
    s = PRE
    s += "struct S8 { int a, b; };\nstruct S12 { int a, b, c; };\n"
    s += "__attribute__((noinline)) void f(int n, ...) {\n  va_list ap; va_start(ap, n);\n"
    s += "  for (int i = 0; i < n; i++) {\n    int k = %s;\n" % "0"
    s += "    (void)k;\n  }\n"
    for i, k in enumerate(kinds):
        if k == "S8":
            s += '  { struct S8 v = va_arg(ap, struct S8); printf("%d %d\\n", v.a, v.b); }\n'
        elif k == "S12":
            s += '  { struct S12 v = va_arg(ap, struct S12); printf("%d %d %d\\n", v.a, v.b, v.c); }\n'
        elif k in ("ss", "uc"):
            s += '  { int v = va_arg(ap, int); printf("%d\\n", v); }\n'
        else:
            ct = T[k][1]
            s += "  { %s v = va_arg(ap, %s); %s }\n" % (ct, ct, printer("v", k))
    s += "  va_end(ap);\n}\n"
    s += "int main(void) {\n"
    args = []
    for i, k in enumerate(kinds):
        if k == "S8":
            s += "  struct S8 a%d = { %d, %d };\n" % (i, r.randint(-5, 99999), r.randint(-9, 70000))
        elif k == "S12":
            s += "  struct S12 a%d = { %d, %d, %d };\n" % (i, r.randint(-5, 99999), r.randint(-9, 70000), r.randint(1, 9))
        elif k in ("ss", "uc"):
            s += "  int a%d = %d;\n" % (i, r.randint(-100, 200))
        else:
            s += "  %s a%d = %s;\n" % (T[k][1], i, val_for(g, k))
        args.append("a%d" % i)
    s += "  f(%d, %s);\n  return 0;\n}\n" % (n, ", ".join(args))
    return s


def case_bitfield(g):
    r = g.r
    nf = r.randint(2, 6)
    base = ["unsigned", "int", "unsigned long long", "long long", "unsigned short", "unsigned char"]
    fields = []
    for i in range(nf):
        bt = r.choice(base)
        maxw = {"unsigned": 32, "int": 32, "unsigned long long": 40, "long long": 40,
                "unsigned short": 16, "unsigned char": 8}[bt]
        w = r.randint(1, maxw)
        fields.append((bt, w))
    s = PRE + "#include <stddef.h>\nstruct B {\n"
    for i, (bt, w) in enumerate(fields):
        s += "  %s b%d : %d;\n" % (bt, i, w)
    s += "};\n__attribute__((noinline)) void fill(struct B *p) {\n"
    for i, (bt, w) in enumerate(fields):
        s += "  p->b%d = %dLL;\n" % (i, r.randint(0, 2 ** min(w, 31) - 1))
    s += "}\nint main(void) {\n  struct B x; memset(&x, 0, sizeof x);\n  fill(&x);\n"
    s += '  printf("%d\\n", (int)sizeof(struct B));\n'
    for i, (bt, w) in enumerate(fields):
        s += '  printf("%%lld\\n", (long long)x.b%d);\n' % i
    s += "  struct B y = x; y.b0 = 1;\n"
    s += '  printf("%%lld\\n", (long long)y.b%d);\n' % (nf - 1)
    s += "  return 0;\n}\n"
    return s


def case_struct(g):
    r = g.r
    nm = r.randint(1, 5)
    mem = []
    for i in range(nm):
        t = r.choice(TYPES)[0]
        cnt = r.choice([1, 1, 1, 2, 3]) if T[t][3] <= 4 else 1
        mem.append((t, cnt))
    s = PRE + "struct S {\n"
    for i, (t, cnt) in enumerate(mem):
        s += "  %s m%d%s;\n" % (T[t][1], i, "[%d]" % cnt if cnt > 1 else "")
    s += "};\n"
    def dump(var):
        o = ""
        for i, (t, cnt) in enumerate(mem):
            for k in range(cnt):
                ref = "%s.m%d%s" % (var, i, "[%d]" % k if cnt > 1 else "")
                o += "  " + printer(ref, t) + "\n"
        return o
    s += "__attribute__((noinline)) struct S mk(int z) {\n  struct S s;\n  memset(&s, 0, sizeof s);\n"
    for i, (t, cnt) in enumerate(mem):
        for k in range(cnt):
            s += "  s.m%d%s = %s;\n" % (i, "[%d]" % k if cnt > 1 else "", val_for(g, t))
    s += "  return s;\n}\n"
    s += "__attribute__((noinline)) void show(int a, struct S s, double q, int b) {\n"
    s += '  printf("%d %d %.2f\\n", a, b, q);\n' + dump("s") + "}\n"
    s += "__attribute__((noinline)) struct S pass(struct S s) { return s; }\n"
    s += "int main(void) {\n  struct S a = mk(1);\n  struct S b = pass(a);\n  struct S c;\n  c = b;\n"
    s += "  show(1, c, 2.5, 3);\n  struct S arr[3];\n  arr[1] = c;\n  show(4, arr[1], 0.5, 6);\n"
    s += '  printf("%d\\n", (int)sizeof(struct S));\n  return 0;\n}\n'
    return s


KINDS = {"expr": case_expr, "call": case_call, "varargs": case_varargs,
         "bitfield": case_bitfield, "struct": case_struct}


def run(cmd, timeout=20, **kw):
    try:
        # Keep the differential comparison lossless, even for non-UTF-8 output.
        p = subprocess.run(cmd, capture_output=True, timeout=timeout, **kw)
        return p.returncode, p.stdout + p.stderr
    except subprocess.TimeoutExpired:
        return 124, b"timeout"


def one(args):
    isa, kind, idx, seed, tmp = args
    tgt, ref, qemu = ISAS[isa]
    rnd = random.Random("%s/%s/%d" % (seed, kind, idx))
    src = KINDS[kind](Gen(rnd))
    base = Path(tmp) / ("%s_%s_%d" % (isa, kind, idx))
    c = base.with_suffix(".c")
    c.write_text(src)
    zc, rf = str(base) + ".zc", str(base) + ".rf"
    env = dict(os.environ, ZC_RAW_AOT="1")
    rc, out = run([str(ZEROC), "--target", tgt, "-o", zc, str(c)], env=env)
    if rc != 0 or not os.path.exists(zc):
        return (isa, kind, idx, "zc-compile", out[-300:].decode("utf-8", errors="backslashreplace"), c)
    rc, out = run([ref, "-static", "-O1", "-fwrapv", "-ffp-contract=off",
                   "-w", "-o", rf, str(c)])
    if rc != 0:
        return (isa, kind, idx, "ref-compile", out[-300:].decode("utf-8", errors="backslashreplace"), c)
    rz, oz = run([qemu, zc])
    rr, orr = run([qemu, rf])
    if rr != 0 or rz != 0:
        return (isa, kind, idx, "run-failed", "zc rc=%d ref rc=%d" % (rz, rr), c)
    if oz == orr:
        return None
    return (isa, kind, idx, "mismatch", "zc rc=%d ref rc=%d" % (rz, rr), c)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--isa", default="aarch32,riscv32")
    ap.add_argument("--kind", default=",".join(KINDS))
    ap.add_argument("--n", type=int, default=200, help="cases per kind and ISA")
    ap.add_argument("--seed", default="1")
    ap.add_argument("--jobs", type=int, default=4)
    ap.add_argument("--keep", default="")
    a = ap.parse_args()
    isas = a.isa.split(",")
    kinds = a.kind.split(",")
    if a.n < 1 or a.jobs < 1 or any(i not in ISAS for i in isas) or any(k not in KINDS for k in kinds):
        ap.error("positive --n/--jobs and valid --isa/--kind values are required")
    required = sorted({exe for isa in isas for exe in ISAS[isa][1:]})
    missing = [exe for exe in required if not shutil.which(exe)]
    if missing or not ZEROC.is_file():
        ap.error("missing compiler or emulator: " + ", ".join(missing or [str(ZEROC)]))
    tmp = a.keep or tempfile.mkdtemp(prefix="ilp32_fuzz_")
    os.makedirs(tmp, exist_ok=True)
    jobs = [(i, k, n, a.seed, tmp) for i in isas for k in kinds for n in range(a.n)]
    bad = []
    with ThreadPoolExecutor(a.jobs) as ex:
        for res in ex.map(one, jobs):
            if res:
                bad.append(res)
    tally = {}
    for isa, kind, idx, why, note, c in bad:
        tally[(isa, kind, why)] = tally.get((isa, kind, why), 0) + 1
        print("FAIL %s %s #%d %s %s %s" % (isa, kind, idx, why, note.replace("\n", " ")[:120], c))
    print("--- %d cases, %d failures (seed %s, sources in %s)" % (len(jobs), len(bad), a.seed, tmp))
    for (isa, kind, why), n in sorted(tally.items()):
        print("  %-8s %-9s %-11s %d" % (isa, kind, why, n))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
