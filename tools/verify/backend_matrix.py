#!/usr/bin/env python3
"""Check/regenerate backend vtable wiring and evidence-scoped support docs.

The vtable wiring inventory says which groups are attached, not which
features work. backend_support.json declares profiles, named checks, and
operation-level capabilities separately. No run result is inferred.
"""
import argparse
import json
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tools import find_repo_root

REPO = find_repo_root()
GROUPS = ["core", "simd128", "simd256", "avx512", "sve", "rvv", "int128"]
BACKENDS = [
    ("x86-64", "src/zero_cc/isa/x86/x86_64.c", None),
    ("aarch64", "src/zero_cc/isa/aarch64/aarch64.c", None),
    ("aarch32", "src/zero_cc/isa/aarch32/aarch32.c", None),
    ("riscv64", "src/zero_cc/isa/riscv/riscv64.c", None),
    ("riscv32", "src/zero_cc/isa/riscv/riscv32.c", "riscv64"),
]
START = "<!-- zc-backend-matrix:start -->"
END = "<!-- zc-backend-matrix:end -->"


def matrix(repo=REPO):
    out = {}
    for name, rel, inherit in BACKENDS:
        text = (repo / rel).read_text()
        have = {"core"}
        for g in GROUPS[1:]:
            if re.search(r"\.%s\s*=\s*&" % g, text) or \
               re.search(r"_backend\.%s\s*=\s*&" % g, text):
                have.add(g)
        if inherit:
            have |= out[inherit]
        out[name] = have
    return out


def render(m):
    lines = [START,
             "| Backend | " + " | ".join(GROUPS) + " |",
             "| :--- | " + " | ".join(":---:" for _ in GROUPS) + " |"]
    for name, _, _ in BACKENDS:
        lines.append("| %s | %s |" % (name, " | ".join(
            "yes" if g in m[name] else "—" for g in GROUPS)))
    lines.append(END)
    return "\n".join(lines)


SUPPORT_START = "<!-- zc-backend-support:start -->"
SUPPORT_END = "<!-- zc-backend-support:end -->"
TIERS = {"alpha": "Verified (Alpha)", "experimental": "Experimental"}
KINDS = {"structural": "Structural", "codegen": "Codegen", "executed": "Execution"}
MODES = {"format", "jit", "raw", "text"}
ID = re.compile(r"[a-z0-9]+(?:-[a-z0-9]+)*")
SLOT = re.compile(r"([a-z][a-z0-9_]*)\.([a-z][a-z0-9_]*)")


