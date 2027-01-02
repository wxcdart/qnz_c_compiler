#!/usr/bin/env python3
"""
abi_interop.py - external ABI interop gate (Sprint 158, plan item #4/#5)

Differential-tests ZeroCC's System V AMD64 ABI **against real GCC** by
linking zerocc-compiled objects with gcc-compiled objects in one binary
(x86-64 only - the other ISAs have no host-gcc interop oracle):

  Each scenario in test/abi_interop/ is a triple:
    <name>.c       shared main (compiled by BOTH compilers)
    <name>_zc.c    provider compiled by ZEROCC
    <name>_gc.c    provider compiled by GCC
  and is run in four ways per zerocc -O level:

    control   all three files with gcc -O2          (validates the
              scenario itself + the ratcheted `expect:` output)
    A         zerocc main + zerocc provider + gcc provider
              (zerocc caller -> gcc callee)
    B         gcc main + zerocc provider + gcc provider
              (gcc caller -> zerocc callee)

  All four must produce identical stdout + exit code.  Linking is done
  by the SYSTEM gcc (-static) so the interop surface is the object
  files' ABI - calling convention, struct/sret passing, data layout -
  not zerocc's linker.

Why this gate exists: every other gate is self-differential (zerocc
vs zerocc, or zerocc vs gcc behavior of the same translation unit).
A SYSTEMATIC ABI misunderstanding - e.g. passing >16B by-value struct
arguments as hidden pointers (zerocc's pre-Sprint-158 model) instead
of the System V memory-argument convention - is invisible to
self-differential testing because both sides share the mistake; it
only shows up when a zerocc .o meets a gcc .o.  This gate is the
ground-truth check for the external ABI and the enabling verification
for the self-hosting epic.

The `// expect:` lines in each shared main ratchet the reference
output (a scenario bug that silently changes the expected values is
caught even if all four builds agree).

Reference compiler: ABI_INTEROP_GCC env override, else gcc-15, else
gcc-14, else gcc.  Scenarios whose `flags:` need a CPU feature the host
lacks (avx/avx512f/avx512fp16), or that need decimal float when the
reference gcc has none (Bootlin gcc 15 is --disable-decimal-float), or that
the reference gcc is too old to build (see REF_FEATURE_PROBES), are
skipped with a printed [skip] line and counted in the summary -- infra
limits, never silent passes (Sprint 532).

Usage:
    python3 tools/verify/abi_interop.py --matrix [--target T...] [--type NAME...]
    python3 tools/abi_interop.py [--zerocc PATH] [--levels 0 1 2]
                                 [--verbose] [--scenario NAME]
"""
import sys
from pathlib import Path

# Make the tools package importable so we can use find_repo_root.
sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
from tools import find_repo_root

import argparse
import glob
import os
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = find_repo_root()
CORPUS_DIR = os.path.join(ROOT, "test", "abi_interop")

ZEROCC = os.environ.get("ZEROCC", os.path.join(ROOT, "build", "bin", "zerocc"))
GCC = os.environ.get("ABI_INTEROP_GCC") or next(
    (c for c in ("gcc-15", "gcc-14", "gcc") if shutil.which(c)), "gcc")

EXPECT_RE = re.compile(r"^\s*\*\s*expect:\s*(.*)$", re.MULTILINE)

FLAGS_RE = re.compile(r"^\s*(?:/\*|//)\s*flags:\s*([-\w= ]+?)\s*(?:\*/)?\s*$", re.M)

SKIP_LINK_LIBS = ["-lm"]  # scenarios may use math.h; -lm is harmless otherwise


def run(cmd, timeout=30):
    try:
        p = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout)
        return p.returncode, p.stdout, p.stderr
    except subprocess.TimeoutExpired:
        return "timeout", "", ""


def scenarios():
    """Yield (name, main, zc, gc) for every complete scenario triple."""
    out = []
    for main in sorted(glob.glob(os.path.join(CORPUS_DIR, "s*.c"))):
        base = os.path.splitext(main)[0]
        name = os.path.basename(base)
        zc = base + "_zc.c"
        gc = base + "_gc.c"
        if not (os.path.exists(zc) and os.path.exists(gc)):
            continue
        out.append((name, main, zc, gc))
    return out


