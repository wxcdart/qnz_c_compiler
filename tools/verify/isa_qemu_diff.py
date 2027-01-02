#!/usr/bin/env python3
"""ISA QEMU Differential Harness.

Exercises zerocc's RAW binary emitters for every target ISA by building a
static executable (ZC_RAW_AOT=1 forces the raw binary path for cross-targets)
and diffing its runtime behaviour -- stdout + exit code -- against a reference
built by the system cross-gcc, running BOTH under the matching
`qemu-*-static`. This is the differential test that was missing for the
aarch64/riscv raw emitters (the x86-64 raw path is the default AOT path).

Dependencies (required):
  - QEMU static binaries:  qemu-x86_64-static qemu-aarch64-static
                            qemu-riscv64-static qemu-riscv32-static
  - A uniform STATIC-MUSL reference per ISA, provided by the
    `musl-gcc-<arch>` wrappers installed by `tools/setup_musl_cross.sh`
    (builds static musl + a wrapper using the system cross-gcc for codegen).
    This gives one consistent libc baseline across all ISAs for the differential.

Usage:
    python3 tools/isa_qemu_diff.py                    # all ISAs
    python3 tools/isa_qemu_diff.py --isa aarch64      # one ISA
    python3 tools/isa_qemu_diff.py --only 07_float    # subset by name
    python3 tools/isa_qemu_diff.py --list
"""
import sys
from pathlib import Path

# Make the tools package importable so we can use find_repo_root.
sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
from tools import find_repo_root
from tools.verify.qemu_smoke import QemuSmokeError, qemu_env, verify_guest
import argparse
import concurrent.futures
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

REPO = find_repo_root()
ZEROC = REPO / "build" / "bin" / "zerocc"
TEST_DIR = REPO / "test" / "isa_qemu"
ILP32 = {"aarch32", "thumb", "riscv32"}
INT128_ORACLE_TESTS = {"167_overflow128.c", "168_bitfield128_ilp32.c", "271_int128_truth.c"}

# isa -> zerocc --target value, the static-musl reference wrapper, the QEMU
# runner, and the setup_musl_cross.sh args to (re)build that reference.
ISAS = {
    "x86_64":  dict(target="x86-64",  ref="musl-gcc-x86_64",  qemu="qemu-x86_64-static",
                    setup="--arch x86_64 --ccbin gcc-15 --host x86_64-linux-musl"),
    "aarch64": dict(target="aarch64", ref="musl-gcc-aarch64", qemu="qemu-aarch64-static",
                    setup="--arch aarch64 --ccbin aarch64-linux-gnu-gcc"),
    "aarch32": dict(target="aarch32", ref="musl-gcc-aarch32", qemu="qemu-arm-static",
                    ref_flags=["-mfp16-format=ieee"],
                    setup="--arch aarch32 --ccbin arm-linux-gnueabihf-gcc --host arm-linux-musleabihf"),
    # Same reference and runner as aarch32; zerocc emits Thumb-2 (Sprint 1407).
    "thumb":   dict(target="aarch32", zc_flags=["-mthumb"], ref="musl-gcc-aarch32",
                    qemu="qemu-arm-static", ref_flags=["-mfp16-format=ieee"],
                    setup="--arch aarch32 --ccbin arm-linux-gnueabihf-gcc --host arm-linux-musleabihf"),
    "riscv64": dict(target="riscv64", ref="musl-gcc-riscv64", qemu="qemu-riscv64-static",
                    setup="--arch riscv64 --ccbin riscv64-linux-gnu-gcc"),
    "riscv32": dict(target="riscv32", ref="musl-gcc-riscv32", qemu="qemu-riscv32-static",
                    setup="--arch riscv32 --ccbin riscv64-linux-gnu-gcc --extra '\''-march=rv32gc -mabi=ilp32d'\'' --host riscv32-linux-musl"),
}


def preflight(isas):
    """Return a list of missing tools for the requested ISAs."""
    missing = []
    if not ZEROC.exists():
        missing.append(f"{ZEROC} (run `make build/bin/zerocc` first)")
    for isa in isas:
        cfg = ISAS[isa]
        if shutil.which(cfg["ref"]) is None:
            missing.append(f"{cfg['ref']} (needed for {isa}); build it with "
                           f"tools/setup_musl_cross.sh {cfg['setup']}")
        if shutil.which(cfg["qemu"]) is None:
            missing.append(f"{cfg['qemu']} (needed for {isa})")
    return missing


