#!/usr/bin/env python3
"""ZeroCC style checker (ruff-style, stdlib-only, fast).

Enforces the conventions in docs/coding_style.md for C files under the
include roots (default: src/ include/).  Two severities:

  error  - convention violation; counted, drives the exit code
  warn   - prescriptive; reported for awareness, does not drive the exit
           code (the existing tree has accepted legacy instances)

Rules
-----
  INC001 [error]  quoted include uses ../ or ./ path navigation
  INC002 [error]  quoted include resolved only from the file's own
                  directory (sibling/parent-relative) - use the
                  include-root relative form ("zero_cc/...")
  INC003 [error]  quoted project include resolves to no file under an
                  include root (typo / deleted file)
  INC010 [warn]   a system include appears after project includes
                  (prescribed order: sibling, system, project; the
                  existing tree is mixed and not churned)
  ANG001 [error]  project header included with angle brackets
  WS101  [error]  tab in leading whitespace (tree is uniformly spaced)
  WS102  [error*] trailing whitespace            (* --fix repairs)
  WS103  [error*] file does not end with a newline (* --fix repairs)
  HDR001 [error]  .h has no include guard (#pragma once or
                  #ifndef/#define pair before the first include)
  NAM001 [error]  top-level non-static function lacks a module prefix
                  (the <module>_<action> underscore pattern); `main`
                  exempt.  The tree uses per-module prefixes — zero_cc_*
                  for core library, opt_*, diag_*, type_*, stmt_*, ir_*,
                  lower_*, emit_*, elf_writer_*, vectorization_*, sem_*,
                  arena_*, <isa>_* for backends, pthread_* for the
                  <threads.h> emulation (mirroring the system API).
  STR010 [warn]   unbounded string call (strcpy/strcat/sprintf/gets);
                  house rule prefers the _n/snprintf forms when the
                  bound is not locally obvious. Function declarations and
                  the posix_libc.h libc pass-through wrappers are exempt
                  (not real calls). The tree is clean (0) as of Sprint 162.

  SIZ001 [error|warn]  file size (docs/coding_style.md 4.1). Soft limit 1500
                  lines, warning above 2500. A file listed in
                  tools/verify/style_baseline.json ("max_lines") is an
                  error only if it grows past its baseline entry; a file
                  with no entry is an error above 1500 lines. Every file
                  above 2500 lines is reported as a warning (standing debt).
                  `--update-baseline` only lowers entries (a ratchet).
  SIZ002 [warn]   function longer than 150 lines. Warn-only permanently
                  (no baseline, no ratchet): the count is in the summary,
                  `--sizes` lists them.
  PASS001 [error|warn]  optimizer pass file (src/zero_cc/opt/opt_*.c)
                  without the `/* PASS: ... */` header block within its
                  first 30 lines. Error for a file not listed in the
                  baseline ("pass_header_missing"), warning for listed
                  files (backfilled as they are touched).

Dormant-include allowlist (headers not yet created; see
docs/coding_style.md §2.1): zero_elf.h, zero_posix_baremetal.h

Usage:
  python3 tools/style_check.py            # check src/ include/
  python3 tools/style_check.py --fix      # repair WS102/WS103 in place
  python3 tools/style_check.py --dirs src include test
  python3 tools/style_check.py --quiet    # failures only

Exit code: 1 if any ERROR is found (after --fix where applicable), 0
otherwise.  Warnings never affect the exit code.
"""

import argparse
import json
import os
import re
import sys

# --------------------------------------------------------------------------
# Rule data
# --------------------------------------------------------------------------

INCLUDE_ROOTS = ("src", "include")

# Quoted includes that intentionally reference headers not yet created
# (dormant freestanding placeholders).  See coding_style.md §2.1.
DORMANT_INCLUDES = {"zero_elf.h", "zero_posix_baremetal.h"}

QUOTED_RE = re.compile(r'^(\s*)#\s*include\s*"([^"]+)"(.*)$')
ANGLED_RE = re.compile(r'^\s*#\s*include\s+<([^>]+)>')
PROJECT_ANGLED = re.compile(r'^(zero_cc|zero_elf|threads)\b')

