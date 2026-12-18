#!/usr/bin/env python3
"""Project run + behavior-diff gate (Verification & Scale, items #2/#3).

The compile gate (tools/project_diff.py) proves zerocc *accepts* the TUs.
This gate proves the code *runs*: it builds each project's own test program
with BOTH a reference gcc and zerocc, executes both with identical inputs,
and diffs stdout / stderr / exit code.  A case FAILS on any behavioral
mismatch - this is the "runs" + "matches" phase of the plan.

Projects (test/projects/*):
  cjson   - test.c demo + 20 selected Unity suites.
            Unity's setup stubs are __attribute__((weak)) in unity.c and
            overridden by tests/unity_setup.c - exercises weak-symbol
            resolution in both the AOT ELF objects and the JIT merge.
  zlib    - test/example.c (self-checking inflate/deflate/gz demo) and
            test/minigzip.c (compress + decompress round-trip on a fixed
            input; the compressed bytes must be identical to gcc's).
  sqlite  - shell.c + sqlite3.c CLI.  `--version` plus a deterministic
            SQL suite (test/projects/sqlite/sql_suite.sql: in-memory data,
            explicit ORDER BY, no clock/randomness).  The on-disk SQL suite
            now runs cleanly and matches gcc byte-for-byte across all
            statements, triggers, and views.

Modes:
  AOT     - zerocc <tus> -o bin   (default; the ELF objects are linked by
            the host ld, so weak/strong + local-linkage resolution is ld's)
  JIT     - zerocc --run <tus>    (in-process multi-TU merge; the merge
            applies the same weak/strong + internal-linkage rules)

JIT adds the same named cases: cJSON demo and Unity suites, zlib example
and minigzip round trip, and SQLite version and SQL suite on disk and in
memory. All selected cases must report exactly once.

Usage:
  python3 tools/verify/project_runs.py                     # AOT, all projects
  python3 tools/verify/project_runs.py --jit               # AOT + JIT
  python3 tools/verify/project_runs.py --projects cjson zlib
  python3 tools/verify/project_runs.py --projects sqlite
"""
import sys
from pathlib import Path

# Make the tools package importable so we can use find_repo_root.
sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
from tools import find_repo_root
import argparse
from collections import defaultdict
import os
import subprocess
import tempfile

ROOT = find_repo_root()
ZEROC = os.path.join(ROOT, "build", "bin", "zerocc")
CJ = "test/projects/cjson"
ZL = "test/projects/zlib"
SQ = "test/projects/sqlite"

ZLIB_LIB = ["adler32.c", "compress.c", "crc32.c", "deflate.c", "infback.c",
            "inffast.c", "inflate.c", "inftrees.c", "trees.c", "zutil.c",
            "uncompr.c", "gzlib.c", "gzread.c", "gzwrite.c", "gzclose.c"]


CJ_UNITY_TESTS = [
    "parse_number", "parse_array", "parse_string", "parse_object",
    "parse_value", "parse_examples", "parse_hex4", "parse_with_opts",
    "print_number", "print_array", "print_string", "print_object",
    "print_value", "readme_examples", "misc_tests",
    "cjson_add", "compare_tests", "json_patch_tests",
    "misc_utils_tests", "old_utils_tests",
]
# tests that need cJSON_Utils.c
CJ_UTILS_TESTS = {"cjson_add", "compare_tests", "json_patch_tests",
                  "misc_utils_tests", "old_utils_tests"}
# Keep selection separate from execution so a broken branch cannot quietly
# reduce the denominator. There are no deliberately skipped cases today.
PROJECT_CASES = {
    "cjson": ("demo", *CJ_UNITY_TESTS),
    "zlib": ("example", "minigzip"),
    "sqlite": ("--version", "sql-suite", "in-memory"),
}
SKIP_REASONS = {}
TIMEOUT = -999
LAUNCH_ERROR = -998