def run(cmd, env=None, timeout=30, text=False):
    try:
        return subprocess.run(cmd, capture_output=True, text=text,
                              timeout=timeout, env=env)
    except subprocess.TimeoutExpired:
        return None


def build_zerocc(cfg, src, exe, opt_level, timeout=60):
    """Build a static executable via zerocc's AOT path (defaults to RAW binary emitter; ZC_TEXT_AOT=1 routes via text)."""
    return run([str(ZEROC), "--target", cfg["target"], *cfg.get("zc_flags", []), opt_level,
                str(src), "-o", str(exe)],
               env=dict(os.environ), timeout=timeout, text=True)


def reference_has_int128(cfg, probe):
    """Probe GCC's target type support, not an individual fixture failure."""
    r = run([cfg["ref"], *cfg.get("ref_flags", []), "-dM", "-E", "-x", "c",
             str(probe)], text=True)
    if r is None or r.returncode != 0:
        reason = "timed out" if r is None else snip(r.stderr)
        raise QemuSmokeError(f"{cfg['ref']} int128 capability probe: {reason}")
    return any(line.startswith("#define __SIZEOF_INT128__ ")
               for line in r.stdout.splitlines())


def build_ref(isa, cfg, src, exe, timeout=60):
    """Build the reference static-musl executable with the musl-gcc-<arch> wrapper."""
    libs = ["-lc"]
    if isa == "riscv32" and src.name in ("166_atomic_ll_ilp32.c", "277_atomic_wide_rhs.c"):
        libs.append("-latomic")  # RV32 GCC emits library calls for 64-bit atomics.
    # Old-style `()` calls are not C23; such fixtures name their standard.
    try:
        head = src.read_text(errors="replace").splitlines()[:15]
    except OSError:
        head = []  # the compiler reports the unreadable source
    std = ["-std=gnu17"] if any("isa-ref-std: gnu17" in line for line in head) else []
    return run([cfg["ref"], "-static", "-O2", *std, *cfg.get("ref_flags", []),
                str(src), "-o", str(exe), *libs], timeout=timeout, text=True)


def run_exe(cfg, exe, timeout=15):
    """Run an executable under the matching QEMU; return (stdout, exit, timed_out).
    stdout is RAW BYTES (a broken emitter can emit non-UTF8, so no text decode)."""
    try:
        r = subprocess.run([cfg["qemu"], str(exe)], capture_output=True,
                           timeout=timeout, env=qemu_env(cfg["target"]))
        return r.stdout, r.returncode, False
    except subprocess.TimeoutExpired:
        return b"", None, True


def norm(b):
    return (b or b"").strip()


def snip(s):
    return (s or "").strip()


def isa_opt_outs(test):
    """Read the existing per-ISA opt-outs from the fixture header."""
    try:
        head = test.read_text(errors="replace").splitlines()[:15]
    except OSError:
        # Leave unreadable files eligible so a failed build is not hidden.
        return set()
    opt_outs = set()
    for line in head:
        if "isa-skip" in line:
            body = line.split("isa-skip", 1)[1]
            body = body.split(":", 1)[1] if ":" in body else body
            opt_outs.update(tok.strip(",; ") for tok in
                            body.replace("/*", " ").replace("*/", " ").split())
    if "aarch32" in opt_outs:
        opt_outs.add("thumb")
    return opt_outs



