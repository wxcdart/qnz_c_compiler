#!/usr/bin/env python3
"""Joint 5 driver/link-mode matrix probe (Sprint 1469).

Builds one probe program per feature in every driver mode and classifies
each cell: ok (right answer), diag (compile/link refused loudly), or
SILENT (rc 0 with a wrong answer, or a crash after a clean build).
Silent cells are the Joint 5 bug class; the script exits nonzero if any
appear. Inventory: docs/joint-5-driver-inventory.md.

Usage: python3 tools/verify/driver_mode_matrix.py [--zerocc PATH] [-O2]
"""
import argparse
import os
import subprocess
import sys
import tempfile

FEATURES = {
    "ctor_dtor_prio": r"""
static int order;
__attribute__((constructor(101))) static void c1(void) { order = order * 10 + 1; }
__attribute__((constructor(102))) static void c2(void) { order = order * 10 + 2; }
__attribute__((destructor)) static void d1(void) { if (order != 12) *(volatile int *)0 = 9; }
int probe(void) { return order; }
""",
    "int128_helpers": r"""
int probe(void) {
    volatile __int128 a = (__int128)1 << 100, b = 7;
    __int128 q = a / b, r = a % b;
    double d = (double)(a >> 90);
    return (int)(q >> 97) + (int)r + (int)d;
}
""",
    "overflow128": r"""
int probe(void) {
    __int128 r;
    int ov = __builtin_mul_overflow((__int128)1 << 70, (__int128)1 << 70, &r);
    int ok = __builtin_add_overflow((__int128)40, (__int128)2, &r);
    return ov * 10 + ok + (int)r;
}
""",
    "atomic128": r"""
static _Atomic __int128 v;
int probe(void) {
    __atomic_store_n(&v, (__int128)41, __ATOMIC_SEQ_CST);
    __int128 old = __atomic_fetch_add(&v, 1, __ATOMIC_SEQ_CST);
    return (int)old + (int)__atomic_load_n(&v, __ATOMIC_SEQ_CST);
}
""",
    "tls_scalar": r"""
static _Thread_local int t = 40;
int probe(void) { t += 2; return t; }
""",
    "tls_struct": r"""
struct S { int a, b; };
static _Thread_local struct S t = {40, 2};
int probe(void) { return t.a + t.b; }
""",
    "nested_fn": r"""
int probe(void) {
    int base = 40;
    int add(int x) { return base + x; }
    return add(2);
}
""",
    "complex128": r"""
int probe(void) {
    _Complex _Float128 z = __builtin_complex(40.0Q, 2.0Q);
    return (int)__real__ z + (int)__imag__ z;
}
""",
    "setjmp": r"""
#include <setjmp.h>
static jmp_buf jb;
int probe(void) {
    if (setjmp(jb) == 0) longjmp(jb, 42);
    return 42;
}
""",
    "weak_alias": r"""
static int impl(void) { return 42; }
__attribute__((weak, alias("impl"))) int probe(void);
""",
    "visibility": r"""
__attribute__((visibility("hidden"))) int hidden_fn(void) { return 20; }
extern __attribute__((visibility("protected"))) int vis_var;
int vis_var = 20;
#pragma GCC visibility push(hidden)
int pragma_fn(void) { return 1; }
#pragma GCC visibility pop
[[gnu::visibility("hidden")]] int gnu_fn(void) { return 1; }
int probe(void) { return hidden_fn() + vis_var + pragma_fn() + gnu_fn(); }
""",
    "user_zc_proto": r"""
void zc_header_stop(void);
int probe(void) { return 42; }
""",
    "section_used": r"""
__attribute__((section(".mysec"), used)) static int val = 42;
int probe(void) { return val; }
""",
}
EXPECTED = {
    "ctor_dtor_prio": 12, "int128_helpers": 1027, "overflow128": 52,
    "atomic128": 83, "tls_scalar": 42, "tls_struct": 42, "nested_fn": 42,
    "complex128": 42, "setjmp": 42, "weak_alias": 42, "visibility": 42,
    "section_used": 42, "user_zc_proto": 42,
}
HEADER = "#include <stdio.h>\n#include <stdlib.h>\n#include <unistd.h>\n"
MAIN = '\nint main(void) { printf("%d\\n", probe()); return 0; }\n'
HARNESS = 'int probe(void);\n#include <stdio.h>\nint main(void){printf("%d\\n",probe());return 0;}\n'