def labels(project, case, jit):
    prefix = f"{project} {case}"
    return (f"{prefix} [aot]", f"{prefix} [jit]") if jit else (f"{prefix} [aot]",)


def expected_labels(project, jit):
    return tuple(label for case in PROJECT_CASES[project]
                 for label in labels(project, case, jit))


def failed(labels_, detail):
    return [(label, False, detail) for label in labels_]


def run(cmd, timeout=600, stdin_data=None, cwd=ROOT):
    try:
        p = subprocess.run(cmd, capture_output=True, timeout=timeout,
                           input=stdin_data, cwd=cwd or ROOT)
        return p.returncode, p.stdout, p.stderr
    except subprocess.TimeoutExpired:
        return TIMEOUT, b"", b""
    except OSError as exc:
        return LAUNCH_ERROR, b"", str(exc).encode(errors="replace")


def command_failure(stage, outcome):
    rc, out, err = outcome
    if rc == 0:
        return None
    if rc == TIMEOUT:
        return f"{stage} timed out"
    reason = "could not start" if rc == LAUNCH_ERROR else f"exit {rc}"
    diagnostic = (err or out).decode(errors="replace").strip().splitlines()
    error_lines = [line.strip() for line in diagnostic
                   if "error" in line.lower() and not line.lstrip().startswith("error here")]
    excerpt = "; ".join(error_lines[:2]) if error_lines else (diagnostic[-1] if diagnostic else "")
    return f"{stage}: {reason}" + (f": {excerpt[:300]}" if excerpt else "")


def build_gcc(tus, out, flags=()):
    cmd = ["gcc", "-O1", *flags, *tus, "-o", out, "-lm"]
    return command_failure("GCC reference build", run(cmd))


def build_zerocc_aot(tus, out, flags=()):
    cmd = [ZEROC, "-O1", *flags, *tus, "-o", out]
    return command_failure("ZeroCC AOT build", run(cmd))


def run_bin(path, args=(), stdin_data=None, cwd=None):
    return run([path, *args], stdin_data=stdin_data, cwd=cwd)


def compare(gcc, zerocc):
    """These are success-path project cases: identical failures do not pass."""
    issues = [command_failure(stage, result) for stage, result in
              (("GCC reference run", gcc), ("ZeroCC run", zerocc))]
    if any(issues):
        return False, "; ".join(issue for issue in issues if issue)
    _, gso, gse = gcc
    _, zso, zse = zerocc
    if gso != zso:
        return False, f"stdout differs (gcc {len(gso)}B vs zerocc {len(zso)}B)"
    if gse != zse:
        return False, f"stderr differs (gcc {len(gse)}B vs zerocc {len(zse)}B)"
    return True, f"rc=0 out={len(gso)}B"


def run_jit(tus, flags, args=(), stdin_data=None, cwd=None):
    cmd = [ZEROC, "--run", "-O1", *flags, *tus]
    if args:
        cmd += ["--", *args]
    rc, so, se = run(cmd, stdin_data=stdin_data, cwd=cwd)
    if rc != 0:
        return rc, so, se
    # Filter compiler warnings from stderr so runtime output is compared.
    lines = [line for line in se.splitlines()
             if not (b": warning:" in line or b"<stdin>:" in line or
                     b"type-tag check:" in line or line.strip() == b"^")]
    return rc, so, b"\n".join(lines) + (b"\n" if lines else b"")


def run_program(names, tus, flags, work, stem, cwd=None):
    cwd = cwd or work
    gcc_bin = os.path.join(work, stem + "_gcc")
    zc_bin = os.path.join(work, stem + "_zc")
    error = build_gcc(tus, gcc_bin, flags)
    if error:
        return failed(names, error)
    gcc = run_bin(gcc_bin, cwd=cwd)
    error = command_failure("GCC reference run", gcc)
    if error:
        return failed(names, error)
    error = build_zerocc_aot(tus, zc_bin, flags)
    aot = (False, error) if error else compare(gcc, run_bin(zc_bin, cwd=cwd))
    out = [(names[0], *aot)]
    if len(names) == 2:
        out.append((names[1], *compare(gcc, run_jit(tus, flags, cwd=cwd))))
    return out