def unique_keys(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError(f"duplicate manifest key {key!r}")
        result[key] = value
    return result


def fields(row, expected, context):
    if not isinstance(row, dict) or set(row) != set(expected.split()):
        raise ValueError(f"{context}: expected fields {expected}")


def list_of_words(value, context):
    if (not isinstance(value, list) or not value or
            not all(isinstance(x, str) and ID.fullmatch(x) for x in value) or
            len(set(value)) != len(value)):
        raise ValueError(f"{context}: expected a nonempty list of unique IDs")
    return value


def rows_by_id(rows, context, keys):
    if not isinstance(rows, list) or not rows:
        raise ValueError(f"{context}: expected at least one row")
    out = {}
    for row in rows:
        fields(row, keys, context)
        ident = row["id"]
        if not isinstance(ident, str) or not ID.fullmatch(ident) or ident in out:
            raise ValueError(f"{context}: invalid or duplicate ID {ident!r}")
        out[ident] = row
    return out


def one_line(text, context):
    if (not isinstance(text, str) or not text.strip() or
            any(c in text for c in "\r\n|<>")):
        raise ValueError(f"{context}: expected single-line Markdown without HTML or table separators")


def registered_backends(repo):
    text = (repo / "src/zero_cc/isa/backend_registry.c").read_text()
    get_backend = re.search(r"zero_cc_get_backend\(ZeroCCISA isa\) \{(.*?)\n\}", text, re.S)
    if not get_backend:
        raise ValueError("cannot read the initialized backend registry")
    keys = re.findall(r"case (ISA_[A-Z0-9_]+)\s*:", get_backend[1])
    if len(keys) != len(set(keys)):
        raise ValueError("duplicate registry ISA case")
    wired = {"ISA_" + name.upper().replace("-", "_") for name, _, _ in BACKENDS}
    if set(keys) != wired:
        raise ValueError("wiring inventory and initialized backend registry disagree")
    return {name for name, _, _ in BACKENDS}


def load_support(repo=REPO):
    data = json.loads((repo / "tools/verify/backend_support.json").read_text(),
                      object_pairs_hook=unique_keys)
    fields(data, "schema profiles checks capabilities", "manifest")
    if type(data["schema"]) is not int or data["schema"] != 1:
        raise ValueError("manifest: unsupported schema")
    profiles = rows_by_id(data["profiles"], "profiles", "id backend platform abi label tier checks notes")
    checks = rows_by_id(data["checks"], "checks", "id kind target profiles modes environment requires")
    known_backends = registered_backends(repo)
    makefile = (repo / "Makefile").read_text()
    for ident, row in checks.items():
        for key in ("environment", "requires"):
            one_line(row[key], f"{ident} {key}")
        if row["kind"] not in KINDS:
            raise ValueError(f"{ident}: invalid evidence kind")
        if not set(list_of_words(row["profiles"], ident)) <= profiles.keys():
            raise ValueError(f"{ident}: unknown evidence profile")
        if not set(list_of_words(row["modes"], ident)) <= MODES:
            raise ValueError(f"{ident}: unknown evidence mode")
        target = row["target"]
        if not isinstance(target, str) or not ID.fullmatch(target) or not re.search(
                rf"^{re.escape(target)}\s*:", makefile, re.M):
            raise ValueError(f"{ident}: unknown Make gate {target!r}")
        if "format" in row["modes"] and row["kind"] != "structural":
            raise ValueError(f"{ident}: format inspection cannot be execution evidence")
    platform_keys = set()
    for ident, row in profiles.items():
        for key in ("abi", "label", "notes"):
            one_line(row[key], f"{ident} {key}")
        if row["backend"] not in known_backends or row["platform"] not in ("linux", "windows", "darwin"):
            raise ValueError(f"{ident}: unknown backend/platform")
        profile_key = row["backend"], row["platform"], row["abi"]
        if profile_key in platform_keys:
            raise ValueError(f"{ident}: duplicate backend/platform/ABI")
        platform_keys.add(profile_key)
        if row["tier"] not in TIERS or (row["tier"] == "alpha" and ident != "linux-x86-64"):
            raise ValueError(f"{ident}: unsupported tier; a gate does not promote a profile")
        for check in list_of_words(row["checks"], ident):
            if check not in checks or ident not in checks[check]["profiles"]:
                raise ValueError(f"{ident}: unknown or wrong-profile check {check!r}")
    if {r["backend"] for r in profiles.values() if r["platform"] == "linux"} != known_backends:
        raise ValueError("manifest: Linux target profiles must cover the backend registry")
    if profiles.get("linux-x86-64", {}).get("tier") != "alpha":
        raise ValueError("manifest: retain the native Linux x86-64 Alpha tier")
    capabilities = {}
    if not isinstance(data["capabilities"], list):
        raise ValueError("manifest: expected capabilities list")
    for row in data["capabilities"]:
        fields(row, "profile feature mode slot flag checks", "capabilities")
        profile, feature, mode = key = row["profile"], row["feature"], row["mode"]
        slot = SLOT.fullmatch(row["slot"]) if isinstance(row["slot"], str) else None
        if (profile not in profiles or feature != "rvv-vsetvli" or profile != "linux-riscv64" or
                mode not in ("raw", "text") or key in capabilities or not slot or
                slot[1] != "rvv" or slot[2].endswith("_asm") != (mode == "text") or row["flag"] != "-mrvv"):
            raise ValueError(f"{key}: invalid or duplicate VSETVLI pilot row")
        kinds = set()
        for ident in list_of_words(row["checks"], str(key)):
            if ident not in checks or profile not in checks[ident]["profiles"] or mode not in checks[ident]["modes"]:
                raise ValueError(f"{key}: unknown or wrong-profile/mode check {ident!r}")
            kinds.add(checks[ident]["kind"])
        if kinds != KINDS.keys():
            raise ValueError(f"{key}: requires distinct structural, codegen and execution checks")
        capabilities[key] = row
    if len(capabilities) != 2:
        raise ValueError("VSETVLI pilot requires exactly one raw and one text row")
    return profiles, checks, capabilities


def render_support(profiles, checks):
    lines = [SUPPORT_START,
             "The checks below describe coverage, not pass results for this revision. A skipped check is not a pass. "
             "Cross execution under QEMU is not execution on a native OS or device.", "",
             "| Target | ABI | Tier | Checks | Notes |",
             "| :--- | :--- | :--- | :--- | :--- |"]
    for row in profiles.values():
        labels = []
        for ident in row["checks"]:
            check = checks[ident]
            label = f"{KINDS[check['kind']]}: `make {check['target']}`"
            if label not in labels:
                labels.append(label)
        lines.append(f"| **{row['label']}** | {row['abi']} | **{TIERS[row['tier']]}** | "
                     f"{'; '.join(labels)} | {row['notes']} |")
    return "\n".join(lines + [SUPPORT_END])


def render_capabilities(wiring, checks, capabilities):
    lines = render(wiring).splitlines()[:-1]
    lines[1:1] = ["Vtable groups wired (not feature support). The `rvv` group can hold shared helpers; "
                  "a wired group or inherited pointer does not establish that an RVV operation works.", ""]
    lines += ["", "Operation-level pilot (checks, not run results):", "",
              "| Profile | Operation | Mode | Required slot | Flag | Evidence checks |",
              "| :--- | :--- | :--- | :--- | :--- | :--- |"]
    for (profile, feature, mode), row in capabilities.items():
        labels = []
        for ident in row["checks"]:
            check = checks[ident]
            labels.append(f"{KINDS[check['kind']]}: {check['environment']} ({check['requires']})")
        lines.append(f"| {profile} | {feature} | {mode} | `{row['slot']}` | `{row['flag']}` | "
                     f"{'<br>'.join(labels)} |")
    return "\n".join(lines + [END])


def update_block(original, start, end, block):
    if original.count(start) != 1 or original.count(end) != 1:
        raise ValueError(f"expected exactly one pair of markers for {start}")
    before, _, rest = original.partition(start)
    _, sep, after = rest.partition(end)
    if not sep:
        raise ValueError(f"markers out of order for {start}")
    return before + block + after


def run(repo, *, write=False, probe_header=False):
    profiles, checks, capabilities = load_support(repo)
    if probe_header:
        for (_, _, mode), row in sorted(capabilities.items()):
            group, slot = row["slot"].split(".")
            print(f"#define ZC_VSETVLI_{mode.upper()}(be) ((be)->{group}->{slot})")
        return 0
    wiring = matrix(repo)
    documents = [
        (repo / "docs/okf/isa-backends.md", START, END, render_capabilities(wiring, checks, capabilities)),
        (repo / "README.md", SUPPORT_START, SUPPORT_END, render_support(profiles, checks)),
    ]
    changes = []
    for path, start, end, block in documents:
        original = path.read_bytes().decode("utf-8")
        updated = update_block(original, start, end, block)
        if updated != original:
            changes.append((path, updated))
    for name, _, _ in BACKENDS:
        if f"`{name}`" not in (repo / "README.md").read_text():
            raise ValueError(f"README target list missing `{name}`")
    if changes and not write:
        for path, _ in changes:
            print(f"{path.name}: generated backend support text is stale; run backend_matrix.py --write",
                  file=sys.stderr)
        return 1
    for path, updated in changes:
        path.write_bytes(updated.encode("utf-8"))
    print("backend_matrix: vtable wiring and evidence-scoped support docs match")
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--write", action="store_true")
    mode.add_argument("--check", action="store_true")
    mode.add_argument("--probe-header", action="store_true")
    args = parser.parse_args()
    try:
        return run(REPO, write=args.write, probe_header=args.probe_header)
    except (OSError, ValueError, TypeError) as exc:
        print(f"backend_matrix: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