# Scenario `flags:` tokens that need a host CPU feature to EXECUTE the
# gcc control (and both interop directions).  A host without the feature
# SIGILLs the control, which is infra, not an ABI finding: the scenario
# is skipped, printed, and counted -- never a silent pass (Sprint 532,
# wiring this gate into CI where runner CPUs vary: Zen 4 has AVX-512F
# but no FP16, older runners have no AVX-512 at all).
FLAG_CPU_FEATURES = {
    "-mavx": ("avx",),
    "-mavx512f": ("avx512f",),
    # Linux /proc/cpuinfo uses the underscore; also accept the compiler spelling.
    "-mavx512fp16": ("avx512fp16", "avx512_fp16"),
}


def host_cpu_flags():
    try:
        with open("/proc/cpuinfo") as cpuinfo:
            for line in cpuinfo:
                if line.startswith("flags"):
                    return set(line.split(":", 1)[1].split())
    except OSError:
        pass
    return None  # unknown host: run everything, failures stay loud


# A feature the shared scenario source needs from the reference GCC, with
# a one-line program that only compiles when the compiler has it.  The
# probe gets the scenario's flags, so an unknown -m option counts too.
REF_FEATURE_PROBES = {
    "_Float16": "_Float16 zc_probe(_Float16 x) { return x; }\n",
    "__bf16": "__bf16 zc_probe(__bf16 *p) { return *p; }\n",
    "__builtin_issignaling":
        "int zc_probe(double x) { return __builtin_issignaling(x); }\n",
}
# Scenarios whose expected output depends on what the reference GCC does
# with its own code: (name prefix, first major version seen to match).
# s20: gcc 11.4 prints 28.00 where 0.00 is expected in the gcc-only
# control; hosted CI's gcc 13 and gcc 15.3 match.  12 is unverified.
REF_MIN_MAJOR = (("s20_vzeroupper", 13),)


def ref_major(gcc):
    p = subprocess.run([gcc, "-dumpversion"], capture_output=True, text=True,
                       timeout=30)
    head = p.stdout.strip().split(".")[0]
    return int(head) if p.returncode == 0 and head.isdigit() else None


def scenario_skip_reason(paths, gcc):
    """Return a skip reason string, or None to run the scenario.

    Flags are collected from every file in the triple: the shared main
    may carry them in a block-comment continuation line FLAGS_RE does
    not match (s21_float16), while the providers use `// flags:`.
    """
    src = ""
    flags = []
    for path in paths:
        with open(path) as scenario:
            text = scenario.read(4000)
        src += text
        m = FLAGS_RE.search(text)
        if m:
            for tok in m.group(1).split():
                if tok != "none" and tok not in flags:
                    flags.append(tok)
    cpu = host_cpu_flags()
    if cpu is not None:
        for tok in flags:
            names = FLAG_CPU_FEATURES.get(tok)
            if names and cpu.isdisjoint(names):
                return f"host CPU lacks {names[0]} (scenario flags: {' '.join(flags)})"
    if "_Decimal" in src:
        # The pinned Bootlin gcc 15 is --disable-decimal-float; a
        # reference compiler that cannot parse _Decimal32 cannot
        # validate the scenario.  Counted skip, same policy as above.
        p = subprocess.run([gcc, "-fsyntax-only", "-x", "c", "-"],
                           input="typedef _Decimal32 zc_dfp_probe;\n",
                           capture_output=True, text=True, timeout=30)
        if p.returncode != 0:
            return f"reference {gcc} has no decimal-float support"
    for feature, program in REF_FEATURE_PROBES.items():
        if feature not in src:
            continue
        p = subprocess.run([gcc] + flags + ["-Werror=implicit-function-declaration",
                                            "-c", "-o", os.devnull, "-x", "c", "-"],
                           input=program, capture_output=True, text=True,
                           timeout=30)
        if p.returncode != 0:
            return f"reference {gcc} cannot build {feature}"
    for prefix, minimum in REF_MIN_MAJOR:
        if any(os.path.basename(path).startswith(prefix) for path in paths):
            major = ref_major(gcc)
            if major is not None and major < minimum:
                return (f"reference {gcc} is major {major}; expected output "
                        f"needs {minimum} or newer")
    return None