FUNC_DEF_RE = re.compile(
    r'^(?:inline\s+)?(?:unsigned\s+|signed\s+|const\s+|struct\s+|enum\s+)*'
    r'([A-Za-z_]\w*)(?:\s*\*)?\s+([A-Za-z_]\w*)\s*\(')
FUNC_RET_KEYWORDS = {
    "if", "for", "while", "switch", "return", "sizeof", "else", "do", "goto",
}

UNSAFE_STR_RE = re.compile(r'\b(strcpy|strcat|sprintf|gets)\s*\(')

# STR010 false-positive handling. Two shapes are not real unbounded *calls*:
#  (a) a function *declaration* (a return type sits before the name — e.g.
#      `char* strcpy(`, `int sprintf(`); the virtual system headers declare the
#      libc API surface, they don't call it;
#  (b) the portability wrapper layer (posix_libc.h), where zero_posix_strcpy /
#      zero_posix_strcat deliberately forward to the libc unbounded functions on
#      the host path (they are the bounded path on freestanding) — flagging the
#      forwarding `return` is a false positive.
STR010_EXEMPT_BASENAMES = {"posix_libc.h"}
STR010_RETURN_TYPES = {
    "char", "int", "void", "size_t", "long", "unsigned", "signed", "short",
    "float", "double", "FILE", "const", "uint8_t", "int64_t",
}
STR010_STATEMENT_STARTERS = {
    "return", "if", "else", "while", "switch", "sizeof", "do", "case",
}


def _str010_false_positive(raw, match, path):
    """True when a STR010 match is a declaration or an intentional wrapper,
    not a real unbounded call (see the note above UNSAFE_STR_RE)."""
    if os.path.basename(path) in STR010_EXEMPT_BASENAMES:
        return True
    prefix = raw[:match.start()].rstrip()
    if not prefix:
        return False
    if prefix.endswith("*"):            # pointer return type: `char* strcpy(`
        return True
    m = re.search(r'([A-Za-z_]\w*)\s*$', prefix)
    if m and m.group(1) in STR010_RETURN_TYPES \
            and m.group(1) not in STR010_STATEMENT_STARTERS:
        return True                      # `int sprintf(`, `size_t strcpy(`, ...
    return False


# --------------------------------------------------------------------------
# Per-file checks
# --------------------------------------------------------------------------

def is_project_name(name):
    """Heuristic: does this include name refer to a project header?"""
    return bool(PROJECT_ANGLED.match(name))


def top_block_end(lines):
    """Index (0-based) of the first line outside the flat top include region.
    The region is: an optional leading include guard (pragma once, or an
    #ifndef/#define pair) followed by a run of #include / blank / comment
    lines. It stops at the first code line or non-include preprocessor
    directive (e.g. a conditional #if/#else/#endif or a stray #define) —
    includes after that point are conditional/intentional and out of scope
    for the INC010 ordering rule."""
    i, n = 0, len(lines)
    s0 = lines[0].strip() if n else ""
    if s0.startswith("#pragma once"):
        i = 1
    elif (s0.startswith("#ifndef") and i + 1 < n
          and lines[i + 1].strip().startswith("#define")):
        i = 2
    while i < n:
        s = lines[i].strip()
        if (s.startswith("#include") or s == ""
                or s.startswith("//") or s.startswith("/*")
                or s.startswith("*") or s.startswith("*/")):
            i += 1
        else:
            break
    return i