def run_one(job):
    """One (isa, test) comparison. Returns (isa, name, kind, line) where
    kind is ok/mismatch/timeout/build-fail/skip. Sprint 986: workers
    run in separate processes; the parent merges in (isa, test) order
    so output and counts are identical to the serial run."""
    isa, test_name, work, opt_level, timeout, strict, skipped, use_oracle = job
    if skipped:
        return isa, test_name, "skip", f"  skip(isa)  {test_name:<18}"
    cfg = ISAS[isa]
    t = TEST_DIR / test_name
    exe_zc = Path(work) / f"{t.stem}_{isa}_zc"
    exe_rf = Path(work) / f"{t.stem}_{isa}_ref"
    bz = build_zerocc(cfg, t, exe_zc, "-O" + opt_level)
    if bz is None or bz.returncode != 0:
        if bz is not None and bz.returncode is not None and bz.returncode < 0:
            msg = f"zerocc crashed (signal {-bz.returncode})"
        else:
            msg = snip(bz.stderr.splitlines()[-1] if bz and bz.stderr else '')[:70]
        return isa, test_name, "build-fail", f"  BUILD-FAIL {test_name:<18} ({msg})"
    if use_oracle:
        # These fixtures print arithmetic values, not pointer sizes or layout.
        # The independent output was checked with GCC on x86-64, AArch64 and RV64.
        try:
            ro = t.with_suffix(".ilp32.stdout").read_bytes()
        except OSError as exc:
            return isa, test_name, "build-fail", f"  REF-FAIL   {test_name:<18} ({exc})"
        rrc, rto = 0, False
    else:
        br = build_ref(isa, cfg, t, exe_rf)
        if br is None or br.returncode != 0:
            return isa, test_name, "build-fail", (
                f"  REF-FAIL   {test_name:<18} "
                f"({snip(br.stderr.splitlines()[-1] if br and br.stderr else '')[:70]})")
    zo, zrc, zto = run_exe(cfg, exe_zc, timeout)
    if not use_oracle:
        ro, rrc, rto = run_exe(cfg, exe_rf, timeout)
    if zto or rto:
        return isa, test_name, "timeout", (
            f"  TIMEOUT    {test_name:<18} (zc_timeout={zto} ref_timeout={rto})")
    oracle_label = " (ILP32 output oracle)" if use_oracle else ""
    if norm(zo) == norm(ro) and zrc == rrc and (not strict or zrc >= 0):
        return isa, test_name, "ok", f"  ok         {test_name:<18} rc={zrc}{oracle_label}"
    zd = norm(zo)[:60].decode("utf-8", "replace")
    rd = norm(ro)[:60].decode("utf-8", "replace")
    return isa, test_name, "mismatch", (
        f"  MISMATCH   {test_name:<18} zc(rc={zrc})=<{zd}>  "
        f"ref(rc={rrc})=<{rd}>{oracle_label}")