def expected_lines(main_path):
    src = open(main_path).read()
    return [m.group(1).rstrip() for m in EXPECT_RE.finditer(src)]


def compile_obj(compiler, extra, src, out):
    # A "// flags: -mavx" line in a scenario file adds flags for both compilers.
    # The literal token "none" (used by the s22/s26 headers) means no flags.
    m = FLAGS_RE.search(open(src).read(2000))
    if m:
        extra = extra + [t for t in m.group(1).split() if t != "none"]
    rc, so, se = run([compiler] + extra + [src, "-c", "-o", out], timeout=60)
    if rc != 0:
        return False, se
    return True, ""


def build_and_run(gcc, workdir, objs, exe, timeout=15):
    exe_path = os.path.join(workdir, exe)
    rc, so, se = run([gcc, "-static"] + objs + ["-o", exe_path] + SKIP_LINK_LIBS, timeout=60)
    if rc != 0:
        return "link-fail", se
    rc, so, se = run([exe_path], timeout=timeout)
    if rc == "timeout":
        return "timeout", ""
    return (rc, so), ""


def check_scenario(name, main, zc, gc, levels, verbose, zerocc=ZEROCC, gcc=GCC):
    """Run one scenario. Returns (ok, detail_lines)."""
    detail = []
    exp = expected_lines(main)

    with tempfile.TemporaryDirectory(prefix="abi_interop_") as wd:
        # --- gcc-only control (scenario validation + reference) ---
        ok, err = compile_obj(gcc, ["-O2"], main, f"{wd}/ctl_main.o")
        if not ok:
            return False, [f"control: gcc main compile failed: {err.strip()}"]
        ok, err = compile_obj(gcc, ["-O2"], zc, f"{wd}/ctl_zc.o")
        if not ok:
            return False, [f"control: gcc zc compile failed: {err.strip()}"]
        ok, err = compile_obj(gcc, ["-O2"], gc, f"{wd}/ctl_gc.o")
        if not ok:
            return False, [f"control: gcc gc compile failed: {err.strip()}"]
        res, err = build_and_run(gcc, wd, [f"{wd}/ctl_main.o", f"{wd}/ctl_zc.o",
                                      f"{wd}/ctl_gc.o"], "ctl")
        if not isinstance(res, tuple):
            return False, [f"control: {res} ({err.strip()[:200]})"]
        crc, cout = res
        if crc != 0:
            return False, [f"control: gcc-only run rc={crc} (scenario itself is broken)"]
        ref = cout
        if exp is not None and exp != []:
            got = [l.rstrip() for l in cout.splitlines()]
            if got != exp:
                return False, [f"control: output differs from ratcheted expect lines:\n"
                               f"  expect: {exp}\n  got:    {got}"]
        # compile the gcc-side objects once (shared by all zerocc runs)
        ok, err = compile_obj(gcc, ["-O2"], gc, f"{wd}/gc.o")
        if not ok:
            return False, [f"gc provider compile failed: {err.strip()}"]

        # --- direction A: zerocc main + zerocc provider ---
        for o in levels:
            tag = f"A-O{o}"
            ok, err = compile_obj(zerocc, [f"-O{o}"], main, f"{wd}/A_main.o")
            if not ok:
                detail.append(f"{tag}: zerocc main compile failed: {err.strip()[:200]}")
                continue
            ok, err = compile_obj(zerocc, [f"-O{o}"], zc, f"{wd}/A_zc.o")
            if not ok:
                detail.append(f"{tag}: zerocc zc compile failed: {err.strip()[:200]}")
                continue
            res, err = build_and_run(gcc, wd, [f"{wd}/A_main.o", f"{wd}/A_zc.o", f"{wd}/gc.o"],
                                     f"A_{o}")
            if not isinstance(res, tuple):
                detail.append(f"{tag}: {res} ({err.strip()[:200]})")
                continue
            rc, out = res
            if rc != 0 or out != ref:
                detail.append(f"{tag}: rc={rc} (want {crc})"
                              + (f"\n  got:  {out!r}" if out != ref else ""))
            elif verbose:
                detail.append(f"{tag}: ok")

        # --- direction B: gcc main + zerocc provider ---
        ok, err = compile_obj(gcc, ["-O2"], main, f"{wd}/B_main.o")
        if not ok:
            detail.append("B: gcc main compile failed: " + err.strip()[:200])
        else:
            for o in levels:
                tag = f"B-O{o}"
                ok, err = compile_obj(zerocc, [f"-O{o}"], zc, f"{wd}/B_zc.o")
                if not ok:
                    detail.append(f"{tag}: zerocc zc compile failed: {err.strip()[:200]}")
                    continue
                res, err = build_and_run(gcc, wd, [f"{wd}/B_main.o", f"{wd}/B_zc.o", f"{wd}/gc.o"],
                                         f"B_{o}")
                if not isinstance(res, tuple):
                    detail.append(f"{tag}: {res} ({err.strip()[:200]})")
                    continue
                rc, out = res
                if rc != 0 or out != ref:
                    detail.append(f"{tag}: rc={rc} (want {crc})"
                                  + (f"\n  got:  {out!r}" if out != ref else ""))
                elif verbose:
                    detail.append(f"{tag}: ok")
    bad = [d for d in detail if not d.endswith(": ok")]
    return not bad, detail


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--zerocc", default=ZEROCC)
    ap.add_argument("--gcc", default=GCC)
    ap.add_argument("--levels", type=int, nargs="+")
    ap.add_argument("--scenario", help="run a single scenario (name prefix match)")
    ap.add_argument("--verbose", action="store_true")
    ap.add_argument("--matrix", action="store_true",
                    help="run the five-target type-by-boundary matrix (abi_matrix.py)")
    ap.add_argument("--target", nargs="+", help="matrix targets (default: all five)")
    ap.add_argument("--type", nargs="+", help="matrix types (default: all)")
    ap.add_argument("--update-ratchet", action="store_true",
                    help="rewrite the matrix known-wrong list from this run")
    args = ap.parse_args()

    if args.matrix:
        from abi_matrix import run_matrix
        levels = [0, 1, 2, 3] if args.levels is None else args.levels
        return run_matrix(args.target, levels, args.type, args.update_ratchet)
    args.levels = [0, 1, 2] if args.levels is None else args.levels

    if not os.path.exists(args.zerocc):
        print(f"abi_interop: zerocc not found at {args.zerocc} (build it first)",
              file=sys.stderr)
        return 2
    if not os.path.isdir(CORPUS_DIR):
        print(f"abi_interop: corpus dir missing: {CORPUS_DIR}", file=sys.stderr)
        return 2

    scens = scenarios()
    if args.scenario:
        scens = [s for s in scens if s[0].startswith(args.scenario)]
        if not scens:
            print(f"abi_interop: no scenario matches {args.scenario!r}", file=sys.stderr)
            return 2

    print(f"ABI interop gate: zerocc={args.zerocc} ref-cc={args.gcc} "
          f"levels={args.levels} scenarios={len(scens)}")
    ok_count = 0
    skip_count = 0
    for name, main, zc, gc in scens:
        reason = scenario_skip_reason([main, zc, gc], args.gcc)
        if reason:
            skip_count += 1
            print(f"  [skip] {name}: {reason}")
            continue
        ok, detail = check_scenario(name, main, zc, gc, args.levels, args.verbose,
                                    args.zerocc, args.gcc)
        status = "ok" if ok else "FAIL"
        print(f"  [{status}] {name}")
        for d in detail:
            if ok and not args.verbose:
                continue
            print(f"          {d}")
        if ok:
            ok_count += 1

    print("=" * 60)
    print(f"abi_interop: {ok_count}/{len(scens)} scenarios ok, "
          f"{skip_count} skipped (host/toolchain limits, listed above) "
          f"(each: gcc control + zerocc A/B at -O{args.levels})")
    return 0 if ok_count + skip_count == len(scens) else 1


if __name__ == "__main__":
    sys.exit(main())