def check_file(path, fix=False):
    """Return (errors, warnings, n_fixed)."""
    errors, warnings = [], []
    data = open(path, "rb").read()
    txt = data.decode("utf-8", "replace")
    fixed_here = 0

    # --- whole-file whitespace rules (WS103 / WS102) --------------------
    ended_nl = txt.endswith("\n")
    body = txt.rstrip("\n")
    if not ended_nl:
        errors.append((0, "WS103", "file does not end with a newline"))
    lines = body.split("\n")
    trail = [(i + 1, l) for i, l in enumerate(lines) if l != l.rstrip()]
    for ln, l in trail:
        errors.append((ln, "WS102", "trailing whitespace"))
    if fix and (trail or not ended_nl):
        out = "\n".join(l.rstrip() for l in lines) + "\n"
        open(path, "w").write(out)
        fixed_here = len(trail) + (0 if ended_nl else 1)

    # --- line-based rules -------------------------------------------------
    saw_project = False
    inc_top_end = top_block_end(lines)   # INC010 scope: flat top region only
    file_stem = os.path.splitext(os.path.basename(path))[0]
    for i, raw in enumerate(lines, 1):
        if raw.startswith("\t"):
            errors.append((i, "WS101", "tab in leading whitespace"))

        m = QUOTED_RE.match(raw)
        if m:
            inc = m.group(2)
            if inc.startswith("../") or inc.startswith("./") or "/../" in inc or "/./" in inc:
                errors.append((i, "INC001", f'include uses path navigation: "{inc}"'))
                continue
            if inc in DORMANT_INCLUDES:
                continue
            here = os.path.normpath(os.path.join(os.path.dirname(path), inc))
            at_root = any(
                os.path.isfile(os.path.join(r, inc)) for r in INCLUDE_ROOTS)
            if not os.path.exists(here) and not at_root:
                errors.append((i, "INC003", f'include resolves to no file: "{inc}"'))
                continue
            if os.path.exists(here) and not at_root:
                errors.append((i, "INC002",
                               f'non-canonical include "{inc}" — use the '
                               f"include-root relative form (\"zero_cc/...\" or \"<root>/...\")"))
            # INC010 is reported on the system-include side below: the
            # prescribed order (sibling, system, project) is violated when
            # a system include follows a project include.
            # (sibling detection uses the basename — project includes are
            # root-relative, e.g. "zero_cc/semantic/decl.h" for decl.c)
            if os.path.splitext(os.path.basename(inc))[0] != file_stem:
                saw_project = True
            continue

        a = ANGLED_RE.match(raw)
        if a and is_project_name(a.group(1)):
            errors.append((i, "ANG001",
                           f"project header with angle brackets: <{a.group(1)}>"))
            continue
        if a:
            # INC010: a system include after the first project include,
            # within the flat top include region (exempt: files that only
            # use system headers; conditional includes below the top region
            # are intentional, e.g. the freestanding #if __has_include
            # fallback in elf_emitter.h).
            if saw_project and i <= inc_top_end:
                warnings.append((i, "INC010",
                                 "system include after project includes "
                                 "(prescribed order: sibling, system, project)"))
            continue

        # NAM001: top-level non-static function definition/declaration
        if raw[:1].isalpha() and not raw.startswith(
                ("static", "typedef", "struct", "enum", "union",
                 "#", "/*", "*", "//", "extern")):
            fm = FUNC_DEF_RE.match(raw)
            if fm:
                ret, name = fm.groups()
                if ret in FUNC_RET_KEYWORDS:
                    continue
                if name == "main":
                    continue
                if "_" not in name:
                    errors.append((i, "NAM001",
                                   f"top-level function '{name}' lacks a "
                                   "module prefix (<module>_<action>)"))

        sm = UNSAFE_STR_RE.search(raw)
        if sm and not raw.lstrip().startswith(("//", "*", "/*")) \
                and not _str010_false_positive(raw, sm, path):
            warnings.append((i, "STR010",
                             f"unbounded string call '{sm.group(1)}' "
                             f"(prefer the _n/snprintf form when the bound is not obvious)"))

    # --- HDR001: .h must have a guard -------------------------------------
    if path.endswith(".h"):
        has_pragma = False
        has_ifndef = False
        seen_include = False
        for line in lines:
            s = line.strip()
            if s.startswith("#pragma once"):
                has_pragma = True
                break
            if s.startswith("#ifndef"):
                name = s.split()[-1] if len(s.split()) > 1 else ""
                # find matching #define within a few lines
                idx = lines.index(line)
                for l2 in lines[idx + 1: idx + 5]:
                    l2 = l2.strip()
                    if l2.startswith("#define") and name and name in l2:
                        has_ifndef = True
                        break
                    if l2 and not l2.startswith(("#", "*", "/*")):
                        break
                break
            if s.startswith("#include"):
                seen_include = True
                break
            if s and not s.startswith(("#", "*", "/*", "//")):
                break  # code before any guard
        if not (has_pragma or has_ifndef):
            errors.append((1, "HDR001",
                           "header has no include guard (#pragma once or #ifndef/#define)"))

    return errors, warnings, fixed_here