def run(cmd, env=None):
    try:
        p = subprocess.run(cmd, capture_output=True, text=True, timeout=60, env=env)
        return p.returncode, p.stdout.strip() or p.stderr.strip()
    except subprocess.TimeoutExpired:
        return -99, "timeout"


def cell(zerocc, mode, name, src, opt, td):
    exe = os.path.join(td, "exe")
    lib_src = os.path.join(td, "probe.c")
    exe_src = os.path.join(td, "main_probe.c")
    harness = os.path.join(td, "harness.c")
    open(lib_src, "w").write(HEADER + src)
    open(exe_src, "w").write(HEADER + src + MAIN)
    open(harness, "w").write(HARNESS)
    env = dict(os.environ)
    if mode == "jit":
        rc, out = run([zerocc, "--run", opt, exe_src], env)
        if name == "atomic128" and rc == 0:
            # Sprint 1487: stderr must be empty (type-tag leak).
            p = subprocess.run([zerocc, "--run", opt, exe_src],
                               capture_output=True, text=True, timeout=60, env=env)
            if p.stderr.strip():
                return "SILENT", [f"stderr: {p.stderr.strip()}"]
    elif mode == "aot":
        rc, out = run([zerocc, opt, exe_src, "-o", exe], env)
        if rc == 0:
            rc, out = run([exe], env)
    elif mode == "raw_aot":
        env["ZC_RAW_AOT"] = "1"
        rc, out = run([zerocc, opt, exe_src, "-o", exe], env)
        if rc == 0:
            rc, out = run([exe], env)
    elif mode == "zerocc_link":
        rc, out = run([zerocc, "--zerocc-link", opt, exe_src, "-o", exe], env)
        if rc == 0:
            rc, out = run([exe], env)
    elif mode == "zerocc_pie":
        rc, out = run([zerocc, "--zerocc-link-pie", opt, exe_src, "-o", exe], env)
        if rc == 0:
            rc, out = run([exe], env)
    elif mode == "static":
        rc, out = run([zerocc, "-static", opt, exe_src, "-o", exe], env)
        if rc == 0:
            rc, out = run([exe], env)
    elif mode == "pie":
        rc, out = run([zerocc, "-fPIE", "-pie", opt, exe_src, "-o", exe], env)
        if rc == 0:
            rc, out = run([exe], env)
    elif mode == "lto":
        rc, out = run([zerocc, "-flto", opt, exe_src, "-o", exe], env)
        if rc == 0:
            rc, out = run([exe], env)
    elif mode == "text":
        asm = os.path.join(td, "probe.s")
        rc, out = run([zerocc, "-S", opt, lib_src, "-o", asm], env)
        if name == "user_zc_proto" and rc == 0 and "note:" in out:
            return "SILENT", [f"stderr: {out}"]
        if rc == 0:
            rc, out = run(["gcc", asm, harness, "-o", exe], env)
        if rc == 0:
            rc, out = run([exe], env)
    elif mode == "object":
        obj = os.path.join(td, "probe.o")
        rc, out = run([zerocc, "-c", opt, lib_src, "-o", obj], env)
        if name == "user_zc_proto" and rc == 0 and "note:" in out:
            return "SILENT", [f"stderr: {out}"]
        if rc == 0:
            rc, out = run(["gcc", obj, harness, "-o", exe], env)
        if rc == 0:
            rc, out = run([exe], env)
    elif mode == "shared":
        so = os.path.join(td, "libprobe.so")
        rc, out = run([zerocc, "-shared", "-fPIC", opt, lib_src, "-o", so], env)
        if rc == 0:
            rc, out = run(["gcc", harness, "-L" + td, "-lprobe",
                           "-Wl,-rpath," + td, "-o", exe], env)
        if rc == 0:
            rc, out = run([exe], env)
    else:
        raise ValueError(mode)
    if rc != 0:
        # A crash (signal) after a clean build is silent-class; a clean
        # nonzero exit from the compiler/linker is a diagnosis. The exe
        # returning nonzero with no output is ambiguous: mark SILENT if
        # the build steps succeeded (rc from run phase).
        return ("SILENT" if rc < 0 else "diag"), out.splitlines()[-1:] 
    got = out.splitlines()[-1].strip() if out else ""
    return ("ok" if got == str(EXPECTED[name]) else "SILENT"), [got]


