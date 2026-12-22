#!/usr/bin/env python3
"""Sprint 983: automatic landing-gate scope selection (AGENTS.md S9.5).

Decision table:
  MD/claim-only change        -> none   (style + OKF lint + claims)
  conflict-free disjoint      -> abbrev (make test + test-driver + catching)
  overlap / shared inputs     -> full   (clean build + test + driver + catching)
Shared inputs: Makefile, headers under src//include/, IR registry /
opcode tables, gate infrastructure under tools/verify/.
A cache hit cites the cached counts with its key (gate_cache.py);
CI runs the exact tree with ZC_GATE_CACHE=off.
Override: ZC_GATE_SCOPE=none|abbrev|full (or --scope).
"""
import argparse
import fnmatch
import os
import subprocess
import sys

SHARED_EXACT = {"Makefile"}
SHARED_PATTERNS = (
    "src/**/*.h", "include/**/*.h",
    "*registry*", "*opcode*table*", "tools/verify/*.py",
)
CATCHING = (
    ("src/zero_cc/linker/*", ["make test-baremetal"]),
    ("test/linker/*", ["make test-baremetal"]),
    ("src/zero_cc/parser/*", ["python3 tools/verify/diag_battery.py"]),
    ("src/zero_cc/semantic/*", ["python3 tools/verify/diag_battery.py"]),
    ("src/zero_cc/core/preprocessor*", ["make test-preproc"]),
    ("src/zero_cc/isa/*", ["make test-isa-qemu"]),
    ("test/isa_qemu/*", ["make test-isa-qemu"]),
    ("src/zero_cc/opt/*", ["make test-opt"]),
    ("src/zero_cc/simd/*", ["make test-opt"]),
)


def is_md_only(path):
    return path.endswith(".md") or path.startswith("in-flight/")


def glob_match(path, pat):
    return fnmatch.fnmatch(path, pat) or \
        fnmatch.fnmatch(path, pat.replace("**/", "*"))


def is_shared(path):
    if path in SHARED_EXACT:
        return True
    return any(glob_match(path, pat) for pat in SHARED_PATTERNS)


def catching_gates(changed, touch):
    gates = []
    for pat, cmds in CATCHING:
        if any(glob_match(p, pat) for p in changed) or \
           any(glob_match(t, pat) or glob_match(pat, t)
               for t in touch):
            for cmd in cmds:
                if cmd not in gates:
                    gates.append(cmd)
    return gates


def select(changed, touch=(), incoming=()):
    """Return (scope, catching) per the AGENTS.md decision table."""
    changed = list(changed)
    if changed and all(is_md_only(p) for p in changed):
        return "none", []
    overlap = bool(set(changed) & set(incoming))
    touch_hit = any(glob_match(p, t) for p in incoming for t in touch)
    shared = any(is_shared(p) for p in changed) or \
        any(is_shared(p) for p in incoming)
    scope = "full" if (overlap or touch_hit or shared) else "abbrev"
    return scope, catching_gates(changed, touch)


def git(*args):
    return subprocess.run(["git"] + list(args), capture_output=True,
                          text=True, check=True).stdout


def claim_touch(base, changed):
    touch = []
    for path in changed:
        if path.startswith("in-flight/") and path.endswith(".md"):
            try:
                text = git("show", f"{base}:{path}")
            except subprocess.CalledProcessError:
                continue
            in_touch = False
            for line in text.splitlines():
                if line.startswith("touch:"):
                    in_touch = True
                elif in_touch and line.startswith("  - "):
                    touch.append(line[4:].strip())
                elif in_touch and line and not line.startswith(" "):
                    in_touch = False
    return touch


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", default=os.environ.get("ZC_GATE_BASE",
                                                     "origin/main"))
    ap.add_argument("--scope", default=os.environ.get("ZC_GATE_SCOPE",
                                                      "auto"))
    ap.add_argument("--print", action="store_true", dest="print_only")
    args = ap.parse_args()

    merge_base = git("merge-base", args.base, "HEAD").strip()
    changed = git("diff", "--name-only", f"{args.base}...HEAD").split()
    changed += [line[3:] for line in
                git("status", "--porcelain").splitlines() if len(line) > 3]
    incoming = git("diff", "--name-only",
                   f"{merge_base}..{args.base}").split()
    touch = claim_touch(args.base, changed)
    scope, catching = select(changed, touch, incoming)
    if args.scope != "auto":
        scope = args.scope
    print(f"[gate-select] base={args.base} changed={len(changed)} "
          f"incoming={len(incoming)} touch={touch} scope={scope} "
          f"catching={catching}")
    if args.print_only:
        return 0
    cmds = []
    if scope == "full":
        cmds += ["make clean", "make musl"]
    if scope in ("abbrev", "full"):
        cmds += ["make test", "make test-driver"] + catching
    cmds += ["python3 tools/verify/style_check.py",
             "python3 tools/okf/okf.py lint", "make check-claims"]
    for cmd in cmds:
        print(f"[gate-select] $ {cmd}", flush=True)
        rc = subprocess.run(cmd, shell=True).returncode
        if rc != 0:
            print(f"[gate-select] FAILED rc={rc}: {cmd}")
            return rc
    print(f"[gate-select] scope={scope} all gates passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
