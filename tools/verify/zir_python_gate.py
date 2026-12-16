#!/usr/bin/env python3
"""M1 slice 6 Python-bindings gate (Sprint 640).

Checks, in order:
  * freshness: python/zerocc_zir.py is byte-identical to what
    gen_zir_python_bindings.py emits from the hosted registry;
  * coverage: every producer opcode has a Function method, and no
    loader-internal opcode does;
  * execution parity: a fib module built through the Python builder
    loads, compiles, and runs identically to the hand-written
    test/driver/fib.zir at -O0/-O2/-O3, and its canonical form
    (--emit-zir) round-trips byte-identically.
"""
import argparse
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
from tools import find_repo_root

ROOT = find_repo_root()
sys.path.insert(0, str(ROOT / "python"))


def registry_rows():
    rows = []
    for line in (ROOT / "tools/verify/hosted_ir_registry.tsv") \
            .read_text().splitlines():
        parts = line.split("\t")
        if len(parts) == 5 and parts[1] in ("producer", "internal"):
            rows.append(parts)
    return rows


def build_fib():
    from zerocc_zir import Module
    m = Module("fib")
    m.extern("puts", ["ptr"], "i32")
    m.rodata("msg", "fib(20) = 6765")  # puts adds the newline
    m.global_("counter", "i64", 6765)
    f = m.function("fib", [("i64", "n")], "i64")
    n = f.param("n")
    f.label("entry")
    f.cmp_zero(n)
    f.jne(f.cond_set("lt"), "base")
    one = f.mov_imm(1)
    d = f.sub(n, one)
    f.cmp_zero(d)
    f.jne(f.cond_set("le"), "base")
    x = f.call("fib", [f.sub(n, one)])
    y = f.call("fib", [f.sub(n, f.mov_imm(2))])
    f.ret(f.add(x, y))
    f.label("base")
    f.ret(n)
    g = m.function("main", [], "i32")
    r = g.call("fib", [g.mov_imm(20)])
    bad = g.sub(r, g.mov_global("counter"))
    g.cmp_zero(bad)
    g.jne(g.cond_set("eq"), "good")
    g.ret(g.mov_imm(1))
    g.label("good")
    g.call("puts", [g.lea_rip("msg")])
    g.ret(g.mov_imm(0))
    return m.render()


def run(cmd, timeout=60):
    return subprocess.run(cmd, capture_output=True, text=True,
                          timeout=timeout)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--zerocc", default=str(ROOT / "build/bin/zerocc"))
    args = parser.parse_args()
    failures = []

    r = run([sys.executable,
             str(ROOT / "tools/verify/gen_zir_python_bindings.py"),
             "--check"])
    if r.returncode != 0:
        failures.append(r.stdout.strip() or r.stderr.strip())

    from zerocc_zir import Function, PRODUCER_OPS
    rows = registry_rows()
    producer = [r[0] for r in rows if r[1] == "producer"]
    internal = [r[0] for r in rows if r[1] == "internal"]
    if list(PRODUCER_OPS) != producer:
        failures.append("PRODUCER_OPS does not match registry order/set")
    for op in producer:
        if not callable(getattr(Function, {"AND":"and_","OR":"or_","NOT":"not_"}.get(op, op.lower()), None)):
            failures.append("missing builder method for %s" % op)
    for op in internal:
        if hasattr(Function, op.lower()):
            failures.append("loader-internal %s must not have a "
                            "builder method" % op)

    comparisons = 0
    with tempfile.TemporaryDirectory(prefix="zir-python-") as tmp:
        tmp = Path(tmp)
        built = tmp / "builder_fib.zir"
        built.write_text(build_fib())
        canon = tmp / "builder_fib.canon.zir"
        canon2 = tmp / "builder_fib.canon2.zir"
        for src, dst in ((built, canon), (canon, canon2)):
            r = run([args.zerocc, "--emit-zir", str(src), "-o", str(dst)])
            if r.returncode != 0:
                failures.append("--emit-zir %s failed: %s"
                                % (src.name, r.stderr.strip()))
        if canon.exists() and canon2.exists() \
                and canon.read_bytes() != canon2.read_bytes():
            failures.append("builder module canonical round-trip differs")
        for level in (0, 2, 3):
            results = {}
            for kind, src in (("builder", built),
                              ("handwritten", ROOT / "test/driver/fib.zir")):
                exe = tmp / ("%s-O%d" % (kind, level))
                r = run([args.zerocc, "-O%d" % level, str(src),
                         "-o", str(exe)])
                if r.returncode != 0:
                    failures.append("%s -O%d compile failed: %s"
                                    % (kind, level, r.stderr.strip()))
                    continue
                r = run([str(exe)], timeout=10)
                results[kind] = (r.returncode, r.stdout)
            if len(results) == 2:
                comparisons += 1
                if len(set(results.values())) != 1:
                    failures.append("-O%d builder/handwritten parity "
                                    "mismatch: %r" % (level, results))
                elif results["builder"] != (0, "fib(20) = 6765\n"):
                    failures.append("-O%d unexpected fib result: %r"
                                    % (level, results["builder"]))

    for failure in failures:
        print("FAIL: " + failure)
    print("zir_python: %d producer methods, %d internal refused, "
          "%d execution comparisons"
          % (len(producer), len(internal), comparisons))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
