#!/usr/bin/env python3
"""Sprint 983: automatic landing-gate scope selection (AGENTS.md S9.5).

Decision table:
  Proven inert rebase        -> none   (style + OKF lint + claims)
  conflict-free disjoint      -> abbrev (make test + test-driver + catching)
  overlap / shared inputs     -> full   (clean build + test + driver + catching)
Shared inputs: Makefile, headers under src//include/, IR registry /
opcode tables, gate infrastructure under tools/verify/.
A cache hit cites the cached counts with its key (gate_cache.py);
CI runs the exact tree with ZC_GATE_CACHE=off.
Override: ZC_GATE_SCOPE=none|abbrev|full (or --scope);
none requires the same proof as automatic selection.
A candidate sitting directly on the current base with no tested-base
evidence (ZC_GATE_TESTED_BASE / --tested-base, the base it was
originally tested on) fails closed to full: a rebase hides incoming
changes from every diff, so an empty incoming set proves nothing.
"""
import argparse
import fnmatch
import hashlib
import os
from pathlib import Path
import re
import subprocess
import sys

SHARED_EXACT = {"Makefile"}
SHARED_PATTERNS = (
    "src/**/*.h", "include/**/*.h", "src/zero_cc/driver/*",
    "*registry*", "*opcode*table*", "tools/verify/*.py",
)
CATCHING = (
    ("README.md", ["make test-opcode-table"]),
    ("docs/ir_text_format.md", ["make test-opcode-table"]),
    ("docs/okf/isa-backends.md", ["make test-opcode-table"]),
    ("docs/results/native/*", ["make test-opcode-table"]),
    ("src/zero_cc/linker/*", ["make test-baremetal"]),
    ("test/linker/*", ["make test-baremetal"]),
    ("src/zero_cc/parser/*", ["python3 tools/verify/diag_battery.py"]),
    ("src/zero_cc/semantic/*", ["python3 tools/verify/diag_battery.py"]),
    ("src/zero_cc/core/preprocessor*", ["make test-preproc"]),
    ("src/zero_cc/isa/*", ["make test-isa-qemu"]),
    ("test/isa_qemu/*", ["make test-isa-qemu"]),
    ("src/zero_cc/opt/*", ["make test-opt", "make test-opt-contracts"]),
    ("src/zero_cc/simd/*", ["make test-opt", "make test-opt-contracts"]),
    ("tools/verify/opt_contracts_diff.py", ["make test-opt-contracts"]),
    ("src/zero_cc/ir/addr_mat.h", ["make test-pic"]),
    ("tools/verify/pic_stage1_diff.py", ["make test-pic"]),
    ("src/zero_cc/isa/x86/x86_tramp_pool.h", ["make test-nested-pool"]),
    ("src/zero_cc/ir/lowering/x86_tramp_pool_lower.h", ["make test-nested-pool"]),
    ("src/zero_cc/isa/tramp_asm.c", ["make test-nested-pool"]),
    ("src/zero_cc/isa/x86/x86_64_int128_atomic.c", ["make test-nested-pool"]),
    ("test/abi_interop/x86_wx_callback_pool/*", ["make test-nested-pool"]),
    ("src/zero_cc/driver/driver_mode_table.h", ["make test-driver-matrix"]),
    ("src/zero_cc/driver/elf_constructors.h", ["make test-driver-matrix"]),
    ("tools/verify/driver_mode_matrix.py", ["make test-driver-matrix"]),
    ("src/zero_cc/isa/tramp_plan.h", ["make test-emitter-diff"]),
    ("src/zero_cc/isa/tramp_stub.h", ["make test-emitter-diff"]),
    ("src/zero_cc/isa/tramp_asm.c", ["make test-emitter-diff"]),
    ("src/zero_cc/ir/lowering/mc/call.c", ["make test-emitter-diff"]),
    ("src/zero_cc/isa/x86/x86_64_asm_call.c", ["make test-emitter-diff"]),
    ("tools/verify/emitter_diff.py", ["make test-emitter-diff"]),
)


