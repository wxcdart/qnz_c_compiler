#!/usr/bin/env python3
"""In-flight sprint claim checker (Sprint 970).

Claims are per-sprint files ``in-flight/NNN.md`` on main; ``IN-FLIGHT.md``
is a generated index (``--write-index``). Schema and rules live in
``in-flight/README.md``. Stdlib only; the frontmatter parser accepts the
small YAML subset the schema uses (scalars, inline ``[]`` lists, block
lists, quoted strings) and rejects anything else.

Modes:
  (default)        validate claims + generated index + plan-doc prose
                   in the working tree (Sprint 1390: plan docs must not
                   restate claim status/expiry; that drifts within
                   hours, so prose points at ``in-flight/NNN.md`` and
                   the generated ``IN-FLIGHT.md`` instead)
  --write-index    regenerate IN-FLIGHT.md from the claim files
  --range A..B     additionally verify landing commits in the range:
                   a product commit whose subject names ``Sprint NNN``
                   must delete ``in-flight/NNN.md`` in the same commit
                   and touch every page in the claim's ``okf_impact``
                   (unless ``okf_impact: none``). Coordination commits
                   (only ``in-flight/*`` / ``IN-FLIGHT.md`` touched) are
                   exempt. Bootstrap exception: the migration commit
                   that introduces ``in-flight/README.md`` (Sprint 970,
                   claimed under the old hand-edited table) and any
                   commit whose parent predates the claim system are
                   exempt from the deletion rule; every later product
                   commit is not, claimed or not.
"""
import argparse
import fnmatch
import re
import subprocess
import sys
from datetime import datetime, timedelta, timezone
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
from tools import find_repo_root  # noqa: E402

STATUSES = ("claimed", "implementing", "gating", "parked")
GATES = ("standard", "md-only", "full")
REQUIRED = ("sprint", "title", "owner", "status", "base",
            "claimed_at", "expires_at", "touch", "okf_impact")
DEFAULT_EXPIRY_DAYS = 7

# Plan docs whose prose must not restate live claim status/expiry
# (Sprint 1367 removed the restatements; Sprint 1390 enforces it).
# Changelog, OKF log, and archives are dated history and excluded.
PLAN_DOCS = ("docs/development_plan.md", "docs/joint_hardening_plan.md",
             "docs/windows.md", "docs/ARCHITECTURE.md", "README.md",
             "AGENTS.md")
PROSE_DRIFT = (
    re.compile(r"\b(?:sprint )?\d{3,4}\s+(?:parked|claimed)\b", re.I),
    re.compile(r"\bexpires\s+\d{4}-\d{2}-\d{2}\b", re.I),
    re.compile(r"\bparked claim expires\b", re.I),
)


# ---------------------------------------------------------------- parsing

def _scalar(text):
    text = text.strip()
    if len(text) >= 2 and text[0] == text[-1] and text[0] in "\"'":
        return text[1:-1]
    if text.startswith("[") and text.endswith("]"):
        inner = text[1:-1].strip()
        if not inner:
            return []
        return [_scalar(part) for part in inner.split(",")]
    if re.fullmatch(r"-?\d+", text):
        return int(text)
    return text


def parse_frontmatter(text, where="claim"):
    """Parse the schema's YAML subset. Returns (dict, body) or raises."""
    lines = text.splitlines()
    if not lines or lines[0].strip() != "---":
        raise ValueError(f"{where}: missing opening --- frontmatter")
    data = {}
    i = 1
    while i < len(lines):
        line = lines[i]
        if line.strip() == "---":
            return data, "\n".join(lines[i + 1:])
        if not line.strip() or line.lstrip().startswith("#"):
            i += 1
            continue
        m = re.match(r"^([A-Za-z_][A-Za-z0-9_]*):\s*(.*?)\s*$", line)
        if not m:
            raise ValueError(f"{where}: bad frontmatter line {i + 1}: {line!r}")
        key, value = m.group(1), m.group(2)
        if key in data:
            raise ValueError(f"{where}: duplicate frontmatter key {key!r}")
        # Strip a trailing comment on scalar values (not inside quotes).
        if value and value[0] not in "\"'[":
            value = re.split(r"\s+#", value, maxsplit=1)[0].strip()
        if value:
            data[key] = _scalar(value)
            i += 1
            continue
        items = []
        i += 1
        while i < len(lines):
            item = re.match(r"^\s+-\s+(.*?)\s*$", lines[i])
            if not item:
                break
            items.append(_scalar(re.split(r"\s+#", item.group(1),
                                          maxsplit=1)[0]))
            i += 1
        if not items:
            raise ValueError(f"{where}: key {key!r} has no value")
        data[key] = items
    raise ValueError(f"{where}: missing closing --- frontmatter")


