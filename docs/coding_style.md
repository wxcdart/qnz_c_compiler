# ZeroCC Coding Style

Style reference for contributors and agents. This records the conventions the
codebase actually follows (verified against the tree, Sprint 42); where the
existing code is mixed, the guide prescribes the form for **new and touched
code** — do not churn untouched files to reflow them.

Build/verification rules live in [`AGENTS.md`](../AGENTS.md) §2; architectural
invariants live in the OKF bundle ([`docs/okf/index.md`](okf/index.md)).

## 1. Directory layout

```
include/              # public API surface (flat by design — see §2.3)
  zero_cc.h           #   umbrella header: the only one external embedders need
  zero_cc_fwd.h       #   forward typedefs for embedders that can't take the umbrella
  threads.h           #   virtual C11 <threads.h> (system-header emulation — must stay root-level)
src/
  main.c              # CLI entry point
  zero_cc/            # all implementation; private headers co-located with sources
    core/             #   preprocessor, compiler state, pragma state
    lexer/  parser/   #   tokenizing + AST
    semantic/         #   type checking, scopes, diagnostics
    ir/               #   IR, lowering, machine emitter, regalloc
    opt/              #   optimization passes (one file per pass)
    isa/              #   per-ISA backends (x86_64, aarch64, riscv) + _asm.c text emitters
    jit/              #   in-memory JIT, ELF writers, type bridge
    common/  types/   #   shared utilities, token/symbol tables
test/<category>/      # regression tests; every test/*.c is auto-built by `make all`
                      # (wildcard — no Makefile edit needed for new tests)
tools/                # Python verifiers/harnesses (gate runners live here)
docs/                 # plans, changelog, this file
docs/okf/             # OKF v0.2 knowledge bundle (the architecture knowledge graph)
```

Module rule: one directory per concern under `src/zero_cc/`; a new concern
gets its own directory, not a sibling pile in an existing one.

## 2. Includes

### 2.1 The convention (enforced since Sprint 42)

All project headers are included **relative to the include roots**
(`-Isrc -Iinclude` in the Makefile):

- `src/zero_cc/core/core.h` → `#include "zero_cc/core/core.h"`
- `include/zero_cc.h` → `#include "zero_cc.h"`

Rules:
- **No `../` or `./` navigation** in project includes (fragile under file moves).
- **No bare flat names for subfolder files** — `#include "ir.h"` from
  `zero_cc/opt/` is banned; write `#include "zero_cc/ir/ir.h"`. Bare names are
  only for files that actually sit at an include root.
- Project headers use **quoted** form; system/external headers use **angled**
  form (`<stdio.h>`, `<elf.h>`). Never angle-bracket a project header.
- One known exemption class: dormant freestanding placeholders for headers
  not yet created (`"zero_elf.h"`, `"zero_posix_baremetal.h"`) — they stay
  bare until the zero_rt phase creates the headers, then get root paths.

### 2.2 Include order (prescribed for new/touched files)

1. The file's own sibling header (if any — e.g. `foo.c` includes `foo.h`).
2. System/external headers (`<...>`).
3. Project headers (`"zero_cc/..."`), umbrella/dependency-first.

The tree is fully ordered this way as of the Sprint 162 style burn-down
(`tools/verify/style_check.py` reports 0 warnings); new files and edits should keep
it that way (the INC010 rule is scoped to the flat top include region —
conditional includes below it, e.g. a freestanding `#if __has_include`
fallback, are exempt).

### 2.3 Why `include/` is flat (design decision, Sprint 42)

The common "put public headers in `include/<project>/`" pattern is
**deliberately not used**:

- `threads.h` emulates the *system* `<threads.h>`; it must resolve as a bare
  root name for test binaries compiled with host gcc + `-Iinclude`.
- `zero_cc.h` is a single-file umbrella API; the collision risk the
  subdirectory pattern guards against only materializes when multiple
  projects share an include path, which this tree does not do.

**Trigger to revisit:** when a second public header family appears (e.g. the
`zero_rt` runtime API), migrate to `include/zero_cc/` + `include/zero_rt/`
in one step, keeping a `zero_cc.h` shim for compatibility.

### 2.4 `.c`-file includes

Three ISA backends `#include` their text-emitter `.c` file
(`"zero_cc/isa/riscv/riscv_asm.c"`) to pull static emission helpers into the raw
emitter's translation unit. This is an established pattern; keep it
root-relative like everything else.

## 3. Naming