# Closed inventory of project bookkeeping. Other Markdown (e.g. README.md
# and the IR text spec) can feed verification. Unknown docs/assets are not
# assumed to have no reverse dependencies. These paths are still checked
# by style/OKF/claims as appropriate, even when compiler gates carry over.
PROSE_ONLY = frozenset({"IN-FLIGHT.md", "docs/CHANGELOG.md", "docs/okf/log.md",
                        "docs/okf-archive/log-2026.md"})
CLAIM_FILE = re.compile(r"in-flight/[0-9]+\.md\Z")


def inert_entries(raw):
    """Classify both sides of a NUL-delimited Git raw diff; no rename pairing."""
    fields = raw.split(b"\0")
    if fields.pop() != b"" or len(fields) % 2:
        return False
    for meta, name in zip(fields[::2], fields[1::2]):
        modes = meta.split(b" ")
        if (len(modes) != 5 or modes[4] not in {b"A", b"D", b"M"}
                or modes[0] not in {b":000000", b":100644"}
                or modes[1] not in {b"000000", b"100644"}):
            return False
        path = os.fsdecode(name)
        if path not in PROSE_ONLY and not CLAIM_FILE.fullmatch(path):
            return False
    return True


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


def select(changed, touch=(), incoming=(), *, inert_rebase=False,
           unknown_incoming=False):
    """Return (scope, catching); callers must prove any inert carry-over.

    unknown_incoming: the candidate sits directly on the current base
    with no tested-base evidence, so it may have been rebased over
    incoming changes that are no longer visible in any diff. Fail
    closed to full rather than classify on an empty incoming set.
    """
    changed = list(changed)
    if inert_rebase:
        return "none", []
    overlap = bool(set(changed) & set(incoming))
    touch_hit = any(glob_match(p, t) for p in incoming for t in touch)
    shared = any(is_shared(p) for p in changed) or \
        any(is_shared(p) for p in incoming)
    scope = "full" if (overlap or touch_hit or shared
                       or unknown_incoming) else "abbrev"
    return scope, catching_gates(changed + list(incoming), touch)


def git_bytes(*args):
    return subprocess.run(["git", *args], capture_output=True, check=True).stdout


def git(*args):
    return os.fsdecode(git_bytes(*args))


def revision(ref):
    return git("rev-parse", "--verify", "--end-of-options", f"{ref}^{{commit}}").strip()


def ancestor(older, newer):
    return subprocess.run(["git", "merge-base", "--is-ancestor", older, newer],
                          capture_output=True).returncode == 0


def diff_paths(a, b):
    return [os.fsdecode(p) for p in git_bytes(
        "diff", "--name-only", "--no-renames", "--no-ext-diff", "-z", a, b
    ).split(b"\0") if p]


def inert_between(a, b):
    return inert_entries(git_bytes("diff", "--raw", "--no-renames", "--no-ext-diff",
                                  "-z", a, b))


def prove_inert(tested_base, tested_head, base, head, compiler_sha, status):
    if status or tested_base == base or not re.fullmatch(r"[0-9a-f]{64}", compiler_sha):
        return False
    if not (ancestor(tested_base, tested_head) and ancestor(tested_base, base)
            and ancestor(base, head)):
        return False
    if not (inert_between(tested_base, base) and inert_between(tested_head, head)):
        return False
    compiler = Path(os.environ.get("BUILD_DIR", "build")) / "bin" / "zerocc"
    try:
        with compiler.open("rb") as handle:
            checksum = hashlib.sha256()
            for block in iter(lambda: handle.read(1024 * 1024), b""):
                checksum.update(block)
            return checksum.hexdigest() == compiler_sha
    except OSError:
        return False