def parse_time(value, where, field):
    if not isinstance(value, str):
        raise ValueError(f"{where}: {field} must be an ISO-8601 string")
    try:
        dt = datetime.fromisoformat(value.replace("Z", "+00:00"))
    except ValueError:
        raise ValueError(f"{where}: {field} is not ISO-8601: {value!r}")
    if dt.tzinfo is None:
        raise ValueError(f"{where}: {field} needs a timezone offset")
    return dt


class Claim:
    def __init__(self, path, data, body):
        self.path = path
        self.data = data
        self.body = body

    @property
    def sprint(self):
        return self.data.get("sprint")

    @property
    def status(self):
        return self.data.get("status")

    @property
    def parked(self):
        return self.status == "parked"


def load_claims(root):
    """Returns (claims, errors)."""
    claims, errors = [], []
    claim_dir = root / "in-flight"
    if not claim_dir.is_dir():
        return claims, [f"{claim_dir} missing: claim system not present"]
    seen = {}
    for path in sorted(claim_dir.glob("*.md")):
        if path.name == "README.md":
            continue
        where = f"in-flight/{path.name}"
        if not re.fullmatch(r"\d+\.md", path.name):
            errors.append(f"{where}: claim filename must be NNN.md")
            continue
        try:
            data, body = parse_frontmatter(path.read_text(), where)
        except ValueError as exc:
            errors.append(str(exc))
            continue
        claim = Claim(path, data, body)
        claims.append(claim)
        if claim.sprint in seen:
            errors.append(f"{where}: duplicate sprint {claim.sprint} "
                          f"(also {seen[claim.sprint]})")
        seen[claim.sprint] = where
        if str(claim.sprint) != path.stem:
            errors.append(f"{where}: filename != frontmatter sprint "
                          f"{claim.sprint!r}")
    return claims, errors


def validate_claim(claim, now):
    errors, warnings = [], []
    where = f"in-flight/{claim.path.name}"
    data = claim.data
    for field in REQUIRED:
        if field not in data or data[field] in ("", None):
            errors.append(f"{where}: missing required field {field!r}")
    if errors:
        return errors, warnings
    if not isinstance(data["sprint"], int):
        errors.append(f"{where}: sprint must be an integer")
    if data["status"] not in STATUSES:
        errors.append(f"{where}: status must be one of {STATUSES}")
    if data.get("gates", "standard") not in GATES:
        errors.append(f"{where}: gates must be one of {GATES}")
    if "landing_order" in data and not isinstance(data["landing_order"], int):
        errors.append(f"{where}: landing_order must be an integer")
    after = data.get("after", [])
    if not isinstance(after, list) or not all(
            isinstance(n, int) for n in after):
        errors.append(f"{where}: after must be a list of sprint numbers")
    touch = data["touch"]
    if not isinstance(touch, list) or not touch or not all(
            isinstance(p, str) and p for p in touch):
        errors.append(f"{where}: touch must be a non-empty list of globs")
    okf = data["okf_impact"]
    if okf == "none":
        if not str(data.get("okf_none_reason", "")).strip():
            errors.append(f"{where}: okf_impact: none requires "
                          "okf_none_reason")
    elif not isinstance(okf, list) or not okf or not all(
            isinstance(p, str) and p.startswith("docs/okf/")
            for p in okf):
        errors.append(f"{where}: okf_impact must be a non-empty list of "
                      "docs/okf/ pages, or none + okf_none_reason")
    try:
        claimed = parse_time(data["claimed_at"], where, "claimed_at")
        expires = parse_time(data["expires_at"], where, "expires_at")
    except ValueError as exc:
        errors.append(str(exc))
        return errors, warnings
    if expires <= claimed:
        errors.append(f"{where}: expires_at must be after claimed_at")
    if not claim.parked and expires < now:
        errors.append(f"{where}: claim expired at {data['expires_at']} "
                      "(renew expires_at, park, or release)")
    if now - claimed > timedelta(days=DEFAULT_EXPIRY_DAYS):
        warnings.append(f"{where}: claim older than 7 days; "
                        "re-check scope is still current")
    return errors, warnings


# ------------------------------------------------------------------- tree

def tracked_files(root):
    try:
        out = subprocess.run(["git", "-C", str(root), "ls-files"],
                             capture_output=True, text=True, timeout=30)
        if out.returncode == 0 and out.stdout.strip():
            return out.stdout.splitlines()
    except (OSError, subprocess.TimeoutExpired):
        pass
    return [str(p.relative_to(root)) for p in sorted(root.rglob("*"))
            if p.is_file() and ".git" not in p.parts]