| Thing | Convention | Examples |
|---|---|---|
| Top-level public functions | `<module>_<action>` — per-module prefixes, never bare words | core library `zero_cc_preprocess_ext2`; `opt_licm`, `diag_report`, `type_is_void`, `stmt_handle_block`, `ir_get`, `lower_expr`, `emit_ir_to_asm`, `elf_writer_write`, `vectorization_analyze_full`, `riscv64_emit_call` / `aarch64_*` / `x86_*` for ISA backends, `pthread_*` for the `<threads.h>` emulation (deliberately mirroring the system API) |
| Module-private functions | `static`, module-prefixed | `static void riscv64_emit_call(...)`, `static int opt_licm(...)` |
| Structs / typedefs | `ZeroCC<PascalCase>` | `ZeroCCPreprocessor`, `ZeroCCIncludeDirs` |
| Macros / constants | `ZERO_CC_*` / module `SCREAMING_SNAKE` | `ZERO_CC_MAX_RELOCS`, `VREG_0`, `OP_MUL` |
| Enum tags | module `SCREAMING_SNAKE` or `ZeroCC<Pascal>` | `TYPE_INT32`, `ZeroCCISA` |
| Files | `snake_case.c` / `snake_case.h` | `lowering/expr.c` |
| Header guards | `#pragma once` or `ZERO_CC_<PATH>_H` (either accepted; every `.h` must have one) | `ZERO_CC_CORE_PREPROCESSOR_H` |

Prefix discipline: a top-level non-`static` function is *module API* and
must carry its module prefix (`<module>_<action>`); everything else in a
module is `static` (or module-prefixed when it must be shared within a
`.c`-include pair). A new module gets its own prefix — do not invent
bare-word public functions. `tools/verify/style_check.py` (rule NAM001) enforces
the prefix presence.

## 4. Code style

- **4-space indent, K&R braces** (`if (x) {`), one statement per line.
- **`/* */` comments** are the house style (~90% of the tree); `//` is
  tolerated in small doses but prefer `/* */` for anything multi-line.
- **Section banners** for long files: `/* ---- subtopic ---- */` or
  `/* ===== SECTION ===== */`.
- **Header-only implementation** via `static inline` functions is the norm
  for `core/`, `jit/`, and table-driven helpers (e.g. `preprocessor.h` is
  ~1600 lines of `static inline`). Keep a header includable standalone: it
  must not depend on include order (forward typedefs live in
  `include/zero_cc_fwd.h` / module headers).