def cjson_case_tus(name):
    tus = [f"{CJ}/tests/{name}.c", f"{CJ}/tests/unity_setup.c",
           f"{CJ}/tests/unity/src/unity.c"]
    if name in CJ_UTILS_TESTS:
        tus.append(f"{CJ}/cJSON_Utils.c")
    return tus


def run_cjson(jit, work):
    flags = [part for directory in (f"{CJ}/tests", f"{CJ}/tests/unity/src", CJ)
             for part in ("-I", os.path.join(ROOT, directory))]
    rows = []
    for case in PROJECT_CASES["cjson"]:
        tus = ([f"{CJ}/test.c", f"{CJ}/cJSON.c"] if case == "demo" else cjson_case_tus(case))
        rows.extend(run_program(labels("cjson", case, jit),
                                [os.path.join(ROOT, t) for t in tus], flags, work, "cj_" + case,
                                cwd=os.path.join(ROOT, CJ, "tests")))
    return rows


def minigzip_roundtrip(invoke, side, work, source):
    compressed = invoke(["-c", str(source)])
    error = command_failure(f"{side} compression", compressed)
    if error or not compressed[1]:
        return None, error or f"{side} compression produced no output"
    base = Path(work, f"minigzip_{side}")
    base.with_suffix(".gz").write_bytes(compressed[1])
    error = command_failure(f"{side} decompression", invoke(["-d", str(base)]))
    if error or not base.is_file():
        return None, error or f"{side} decompression produced no file"
    return (compressed[1], base.read_bytes()), None


def compare_roundtrips(reference, candidate, data):
    gcc_comp, gcc_dec = reference
    zc_comp, zc_dec = candidate
    return (gcc_comp == zc_comp and gcc_dec == data and zc_dec == data,
            f"compressed bytes match: {gcc_comp == zc_comp}; "
            f"roundtrip matches input: gcc={gcc_dec == data} zerocc={zc_dec == data}")


def run_zlib(jit, work):
    src = Path(ROOT, ZL)
    flags = ["-I", str(src)]
    lib = [str(src / filename) for filename in ZLIB_LIB]
    rows = run_program(labels("zlib", "example", jit),
                       [*lib, str(src / "test/example.c")], flags, work, "zl_example")
    names = labels("zlib", "minigzip", jit)
    # Preserve the deterministic fallback for source bundles without a README.
    readme = src / "README"
    data = readme.read_bytes() if readme.exists() else b"ZeroCC zlib round trip.\n" * 100
    source = Path(work, "zl_in.bin")
    source.write_bytes(data)
    tus = [*lib, str(src / "test/minigzip.c")]
    gcc_bin = os.path.join(work, "zl_mg_g")
    zc_bin = os.path.join(work, "zl_mg_z")
    error = build_gcc(tus, gcc_bin, flags)
    if error:
        return rows + failed(names, error)
    gcc, error = minigzip_roundtrip(lambda args: run_bin(gcc_bin, args, cwd=work),
                                     "gcc", work, source)
    if error:
        return rows + failed(names, error)
    error = build_zerocc_aot(tus, zc_bin, flags)
    if not error:
        aot, error = minigzip_roundtrip(lambda args: run_bin(zc_bin, args, cwd=work),
                                        "aot", work, source)
    aot_result = (False, error) if error else compare_roundtrips(gcc, aot, data)
    rows.append((names[0], *aot_result))
    if jit:
        jitted, error = minigzip_roundtrip(lambda args: run_jit(tus, flags, args=args, cwd=work),
                                          "jit", work, source)
        jit_result = (False, error) if error else compare_roundtrips(gcc, jitted, data)
        rows.append((names[1], *jit_result))
    return rows