def expand_touch(claim, files):
    matched = set()
    for pattern in claim.data["touch"]:
        hits = {f for f in files if fnmatch.fnmatch(f, pattern)}
        if not hits:
            claim.empty_globs.append(pattern)
        matched |= hits
    return matched


def ordered(a, b):
    if b.sprint in a.data.get("after", []) or \
            a.sprint in b.data.get("after", []):
        return True
    oa, ob = a.data.get("landing_order"), b.data.get("landing_order")
    return oa is not None and ob is not None and oa != ob


def check_plan_prose(root):
    """Plan prose must not restate claim status/expiry (Sprint 1390).

    The 1356 docs refresh recorded Sprint 917 parked/expiring hours
    before it landed; 1367 rewrote the prose to point at the claim
    files. This scan keeps it that way. Parked ratchet rows (the 122
    parked Win64/compile-nest rows) are not claims and are excluded.
    Missing plan docs are skipped (fixture trees); the real tree's
    docs are covered by the style/link gates if one disappears.
    """
    errors = []
    for rel in PLAN_DOCS:
        path = root / rel
        if not path.is_file():
            continue
        for lineno, line in enumerate(
                path.read_text(errors="replace").splitlines(), 1):
            for pattern in PROSE_DRIFT:
                match = pattern.search(line)
                if not match:
                    continue
                tail = [w.strip(".,;:()[]`'\"").lower()
                        for w in line[match.end():].split()[:4]]
                if "rows" in tail:
                    continue  # parked ratchet rows, not a claim
                errors.append(
                    f"{rel}:{lineno}: plan prose restates claim "
                    f"status/expiry ({match.group(0)!r}); point at "
                    "in-flight/NNN.md + IN-FLIGHT.md for live claim "
                    "state instead")
                break
    return errors


def check_tree(root, now):
    claims, errors = load_claims(root)
    warnings = []
    for claim in claims:
        claim.empty_globs = []
        errs, warns = validate_claim(claim, now)
        errors += errs
        warnings += warns
    files = tracked_files(root)
    active = [c for c in claims if not c.parked
              and isinstance(c.data.get("touch"), list)]
    expanded = {}
    for claim in claims:
        if isinstance(claim.data.get("touch"), list):
            expanded[claim.sprint] = expand_touch(claim, files)
            for pattern in claim.empty_globs:
                warnings.append(
                    f"in-flight/{claim.path.name}: touch glob {pattern!r} "
                    "matches no tracked file (typo, or new file?)")
    for i, a in enumerate(active):
        for b in active[i + 1:]:
            overlap = expanded.get(a.sprint, set()) & \
                expanded.get(b.sprint, set())
            if not overlap:
                continue
            sample = ", ".join(sorted(overlap)[:3])
            if ordered(a, b):
                warnings.append(
                    f"Sprints {a.sprint}/{b.sprint}: touch overlap "
                    f"({sample}) with declared order; later landing "
                    "needs a full regate")
            else:
                errors.append(
                    f"Sprints {a.sprint}/{b.sprint}: touch overlap "
                    f"({sample}) without landing_order/after ordering")
    index_path = root / "IN-FLIGHT.md"
    expected = render_index(claims)
    if not index_path.is_file():
        errors.append("IN-FLIGHT.md missing; run check_claims.py "
                      "--write-index")
    elif index_path.read_text() != expected:
        errors.append("IN-FLIGHT.md differs from the generated index "
                      "(hand edit?); run check_claims.py --write-index")
    errors += check_plan_prose(root)
    return claims, errors, warnings


def _cell(value):
    return str(value).replace("|", "\\|")


def _table(claims):
    lines = ["| Sprint | Title | Owner | Status | Base | Expires | Order |",
             "| ---: | :--- | :--- | :--- | :--- | :--- | :--- |"]
    for c in claims:
        order = c.data.get("landing_order", "")
        after = c.data.get("after", [])
        if after:
            order = (f"{order} " if order != "" else "") + \
                "after " + ",".join(str(n) for n in after)
        lines.append(
            f"| {c.sprint} | [{_cell(c.data.get('title', ''))}]"
            f"(in-flight/{c.path.name}) | {_cell(c.data.get('owner', ''))} "
            f"| {c.status} | `{c.data.get('base', '')}` "
            f"| {c.data.get('expires_at', '')} | {order} |")
    return lines