def parse_claim_touch(text):
    """Touch globs from claim frontmatter, via the claim checker's parser.

    One parser for the claim format (Sprint 1405): inline lists and
    quoted strings mean the same here as in check_claims.py. An
    unparsable claim fails closed to a match-everything glob so overlap
    detection is never silently lost.
    """
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    from check_claims import parse_frontmatter
    try:
        data, _ = parse_frontmatter(text)
    except ValueError:
        return ["**"]
    touch = data.get("touch")
    if not isinstance(touch, list) or not all(
            isinstance(p, str) and p for p in touch):
        return ["**"]
    return touch


def claim_touch(base, changed):
    touch = []
    for path in changed:
        if path.startswith("in-flight/") and path.endswith(".md"):
            try:
                text = git("show", f"{base}:{path}")
            except subprocess.CalledProcessError:
                continue
            touch.extend(parse_claim_touch(text))
    return touch


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", default=os.environ.get("ZC_GATE_BASE",
                                                     "origin/main"))
    ap.add_argument("--scope", choices=("auto", "none", "abbrev", "full"),
                    default=os.environ.get("ZC_GATE_SCOPE", "auto"))
    ap.add_argument("--tested-base", default=os.environ.get("ZC_GATE_TESTED_BASE"))
    ap.add_argument("--tested-head", default=os.environ.get("ZC_GATE_TESTED_HEAD"))
    ap.add_argument("--tested-compiler-sha", default=os.environ.get("ZC_GATE_TESTED_COMPILER_SHA"))
    ap.add_argument("--print", action="store_true", dest="print_only")
    args = ap.parse_args()

    prior = (args.tested_base, args.tested_head, args.tested_compiler_sha)
    # Tested base alone is classification evidence (what the candidate
    # was originally based on, so incoming movement stays visible after
    # a rebase); inert carry-over still requires the full trio.
    if (args.tested_head or args.tested_compiler_sha) and not all(prior):
        ap.error("carry-over requires tested base, head and compiler SHA-256")
    try:
        base, head = revision(args.base), revision("HEAD")
        merge_base = git("merge-base", base, head).strip()
        local = git_bytes("status", "--porcelain=v1", "--no-renames", "-z",
                          "--untracked-files=all", "--ignore-submodules=none")
        changed = diff_paths(merge_base, head)
        changed.extend(os.fsdecode(line[3:]) for line in local.split(b"\0") if line)
        tested_base = revision(prior[0]) if prior[0] else None
        tested_head = revision(prior[1]) if prior[1] else None
        if tested_base and not ancestor(tested_base, base):
            ap.error("tested base must be an ancestor of the current base")
        if tested_head and not ancestor(tested_base, tested_head):
            ap.error("tested base must be an ancestor of the tested head")
        incoming = diff_paths(tested_base or merge_base, base)
        # Candidate directly on the current base with no tested-base
        # evidence: fresh branch or rebased candidate are
        # indistinguishable, and a rebase hides incoming changes from
        # every diff. Fail closed (Sprint 1403); supplying the original
        # tested base (even equal to the current base for a fresh
        # branch) restores classification.
        unknown_incoming = bool(not tested_base and merge_base == base
                                and (head != base or local))
        touch = claim_touch(base, changed)
        inert = bool(all(prior) and os.environ.get("ZC_GATE_CACHE") != "off" and
                     prove_inert(tested_base, tested_head, base, head, prior[2], local))
    except subprocess.CalledProcessError as exc:
        ap.error(f"cannot inspect Git revisions: {os.fsdecode(exc.stderr).strip()}")
    scope, catching = select(changed, touch, incoming, inert_rebase=inert,
                             unknown_incoming=unknown_incoming)
    if args.scope == "none" and not inert:
        ap.error("none requires a proven inert rebase of a green candidate")
    if args.scope != "auto":
        scope = args.scope
        catching = catching_gates(changed + incoming, touch) if scope != "none" else []
    print(f"[gate-select] base={base} head={head} changed={len(changed)} "
          f"incoming={len(incoming)} touch={touch} inert_rebase={inert} "
          f"unknown_incoming={unknown_incoming} scope={scope} "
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