# --------------------------------------------------------------------------
# Size and pass-header rules (SIZ001 / SIZ002 / PASS001)
# --------------------------------------------------------------------------

SIZE_SOFT = 1500
SIZE_WARN = 2500
FUNC_SOFT = 150
BASELINE_PATH = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                             "style_baseline.json")
_FUNC_START = re.compile(r"^[A-Za-z_][^;]*\)\s*\{\s*$")
_NOT_FUNC = ("if", "for", "while", "switch", "else", "do", "typedef", "struct",
             "union", "enum", "return")


def load_baseline():
    try:
        with open(BASELINE_PATH) as f:
            data = json.load(f)
    except (OSError, ValueError):
        data = {}
    data.setdefault("max_lines", {})
    data.setdefault("pass_header_missing", [])
    return data


def long_functions(lines):
    """Heuristic: a top-level definition starts at column 0 and ends at the
    next line that is exactly '}' (K&R layout, the house style)."""
    out = []
    start = None
    name = ""
    for i, l in enumerate(lines):
        if start is None:
            if _FUNC_START.match(l) and l.split()[0] not in _NOT_FUNC:
                start, name = i, l.strip()
        elif l.rstrip() == "}":
            n = i - start + 1
            if n > FUNC_SOFT:
                out.append((start + 1, n, name))
            start = None
    return out


def is_pass_file(path):
    norm = path.replace(os.sep, "/")
    return ("/zero_cc/opt/" in "/" + norm or "/zero_cc/simd/" in "/" + norm) \
        and os.path.basename(norm).startswith("opt_") and norm.endswith(".c")


def size_checks(path, lines, baseline):
    """Return (errors, warnings, long_funcs, pass_missing_is_error_or_None)."""
    errors, warnings = [], []
    norm = path.replace(os.sep, "/")
    n = len(lines)
    limit = baseline["max_lines"].get(norm)
    if limit is not None:
        if n > limit:
            errors.append((1, "SIZ001",
                           f"file grew to {n} lines (baseline {limit}); split it or shrink it"))
    elif n > SIZE_SOFT:
        errors.append((1, "SIZ001",
                       f"{n} lines exceeds the {SIZE_SOFT}-line soft limit for files without a baseline entry"))
    if n > SIZE_WARN:
        warnings.append((1, "SIZ001", f"{n} lines exceeds {SIZE_WARN} (standing debt)"))
    pass_state = None
    if is_pass_file(path):
        head = "\n".join(lines[:30])
        if "/* PASS:" not in head:
            if norm in baseline["pass_header_missing"]:
                pass_state = "warn"
                warnings.append((1, "PASS001", "pass file has no /* PASS: ... */ header (baselined)"))
            else:
                errors.append((1, "PASS001", "pass file has no /* PASS: ... */ header in its first 30 lines"))
    return errors, warnings


