# Contributing to ZeroCC

ZeroCC is developed in numbered sprints by the maintainer and the
maintainer's own agent streams, which land directly on `main` under the
claim and landing-lease rules in [`AGENTS.md`](AGENTS.md) §9. Outside
contributors do not use that path: outside changes come in as pull
requests, reviewed and merged by the maintainer. This file is the
outside-PR contract; [`AGENTS.md`](AGENTS.md) remains the operative
build, verification, and landing rules where the two overlap.

## Before you start

- Read [`AGENTS.md`](AGENTS.md) (build/verification rules, change-class
  gate map) and [`docs/coding_style.md`](docs/coding_style.md) (layout,
  include order, naming `zero_cc_*` / `ZeroCC*` / `ZERO_CC_*`).
- Consult the OKF knowledge graph ([`docs/okf/index.md`](docs/okf/index.md))
  before scanning `docs/`; it is the detailed design record.
- Check the [in-flight claims](IN-FLIGHT.md) (generated index of the
  per-sprint `in-flight/NNN.md` claim files) so your change does not
  collide with work already claimed by a maintainer stream. If it
  overlaps a claimed scope, open an issue first instead of a PR.
- For anything beyond a small, self-contained fix — a new feature, a
  new target, a design change — open an issue and agree the scope
  before writing code. A large PR that arrives unannounced may be
  asked to split or rework regardless of quality.