def render_index(claims):
    def sort_key(c):
        return (c.data.get("landing_order", 1 << 30), c.sprint or 0)
    active = sorted((c for c in claims if not c.parked), key=sort_key)
    parked = sorted((c for c in claims if c.parked), key=sort_key)
    lines = [
        "# In-flight work",
        "",
        "<!-- GENERATED by tools/verify/check_claims.py --write-index; "
        "do not hand-edit. -->",
        "",
        "Claims are per-sprint files in [`in-flight/`](in-flight/README.md); "
        "this index is generated from them and hand edits fail CI. "
        "Closed history is not kept here: the landing commit, "
        "`docs/CHANGELOG.md`, and the OKF log carry it "
        "(`git log --grep='Sprint NNN'`).",
        "",
        "## Active claims",
        "",
    ]
    lines += _table(active) if active else ["_None._"]
    lines += ["", "## Parked claims", ""]
    lines += _table(parked) if parked else ["_None._"]
    lines.append("")
    return "\n".join(lines)


# ------------------------------------------------------------------ range

def git(root, *args):
    out = subprocess.run(["git", "-C", str(root)] + list(args),
                         capture_output=True, text=True, timeout=60)
    if out.returncode != 0:
        raise ValueError(f"git {' '.join(args)}: {out.stderr.strip()}")
    return out.stdout


def check_range(root, spec):
    errors, warnings = [], []
    if ".." not in spec:
        return [f"--range must be A..B, got {spec!r}"], warnings
    commits = git(root, "rev-list", "--reverse", spec).splitlines()
    for commit in commits:
        subject = git(root, "log", "-1", "--format=%s", commit).strip()
        sprints = [int(n) for n in re.findall(r"Sprint (\d+)", subject)]
        if not sprints:
            continue
        # name-status against first parent; root commits have none.
        parents = git(root, "rev-list", "--parents", "-n", "1",
                      commit).split()
        if len(parents) < 2:
            continue
        parent = parents[1]
        diff = git(root, "diff", "--name-status", parent, commit)
        changed = {}
        for line in diff.splitlines():
            parts = line.split("\t")
            changed[parts[-1]] = parts[0]
            if len(parts) == 3:
                changed[parts[1]] = "D"
        if all(p == "IN-FLIGHT.md" or p.startswith("in-flight/")
               for p in changed) and re.search(
                   r"coordination|claim|park|release|renew|close",
                   subject, re.IGNORECASE):
            continue  # coordination commit: claim/park/release/renew
        parent_has_system = subprocess.run(
            ["git", "-C", str(root), "cat-file", "-e",
             f"{parent}:in-flight/README.md"],
            capture_output=True).returncode == 0
        introduces_system = "in-flight/README.md" in changed and \
            changed["in-flight/README.md"] == "A"
        for sprint in sorted(set(sprints)):
            claim_path = f"in-flight/{sprint}.md"
            if introduces_system or not parent_has_system:
                warnings.append(
                    f"{commit[:8]} Sprint {sprint}: bootstrap/pre-system "
                    "commit, claim-deletion rule exempt")
                continue
            if changed.get(claim_path) != "D":
                errors.append(
                    f"{commit[:8]} ({subject}): landing commit does not "
                    f"delete {claim_path}")
                continue
            try:
                text = git(root, "show", f"{parent}:{claim_path}")
                data, _ = parse_frontmatter(text, claim_path)
            except ValueError as exc:
                errors.append(f"{commit[:8]}: cannot read claim: {exc}")
                continue
            okf = data.get("okf_impact")
            if isinstance(okf, list):
                for page in okf:
                    if page not in changed:
                        errors.append(
                            f"{commit[:8]} Sprint {sprint}: okf_impact "
                            f"page {page} absent from landing diff")
    return errors, warnings


# -------------------------------------------------------------------- main

def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--root", type=Path, default=None)
    ap.add_argument("--write-index", action="store_true")
    ap.add_argument("--range", dest="range_spec", default=None,
                    metavar="A..B")
    ap.add_argument("--now", default=None,
                    help="ISO-8601 override for tests")
    args = ap.parse_args(argv)
    root = args.root or Path(find_repo_root())
    now = parse_time(args.now, "--now", "now") if args.now \
        else datetime.now(timezone.utc)
    if args.write_index:
        claims, errors = load_claims(root)
        if errors:
            for e in errors:
                print(f"ERROR {e}")
            return 1
        (root / "IN-FLIGHT.md").write_text(render_index(claims))
        print(f"wrote IN-FLIGHT.md ({len(claims)} claims)")
        return 0
    try:
        claims, errors, warnings = check_tree(root, now)
        if args.range_spec:
            r_errors, r_warnings = check_range(root, args.range_spec)
            errors += r_errors
            warnings += r_warnings
    except ValueError as exc:
        print(f"ERROR {exc}")
        return 1
    for w in warnings:
        print(f"WARN {w}")
    for e in errors:
        print(f"ERROR {e}")
    if errors:
        print(f"check_claims: FAIL ({len(errors)} errors, "
              f"{len(warnings)} warnings)")
        return 1
    print(f"check_claims: PASS ({len(claims)} claims, "
          f"{len(warnings)} warnings)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