def run_sqlite(jit, work):
    tus = [f"{SQ}/shell.c", f"{SQ}/sqlite3.c"]
    gcc_bin = os.path.join(work, "sqlite_g")
    zc_bin = os.path.join(work, "sqlite_z")
    suite = Path(ROOT, SQ, "sql_suite.sql").read_bytes()
    error = build_gcc(tus, gcc_bin)
    if error:
        return failed(expected_labels("sqlite", jit), error)
    aot_error = build_zerocc_aot(tus, zc_bin)

    def inputs(case, side):
        if case == "--version":
            return [case], None
        if case == "in-memory":
            return [":memory:"], suite
        return [os.path.join(work, f"sqlite_{side}.db")], suite

    rows = []
    for case in PROJECT_CASES["sqlite"]:
        names = labels("sqlite", case, jit)
        args, data = inputs(case, "gcc")
        gcc = run_bin(gcc_bin, args, data)
        error = command_failure("GCC reference run", gcc)
        if error:
            rows.extend(failed(names, error))
            continue
        args, data = inputs(case, "aot")
        aot = (False, aot_error) if aot_error else compare(gcc, run_bin(zc_bin, args, data))
        rows.append((names[0], *aot))
        if jit:
            args, data = inputs(case, "jit")
            rows.append((names[1], *compare(gcc, run_jit(tus, [], args=args, stdin_data=data))))
    return rows


def audit_results(expected, actual):
    by_name = defaultdict(list)
    for name, ok, detail in actual:
        by_name[name].append((ok, detail))
    rows = []
    for name in dict.fromkeys(expected):
        found = by_name.pop(name, [])
        if not found:
            rows.append((name, False, "missing result"))
        elif len(found) != 1:
            rows.append((name, False, f"duplicate result ({len(found)} rows)"))
        else:
            ok, detail = found[0]
            if ok is None and (not detail or SKIP_REASONS.get(name) != detail):
                ok, detail = False, "undeclared skip"
            rows.append((name, ok, detail))
    unexpected = [f"unexpected result {name!r}" for name in by_name]
    return rows, unexpected


def main(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument("--projects", nargs="+", choices=tuple(PROJECT_CASES),
                    default=list(PROJECT_CASES))
    ap.add_argument("--jit", action="store_true",
                    help="also run the supported cases through zerocc --run")
    args = ap.parse_args(argv)
    if len(set(args.projects)) != len(args.projects):
        ap.error("each project may be selected only once")

    runners = {"cjson": run_cjson, "zlib": run_zlib, "sqlite": run_sqlite}
    rows = []
    unexpected = []
    try:
        with tempfile.TemporaryDirectory(prefix="zcruns_") as work:
            for proj in args.projects:
                expected = expected_labels(proj, args.jit)
                try:
                    directory = Path(work, proj)
                    directory.mkdir()
                    actual = (runners[proj](args.jit, str(directory)) if os.path.exists(ZEROC)
                              else failed(expected, f"missing {ZEROC}: build zerocc first"))
                except OSError as exc:
                    actual = failed(expected, f"project setup failed: {exc}")
                checked, extra = audit_results(expected, actual)
                rows.extend(checked)
                unexpected.extend(extra)
    except OSError as exc:
        rows = [row for proj in args.projects
                for row in failed(expected_labels(proj, args.jit), f"workspace failed: {exc}")]
        unexpected = []

    fail = sum(ok is False for _, ok, _ in rows)
    skip = sum(ok is None for _, ok, _ in rows)
    print()
    for label, ok, detail in rows:
        tag = "SKIP" if ok is None else "ok  " if ok else "FAIL"
        print(f"  [{tag}] {label:32s} {detail if not ok else ''}")
    for detail in unexpected:
        print(f"  [FAIL] {detail}")
    print()
    print(f"project-runs: {len(rows) - fail - skip}/{len(rows)} behavior matches "
          f"({fail} failures, {skip} skipped, {len(unexpected)} unexpected)")
    return 1 if fail or unexpected else 0


if __name__ == "__main__":
    sys.exit(main())