def write_baseline(files_info, ratchet_only=True, init=False):
    """files_info: {norm_path: (nlines, has_pass_header_or_None)}."""
    base = load_baseline()
    if init:
        base = {"max_lines": {}, "pass_header_missing": []}
        for p, (n, ph) in sorted(files_info.items()):
            if n > SIZE_SOFT:
                base["max_lines"][p] = n
            if ph is False:
                base["pass_header_missing"].append(p)
    else:
        for p in list(base["max_lines"]):
            cur = files_info.get(p)
            if cur is None or cur[0] <= SIZE_SOFT:
                del base["max_lines"][p]
            elif cur[0] < base["max_lines"][p]:
                base["max_lines"][p] = cur[0]
        base["pass_header_missing"] = [p for p in base["pass_header_missing"]
                                       if p in files_info and files_info[p][1] is False]
    with open(BASELINE_PATH, "w") as f:
        json.dump(base, f, indent=1, sort_keys=True)
        f.write("\n")

# --------------------------------------------------------------------------
# Driver
# --------------------------------------------------------------------------

def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--dirs", nargs="+", default=list(INCLUDE_ROOTS),
                    help="directories to scan (default: src include)")
    ap.add_argument("--fix", action="store_true",
                    help="repair WS102 (trailing whitespace) and "
                         "WS103 (missing final newline) in place")
    ap.add_argument("--quiet", action="store_true", help="print failures only")
    ap.add_argument("--sizes", action="store_true",
                    help="list oversized files, long functions and baselined pass files")
    ap.add_argument("--update-baseline", action="store_true",
                    help="lower baseline entries to current sizes (never raises or adds)")
    ap.add_argument("--init-baseline", action="store_true",
                    help="(re)create tools/verify/style_baseline.json from the current tree")
    args = ap.parse_args()

    files = []
    for d in args.dirs:
        for dp, _, ns in os.walk(d):
            for n in sorted(ns):
                if n.endswith((".c", ".h")):
                    files.append(os.path.join(dp, n))

    baseline = load_baseline()
    n_err = n_warn = n_fixed = 0
    n_longfn = 0
    long_list = []
    info = {}
    for p in files:
        errs, warns, fixed = check_file(p, fix=args.fix)
        n_fixed += fixed
        with open(p, "rb") as fh:
            flines = fh.read().decode("utf-8", "replace").rstrip("\n").split("\n")
        e2, w2 = size_checks(p, flines, baseline)
        errs += e2
        # per-file PASS001 baseline warnings and SIZ001 debt are summarized, not printed
        quiet_codes = ("PASS001", "SIZ001")
        listed = [w for w in w2 if w[1] in quiet_codes]
        warns += [w for w in w2 if w[1] not in quiet_codes]
        for w in listed:
            n_warn += 1
            if args.sizes:
                print(f"{p}:{w[0]}: [{w[1]}, warn] {w[2]}")
        lf = long_functions(flines)
        n_longfn += len(lf)
        for ln, n, nm in lf:
            long_list.append((p, ln, n, nm))
        info[p.replace(os.sep, "/")] = (
            len(flines),
            (("/* PASS:" in "\n".join(flines[:30])) if is_pass_file(p) else None))
        for ln, code, msg in sorted(errs):
            n_err += 1
            if not args.quiet or code not in ("WS102", "WS103"):
                print(f"{p}:{ln}: [{code}, error] {msg}")
        for ln, code, msg in sorted(warns):
            n_warn += 1
            if not args.quiet:
                print(f"{p}:{ln}: [{code}, warn] {msg}")

    if args.sizes:
        for p, ln, n, nm in sorted(long_list, key=lambda t: -t[2]):
            print(f"{p}:{ln}: [SIZ002, warn] function {n} lines: {nm[:90]}")
    if args.init_baseline:
        write_baseline(info, init=True)
        print("style_check: baseline written to " + BASELINE_PATH)
    elif args.update_baseline:
        write_baseline(info)
        print("style_check: baseline ratcheted in " + BASELINE_PATH)

    print(f"\nstyle_check: {len(files)} files, {n_err} error(s), "
          f"{n_warn} warning(s)" + (f", {n_fixed} line(s) fixed" if args.fix else "")
          + f"; {n_longfn} function(s) over {FUNC_SOFT} lines (SIZ002, warn-only, --sizes lists them)")
    return 1 if n_err else 0


if __name__ == "__main__":
    sys.exit(main())