- **`bool`** from `<stdbool.h>`, not 0/1 ints, for flags/returns.
- **Error handling**: functions return `NULL`/`false` on failure and the
  caller decides the diagnostic; user-facing CLI errors go to `stderr` in
  the `Compile error: ...` / `<file>:<line>: <kind>: <msg>` shape (match
  gcc's `<file>:<line>: fatal error:` wording for fatal front-end errors).
- **Fixed-capacity arrays** carry an explicit `ZERO_CC_MAX_*` limit and the
  bounded-write discipline (`snprintf` with the cap, never unchecked
  `sprintf`); dynamic growth uses the project's TPHT/arena patterns rather
  than ad-hoc `realloc` loops.
- **No compiler warnings** on a clean `make rebuild` (the tree is warning-free
  under `-Wall -Wextra`; keep it that way).

### 4.1 Size and structure (adopted by the refactor program, stage A)

- **Files**: soft limit 1500 lines, warning above 2500. The checker rule
  (SIZ001, stage B) compares against a baseline file listing today's oversized
  files, so existing files do not fail; the baseline only ratchets down.
  New files must stay under the soft limit.
  If growth hits the limit, move whole related functions into a module named
  for what they do. Use a separate translation unit when there is a natural
  API boundary; keep shared inline helpers in a small header. Do not pad,
  reformat, or raise the baseline to make a file fit. Update the build list
  when adding a translation unit and verify output parity for a pure move.
- **Functions**: soft limit 150 lines, warning only, permanently (SIZ002,
  stage B). There is no ratchet: emitter and dispatch tables can be
  legitimately long. Very long functions (the lowering and emission entry
  points) are tracked individually in the refactor plan, not by the rule.
- **Module prefixes for new code**: `vec_` (vectorizer), `slp_`, `simd_`
  (SIMD builtin lowering), and `<isa>_<group>_` for backend groups
  (`aarch64_sve_`, `x86_avx512_`). Existing names are not renamed on their own.

### 4.2 Comments and pass headers

- Comments explain why and state the invariant, not what the next line does.
  A non-obvious legality check names the regression test that motivated it
  (file name under `test/`).
- Every optimizer pass file starts with this block (new files: required;
  existing pass files get it as they are touched):

```
/* PASS: <name>   FILE: <path>
 * REQUIRES:   IR shape and earlier passes it depends on
 * PRESERVES:  what it leaves valid (CFG cache, temp uniqueness, loop shape)
 * REFUSES:    shapes it does not touch (non-unit step, mid-body branch, ...)
 * ASSUMES:    facts about other passes (e.g. collapse needs step 1)
 * GATES:      tests and corpora that must pass when it changes
 */
```

### 4.3 Refusals, assertions and debug code

- A pass that cannot transform a shape refuses silently, and (from stage B)
  reports the rejecting check through one debug macro so the reason is
  recoverable (`ZC_VEC_DEBUG` for the vectorizer). Do not add ad-hoc prints.
- An internal inconsistency (a state the code believes impossible) uses an
  assert-style check that aborts in debug builds. Never approximate silently.
- Debug code is never committed. Revert it with targeted restores of the
  files you touched, never `git checkout -- .`.

### 4.4 Numeric model

- The scalar FP model holds values as doubles. A float-typed arithmetic
  result and a float literal are rounded to single precision where they are
  produced, by one helper (stage B2 centralizes this; until then
  `lower_round_float_result` in `lowering/internal.h` covers binary
  expressions). A pass may never change rounding or evaluation width.
- Float tests use exactly representable values or compare against gcc.

### 4.5 Emitters

- Every ISA has a machine-code emitter and a text-asm emitter for the same
  operation. A change to one is made to both in the same commit, and the
  commit message says so. (The stage B JIT-versus-AOT diff gate checks this.)
- Keep ABI placement separate from physical moves. For AArch32 base-PCS
  variadic scalar pairs, the `abi32` rule selects the core/stack location;
  caller, callee and variadic cursors consume it. Add a row for a class
  that reuses an existing recipe. Keep register moves and instruction
  encodings target-local.
- Document scratch registers. On x86-64, r10 and r11 are emitter scratch and
  a spilled operand may already be reloaded into r10, so an emitter must not
  use r10 as scratch for an operand that can live there. Copy the operand
  first (see the gather/scatter fix).

## 5. Style checker (`tools/verify/style_check.py`)

Ruff-style, stdlib-only, fast — codifies the rules in this file so drift is
catchable in seconds:

```bash
python3 tools/verify/style_check.py            # check src/ include/ (errors gate, warnings report)
python3 tools/verify/style_check.py --fix      # repair trailing whitespace + missing EOF newline
python3 tools/verify/style_check.py --quiet    # failures only
```

Rules: include conventions (no `../`/`./`, no bare subfolder names, no
angled project headers, order as warning), tab-free indentation,
trailing whitespace, EOF newline, header-guard presence, the
`<module>_<action>` public-function prefix (NAM001), and unbounded
string calls (STR010, warning). Exit code reflects errors only; the
warning set (include order INC010, unbounded `strcpy`/`strcat`/`sprintf`
STR010) is driven to **0** as of the Sprint 162 style burn-down — a new
warning regresses the tree and should be fixed, not accepted.

Size and pass-header rules (stage B1): SIZ001 compares file sizes with
`tools/verify/style_baseline.json` (error if a baselined file grows or an
unbaselined file passes 1500 lines; a warning is reported for every file
over 2500 as standing debt), PASS001 requires the `/* PASS: ... */` header
in new `opt_*.c` files (baselined old files only warn), and SIZ002 counts
functions over 150 lines (warn-only, listed with `--sizes`, no baseline).
`--update-baseline` only lowers entries. SIZ001 and PASS001 warnings are
counted in the summary and are not part of the "warnings are 0" rule above.

## 6. IR / optimization / codegen invariants

Do not duplicate invariant knowledge here — the OKF bundle is the source of
truth:
- IR opcodes, `IRCallArgs`, reserved physical registers → `docs/okf/ir-and-regalloc.md`
- Active passes and safety rules (LICM multi-def guard, DCE fixpoint
  liveness, mem2reg slot audit) → `docs/okf/optimization-passes.md`
- ABI / sret rules → `docs/okf/abi-sysv-x86_64.md`
- Per-ISA raw-emitter state → `docs/okf/isa-backends.md`

Any change to a pass, lowering, or emitter must pass the gates in
`AGENTS.md` §2 (`make test`, `make test-opt` for optimizer changes, the
QEMU gate for raw-emitter changes).

## 7. Commits & documentation discipline

- **Commit message**: `type(scope): imperative summary` —
  `fix(riscv):`, `feat(c23):`, `style(build):`, `test:`, `tools:`. Body
  explains root cause + verification results (the repo convention; see
  recent `git log`).
- **Sprint numbering**: ongoing work groups under a sprint number; each
  landed unit gets a `## [Sprint N] - <date> - <title>` entry in
  `docs/CHANGELOG.md` (newest first) with a verification-results block.
- **OKF upkeep** (mandatory for any architectural change — see
  `AGENTS.md` §3): update the relevant concept page(s), then
  `python3 tools/okf/okf.py update <page.md> --log "..."` and
  `python3 tools/okf/okf.py lint && python3 tools/okf/okf.py index`.
- **New regression tests**: drop them in `test/<category>/` (auto-picked by
  the Makefile wildcard); for preprocessor/frontend behavior prefer a
  library-API test (host-gcc-built, runs under `make test`) plus a direct
  `./build/bin/zerocc` JIT+AOT check of the CLI behavior (per
  `AGENTS.md` §2).

## 8. SOLID principles in this C codebase

zero_cc is C, so SOLID maps onto module boundaries, declarative property
tables and function-pointer contracts. These rules are binding for new
code; the named mechanisms are the ones the current refactors standardize
on.

- **Single responsibility — one file, one job.** Optimizer passes are
  one-file-per-pass behind the `g_opt_passes` table; a new pass is a new
  file and one table entry, never a new branch inside an existing pass.
  Driver work goes into an explicit pipeline stage (the `compile_and_link`
  split), never into a catch-all helper. SIMD/ISA built-ins lower in
  per-family files behind a registration table, not as another arm of one
  growing dispatcher.
- **Open/closed — declare properties, never re-list opcodes.** Shared
  IR-op properties are declared once in `ir.h` (`ir_op_flags()`), and
  passes compose the exact mask they need with `ir_op_has_flags()`. Do not
  add a per-pass `switch` over opcodes for a shared property, and do not
  extend an existing one: a list that a new op forgets to join miscompiles
  silently (DCE deleting the AVX-512VL mask stores at `-O2` is the
  canonical example). A new IR op gets one `case` in `ir_op_flags()`; a
  new pass states the mask it needs.
- **Liskov — honor the vtable contract.** An ISA backend may stand in for
  another only if every function pointer it fills obeys the documented
  contract of that entry. A capability a backend does not implement is a
  missing entry (NULL), never a stub that silently approximates; callers
  NULL-check before calling.
- **Interface segregation — capability sub-vtables.** Backend features
  group by capability (core, simd128, simd512, sve, ...) so a backend
  without a feature omits the group instead of carrying hundreds of
  unrelated NULLs. A wired group or inherited pointer is not a feature or
  platform support claim. Declare named slots and checks in
  `tools/verify/backend_support.json`; keep structural, codegen and
  execution evidence distinct. A new backend capability is a member of the matching
  group, not another field on the fat vtable.
- **Dependency inversion — go through the registry.** Lowering reaches
  backends only through the `backend_registry.c` interface, never a
  concrete backend; passes and lowering families register through tables
  rather than being wired in at call sites.


## 9. Design patterns: the three real joints

zero_cc names exactly three GoF joints. New code uses these and no others;
anything beyond them needs a second real consumer first.

- **Backend = Strategy.** Each ISA is an interchangeable strategy behind
  the `backend_registry.c` vtable (see sections 7-8). A new backend is a
  new strategy, never a mode flag inside an existing one.
- **SIMD lowering dispatch = Chain of Responsibility, with a
  no-partial-consumption rule.** Built-in lowering families are asked in
  turn; a handler either fully lowers the built-in or declines it. A
  handler must never consume part of a call and then fall through: a
  half-lowered built-in that reaches the next family miscompiles instead
  of refusing.
- **Opcode facts = one Flyweight descriptor.** One descriptor row per
  opcode - flags, graded memory effect, operand roles - and every pass
  queries it (`ir_op_flags()` / `ir_op_has_flags()` today; the full
  operand-role rows land with the opcode-completeness stage). Per-pass
  opcode lists are the bug factory this replaces (section 8,
  open/closed).

Explicitly skipped: formal Mediator and Observer, Decorator for
instrumentation, Prototype and Abstract Factory. No second consumer
justifies them today; add one only when a second consumer exists.
