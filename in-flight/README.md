# In-flight sprint claims

One file per active claim: `in-flight/NNN.md`, filename = sprint
number. Claims live on `main`, visible to every stream and sandbox;
`main` is the only shared truth. [`IN-FLIGHT.md`](../IN-FLIGHT.md) is a
generated index (`python3 tools/verify/check_claims.py --write-index`);
hand edits fail CI. Closed history is not kept in-tree: the landing
commit message, `docs/CHANGELOG.md`, and the OKF log carry it
(`git log --grep='Sprint NNN'` finds any sprint).

This system replaced the hand-edited `IN-FLIGHT.md` table at the
Sprint 970 migration commit. The old table procedure is dead from that
SHA; every stream adopts this one. Sprint 970 itself was claimed under
the old system, so its migration commit deletes no claim file — the
checker exempts exactly that bootstrap commit (the one introducing
this README) and pre-system history from the landing-deletion rule.

## Claim file format

YAML frontmatter (the subset `check_claims.py` parses: scalars, inline
`[]` lists, block lists, quoted strings) plus a free-text body with
scope detail, exclusions, and repro.

```markdown
---
sprint: 971
title: Short scope title
owner: Develop
status: claimed            # claimed | implementing | gating | parked
base: 949e9982             # origin/main SHA at claim time
claimed_at: 2026-12-21T17:45:00-05:00
expires_at: 2026-12-28T17:45:00-05:00   # default +7 days
landing_order: 1           # relative; lower lands first among overlaps
after: []                  # sprint numbers that must land first
touch:
  - src/zero_cc/parser/init_*.c
  - test/jit/designated_init_*.c
okf_impact:
  - docs/okf/frontend-and-types.md
# or: okf_impact: none
#     okf_none_reason: "test tooling only, no design surface"
gates: standard            # standard | md-only | full
---

Scope, exclusions, repro. Preserve other claims' scope.
```

Required: `sprint`, `title`, `owner`, `status`, `base`, `claimed_at`,
`expires_at`, `touch` (non-empty globs), `okf_impact` (list of
`docs/okf/` pages, or `none` + `okf_none_reason`). Optional:
`landing_order`, `after`, `gates` (default `standard`).

## Rules

1. **Claim**: fetch `origin/main`, pick the next free number (highest
   existing claim file and highest landed sprint in `git log`, +1;
   never reuse a number, parked or released included), add
   `in-flight/NNN.md`, regenerate the index, push fast-forward. That
   push is the claim; it touches no product files, so claim pushes do
   not conflict with product work. If the push is rejected, refetch
   and recheck numbers and scope before retrying.
2. **Update**: edit only your own claim file (status, scope, expiry
   renewal) and regenerate the index in the same commit.
3. **Land**: the product commit deletes your claim file
   (`git rm in-flight/NNN.md`) in the same commit as code + OKF +
   CHANGELOG, and regenerates `IN-FLIGHT.md`. No separate board-close
   commit. CI verifies on the pushed range that the claim file was
   deleted and every `okf_impact` page is in the landing diff.
4. **Park/release**: set `status: parked` with the reason in the body,
   or delete the file with commit subject
   `docs(coordination): release Sprint NNN claim (reason)`. The number
   is never reused either way.
5. **Expiry**: default 7 days. An expired non-parked claim fails the
   checker on `main` until renewed, parked, or released — a visible
   heartbeat instead of zombie claims. Parked claims do not expire.
6. **Overlap**: two active claims whose `touch` globs (expanded
   against `git ls-files`) intersect must declare ordering
   (`landing_order` on both, distinct, or `after`); overlap without
   order fails the checker. Overlap with declared order warns: the
   later landing needs a full regate on the combined tree.

## Checker

`tools/verify/check_claims.py` runs in CI on every push (tree check +
landing-range check) and locally via `make check-claims`. It fails on:
filename/frontmatter sprint mismatch, duplicate numbers, missing
required fields, empty `touch`, `okf_impact: none` without a reason,
expired active claims, unordered touch overlap, generated-index drift,
and landing commits that keep their claim file or skip an
`okf_impact` page. It warns on ordered overlap, claims older than
7 days, and touch globs matching no tracked file.

Gate bundles: `make check-fast` (style, OKF lint, claims,
test-driver) and `make check-land` (clean build, `make test`,
test-driver, style, OKF lint, claims). The Markdown-only and
disjoint-rebase gate rules in `AGENTS.md` section 9 are unchanged.