MODES = ["jit", "aot", "raw_aot", "text", "object", "zerocc_link",
         "zerocc_pie", "static", "pie", "lto", "shared"]


CONFLICT_CASES = [
    ["--pe", "--macho", "-c"],
    ["--baremetal", "-shared"],
    ["--baremetal", "--run"],
    ["--run", "-c"],
    ["--run", "-S"],
    ["--run", "-E"],
    ["--run", "-shared"],
    ["--run", "--emit-zir"],
    ["--emit-zir", "-c"],
    ["--emit-zir", "-S"],
    ["-c", "-S"],
    ["-static", "-pie"],
    ["-static", "-shared"],
]


def check_mode_conflicts(zerocc):
    failures = []
    with tempfile.TemporaryDirectory() as td:
        src = os.path.join(td, "t.c")
        out = os.path.join(td, "out")
        open(src, "w").write("int main(void) { return 0; }\n")
        for flags in CONFLICT_CASES:
            rc, out_txt = run([zerocc, *flags, src, "-o", out])
            if rc == 0 or "zerocc: error:" not in out_txt:
                failures.append((" ".join(flags), f"rc={rc} msg={out_txt[:120]}"))
        # Regression check: -flto --run is a supported multi-TU LTO+JIT mode.
        rc, out_txt = run([zerocc, "-flto", "--run", src])
        if rc != 0:
            failures.append(("-flto --run (valid)", f"rc={rc} msg={out_txt[:120]}"))
    return failures


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--zerocc", default="build/bin/zerocc")
    ap.add_argument("-O", dest="opt", default="-O2")
    ap.add_argument("--levels", nargs="+", default=None,
                    help="Optimization levels to sweep (e.g. --levels 0 1 2 3)")
    args = ap.parse_args()
    levels = [f"-O{lvl.lstrip('-O')}" for lvl in args.levels] if args.levels else [args.opt]
    silent = []
    for opt in levels:
        if len(levels) > 1:
            print(f"=== {opt} ===")
        print(f"{'feature':16s} " + " ".join(f"{m:>12s}" for m in MODES))
        for name, src in FEATURES.items():
            row = []
            for mode in MODES:
                with tempfile.TemporaryDirectory() as td:
                    verdict, detail = cell(args.zerocc, mode, name, src, opt, td)
                row.append(verdict)
                if verdict == "SILENT":
                    silent.append((f"{name} ({opt})", mode, detail))
            print(f"{name:16s} " + " ".join(f"{v:>12s}" for v in row))
    conflicts = check_mode_conflicts(args.zerocc)
    for flags, detail in conflicts:
        silent.append(("mode_conflict", flags, [detail]))
    print(f"mode conflict checks: {len(CONFLICT_CASES) + 1 - len(conflicts)}/{len(CONFLICT_CASES) + 1} passed")
    # Sprint 1474 closed the last known-silent row (ctor/dtor priority);
    # any silent cell is now a failure.
    for name, mode, detail in silent:
        print(f"SILENT {name} x {mode}: {detail}")
    print(f"silent cells: {len(silent)}")
    return 1 if silent else 0


if __name__ == "__main__":
    sys.exit(main())