def merge_results(isas, test_names, results):
    """Order worker results exactly as the serial loop printed them:
    ISA sections in request order, fixtures in sorted order. Returns
    (lines, counts) with counts[isa] = dict(ok, mismatch, timeout,
    build-fail). Deterministic regardless of completion order."""
    by_key = {(isa, name): (kind, line) for isa, name, kind, line in results}
    lines = []
    counts = {}
    for isa in isas:
        cfg = ISAS[isa]
        lines.append(f"\n=== {isa}  (zerocc target={cfg['target']}, "
                     f"ref={cfg['ref']} [static musl], run={cfg['qemu']}, "
                     f"RAW binary path) ===")
        c = {"ok": 0, "mismatch": 0, "timeout": 0, "build-fail": 0}
        for name in test_names:
            kind, line = by_key[(isa, name)]
            lines.append(line)
            if kind in c:
                c[kind] += 1
        n = sum(c.values())
        lines.append(f"  [{isa}] {c['ok']} ok, {c['mismatch']} mismatch, "
                     f"{c['timeout']} timeout, {c['build-fail']} build-fail  "
                     f"({n} tests)")
        counts[isa] = c
    return lines, counts


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--isa", dest="isas", nargs="+", default=list(ISAS),
                    choices=list(ISAS), help="ISAs to test (default: all)")
    ap.add_argument("--only", nargs="+", default=None,
                    help="only run test files whose name contains one of these")
    ap.add_argument("--opt-level", choices=("0", "1", "2", "3"), default="1",
                    help="ZeroCC optimization level (default: 1)")
    ap.add_argument("--strict", action="store_true",
                    help="also fail on build errors, unequal test selection, or crashes")
    ap.add_argument("--timeout", type=int, default=15, help="per-run timeout (s)")
    ap.add_argument("--text", action="store_true", help="use text assembly + cross-assembler escape hatch (ZC_TEXT_AOT=1)")
    ap.add_argument("--list", action="store_true", help="list test files and exit")
    ap.add_argument("--jobs", type=int,
                    default=int(os.environ.get("ZC_ISA_QEMU_JOBS", "0")),
                    help="parallel worker processes (0 = CPU count, "
                         "1 = serial; default from ZC_ISA_QEMU_JOBS)")
    ap.add_argument("--serial", action="store_true",
                    help="force the serial loop (same output as --jobs 1)")
    args = ap.parse_args()

    if args.text:
        os.environ["ZC_TEXT_AOT"] = "1"

    if not ZEROC.exists():
        print(f"[error] {ZEROC} not found -- run `make build/bin/zerocc` first")
        return 1

    tests = sorted(TEST_DIR.glob("*.c"))
    if args.only:
        tests = [t for t in tests if any(k in t.name for k in args.only)]
    if args.strict and args.only and any(
            not any(key in t.name for t in tests) for key in args.only):
        print("[error] some --only selectors matched no test files")
        return 1
    if args.list:
        for t in tests:
            print(t.name)
        return 0
    if not tests:
        print(f"[error] no tests in {TEST_DIR}")
        return 1

    missing = preflight(args.isas)
    if missing:
        print("MISSING DEPENDENCIES for QEMU differential testing:\n")
        for m in missing:
            print(f"  - {m}")
        print("\nInstall QEMU (qemu-user-static) and the per-ISA static-musl")
        print("reference via tools/setup_musl_cross.sh (see lines above) and re-run.")
        return 2

    opt_outs = {test: isa_opt_outs(test) for test in tests}
    oracle_isas = set()
    try:
        with tempfile.TemporaryDirectory(prefix="isa_qemu_smoke_") as smoke:
            probe = Path(smoke) / "ref_int128_macros.c"
            probe.write_text("")
            for isa in dict.fromkeys(args.isas):
                cfg = ISAS[isa]
                verify_guest(isa, [cfg["ref"]], cfg["qemu"], smoke, args.timeout)
                need_probe = isa in ILP32 and any(t.name in INT128_ORACLE_TESTS
                                                and isa not in opt_outs[t] for t in tests)
                if need_probe and not reference_has_int128(cfg, probe):
                    oracle_isas.add(isa)
    except QemuSmokeError as exc:
        print(f"[error] QEMU guest preflight failed: {exc}", file=sys.stderr)
        return 2

    work = Path(tempfile.mkdtemp(prefix="isa_qemu_"))
    expected = sum(isa not in opt_outs[test]
                   for isa in args.isas for test in tests)
    jobs = 1 if args.serial else (args.jobs or (os.cpu_count() or 1))
    jobs = max(1, jobs)
    job_list = [(isa, t.name, str(work), args.opt_level, args.timeout,
                 args.strict, isa in opt_outs[t], isa in oracle_isas and t.name in INT128_ORACLE_TESTS)
                for isa in args.isas for t in tests]
    if jobs == 1:
        results = [run_one(j) for j in job_list]
    else:
        with concurrent.futures.ProcessPoolExecutor(max_workers=jobs) as ex:
            results = list(ex.map(run_one, job_list))
    lines, counts = merge_results(args.isas, [t.name for t in tests], results)
    for line in lines:
        print(line)
    pass_ = sum(c["ok"] for c in counts.values())
    fail = sum(c["mismatch"] for c in counts.values())
    timeout = sum(c["timeout"] for c in counts.values())
    buildfail = sum(c["build-fail"] for c in counts.values())
    total = pass_ + fail
    print(f"\n=== TOTAL: {pass_} ok, {fail} mismatch, {timeout} timeout, "
          f"{buildfail} build-fail  ({total} isa-tests) ===")
    shutil.rmtree(work, ignore_errors=True)
    if args.strict and (pass_ != expected or fail or timeout or buildfail):
        print(f"[error] strict run required all {expected} eligible comparisons to pass")
        return 1
    return 0 if (fail == 0 and timeout == 0) else 1


if __name__ == "__main__":
    sys.exit(main())