- Reporting a bug instead? Follow "Reporting a compiler bug" in the
  [README](README.md#reporting-a-compiler-bug): version/target, exact
  commands and smallest reproducing input, expected vs actual, and the
  GCC comparison.

## License: Apache-2.0 OR MIT confirmation required

ZeroCC is dual-licensed under **Apache-2.0 OR MIT** (see [`LICENSE`](LICENSE),
[`LICENSE-APACHE`](LICENSE-APACHE), and [`LICENSE-MIT`](LICENSE-MIT)), and
contributions are accepted under the same dual license — inbound equals
outbound. There is no CLA and no copyright assignment, but every pull request
must carry an explicit confirmation in its description:

> I confirm that this contribution is my own work (or I otherwise have
> the right to submit it), and I license it under the Apache License,
> Version 2.0 or the MIT License (Apache-2.0 OR MIT).

Unless you explicitly state otherwise, any contribution intentionally submitted
for inclusion in ZeroCC by you, as defined in the Apache-2.0 license, is
dual-licensed under Apache-2.0 OR MIT without any additional terms or
conditions.

Third-party code is the exception that needs disclosure, not silence:

- If any part of the PR is copied or adapted from elsewhere, say so in
  the PR description, name the source and its license, and keep its
  copyright/license notices intact.
- Do not vendor a new dependency or paste in copyleft-licensed code
  without maintainer approval first. Vendored trees follow the rules
  in `docs/coding_style.md` §10 (provenance README, update script, no
  local patches).
- A PR without the Apache-2.0 OR MIT confirmation, or with undisclosed
  third-party code, will not be merged until that is resolved.

## Sprint numbers are assigned at merge

Maintainer streams claim a sprint number before editing
(`in-flight/NNN.md` on `main`). Outside contributors do **not** claim
sprint numbers and do not add claim files: numbers are a single shared
sequence, and an outside PR cannot reserve one.

Instead, the maintainer assigns the next free sprint number when the
PR is merged and records it in the landing commit, the
[`docs/CHANGELOG.md`](docs/CHANGELOG.md) `[Unreleased]` entry, and the
OKF log. So in your PR:

- Do not invent a sprint number in the title, commit subjects, or a
  changelog bullet. Describe the change on its own terms; the number
  is added at merge.
- You may add the changelog bullet without a number, or leave the
  bookkeeping to the maintainer — either is fine, but say which in the
  PR description.
- Keep your own author identity on your commits. (The
  maintainer-identity rule in `AGENTS.md` §7 applies to the
  maintainer's own streams, not to outside authors.)

## Making the change

- One logical change per PR. A pre-existing bug you find along the way
  gets its own PR (bugs first), not a ride-along fix.
- Every miscompile fix lands with a regression test named for the bug
  in `test/<category>/`. Verify parser/IR/ABI changes directly with
  `./build/bin/zerocc` in both AOT and JIT modes — `make test` builds
  its test binaries with host `gcc` and does not exercise zerocc's
  optimizer or codegen.
- A fix that touches a machine-code emitter also checks its text-asm
  twin, and the reverse.
- Project headers are included relative to the include roots
  (`-Isrc -Iinclude`), e.g. `#include "zero_cc/core/core.h"` — no `../`
  or bare-sibling project includes.
- Update the relevant OKF page(s) in `docs/okf/` for any architectural
  change, then run `python3 tools/okf/okf.py lint`.
- Rebase onto current `main` rather than merging `main` into your
  branch, and keep the diff free of unrelated reformatting.

## Gates

CI must be green on the PR, and the PR description must list the gates
you ran locally with their results — counts quoted from the gate's own
output, with skips named as skips, never folded into a pass. Run the
gates that match what you touched (`AGENTS.md` §6 is the full map):

| Change | Gates |
| :--- | :--- |
| Any change | `make test`, `python3 tools/verify/style_check.py` |
| Optimizer pass | the above, plus `make test-opt` |
| Vectorizer, SLP or loop passes | the above, plus `make test-simd` |
| An emitter (machine code or text) | `make test`, `make test-opt`, `make test-isa-qemu`; EVEX/`OP_V512_*`: `make test-avx512` |
| Float lowering or conversion | `make test-torture`, `python3 tools/verify/abi_interop.py`, `make test-opt` |
| Lowering, ABI or calls | `make test`, `make test-opt`, `python3 tools/verify/abi_interop.py`, `make test-fuzz` |
| Parser, preprocessor, semantic | `make test`, `make test-preproc`, `python3 tools/verify/diag_battery.py` |
| Docs / Markdown only | style check, `python3 tools/okf/okf.py lint`, `make check-claims`; README changes also `make test-opcode-table` |
| Anything large | `make test-self-host` fixed point |

Skipped, failed, or unfinished required gates are not green — say so
in the PR and let the maintainer decide, rather than omitting them.

## IR and ABI changes need maintainer signoff

The IR and the ABI are ZeroCC's trust boundaries: the textual IR
format is a versioned contract with external producers, the IR
verifier is what makes that safe, and ABI classification is one
decision consumed by caller, callee, and every emitter. Changes in
these areas require explicit maintainer signoff before merge — green
CI alone is not sufficient:

- IR opcode registry, operand signatures, or opcode numbering;
  the `.zir` text format, its loader, or the IR verifier.
- ABI classification and argument/return placement (SysV, Win64,
  AAPCS, RISC-V), `va_list` handling, or calling-convention surface
  such as `ms_abi`.
- The public embedding API in `include/` and any on-disk format
  (object, archive, sysroot layout) other tools consume.

For these, open an issue describing the contract change and its
compatibility story first, and get the maintainer's go-ahead on the
design before implementing. Expect the review to ask how the shared
decision stays encoded exactly once, and which differential gate
(GCC interop, emitter diff, ABI matrix) proves both consumers agree.

## Review and merge

- The maintainer reviews, may request changes or a split, and merges.
  There is no merge queue or branch-protection automation to satisfy
  beyond green CI and maintainer approval; do not push to `main`
  directly (outside contributors have no direct-push path).
- Review comments are about the contract the change touches, not just
  the diff: a fix whose neighbors share the bug class will be asked to
  sibling-probe them before merge.
- After merge, your change is part of the sprint sequence: the
  assigned sprint number, changelog entry, and OKF log line are the
  durable record, findable with `git log --grep='Sprint NNN'`.
