---
type: Concept
title: GCC c-torture Conformance Gate
description: Differential conformance gate against the vendored GCC gcc.c-torture corpus (~3,940 tests), sweeping execute tests across -O0..-O3 in JIT and AOT and compile tests at -O0/-O2 with a ratcheting baseline.
resource: workflows/c-torture-gate
tags: [testing, verification, conformance, c-torture, gcc, differential, baseline]
timestamp: 2026-12-21T18:00:24Z
generated: antigravity-agent
verified: engineering-lead
status: active
---

# GCC `c-torture` Conformance Gate (`make test-torture`)

The GCC `gcc.c-torture` suite is vendored at
[`third_party/vendor/c-torture/`](../../third_party/vendor/c-torture/)
(`gcc-mirror` commit `442eb35f`, GPL-2.0-or-later, test corpus only — never
linked into compiler or runtime binaries) and driven by
[`tools/verify/torture_run.py`](../../tools/verify/torture_run.py) against the
ratcheting baseline [`test/torture/baseline.json`](../../test/torture/baseline.json).

**Reference compiler: gcc-15 is mandatory (Sprint 141).** The gate defaults
to `gcc-15` and hard-fails at startup if it is not installed (no silent
fallback). The corpus's C23-era tests (`dg-options "-std=c2y"`/`"-std=gnu23"`)
only build under it, and it aligns the reference with the C23 differential
gate. `TORTURE_GCC` overrides for special runs; the refcache key includes the
compiler name, so cached references never mix across switches. Each test's
own `dg-options`/`.x` flags — including its `-std=` dialect — go to both the
reference and zerocc.

## 1. Corpus and scope

3,940 active test files (excluding `compat/` and `unsorted/` multi-file
harness tests):

- `compile/` (2,016): compile-only, `-c` at `-O0` and `-O2`.
- `execute/` (1,924, incl. `builtins/` and `ieee/`): compile-and-run across
  **8 configurations** (`-O0`..`-O3` × {JIT `--run`, AOT `-o`}), diffed on
  `(exit_code, stdout)` against a cached `gcc -O1 -w -lm` reference. The
  `execute/builtins` two-file family compiles `<test>.c` with its `-lib.c`
  companion and a synthesized `main_test` wrapper (GCC harness semantics,
  Sprint 115e); `-fno-builtin[-NAME]` support lets those tests exercise real
  calls.

### Pre-skip directives

`parse_directives` scans DejaGnu (`dg-*`) directives in the first 60 lines:

- **`SKIP-TARGET:<feature>`** — `dg-require-effective-target` for extensions
  outside ZeroCC's target contract. Many former buckets were unskipped as
  support landed: `return_address` (86), `label_values` (87),
  `indirect_jumps` (88), `nested_capture_writeback` (92), `trampolines`
  (93, last holdout `compile/nested-1.c` in 100), `nonlocal_goto` (99),
  `asm_named_reg` (102), `untyped_assembly` (103 — in DejaGnu it marks the
  x86 C89/gnu89 mode, not `asm` statements), `unwrapped` (106),
  `named_sections` (107–108), `int128` (113).
- **Clause-aware target clauses (Sprint 159)** — `{ target … }` clauses on
  `dg-options`/`dg-additional-options`, `dg-do`, `dg-skip-if`, `dg-error` are
  evaluated by `target_matches()` (fnmatch on the host triple, `{ a b }` OR
  groups, `&&`, `!`, nesting, `EFFECTIVE_TARGETS` table; note `int32plus` =
  "int ≥ 32 bits" = TRUE on x86-64). Unsatisfied `dg-do`/`dg-skip-if`
  pre-skip as `SKIP-TARGET:<arch>`; clause-gated options are withheld from
  the reference. `dg-skip-if` honors its options argument. Reference build
  failures and runtime crashes classify `REF-BUG`, not `NO-REF`; the
  synthesized wrapper defines `link_error()`.
- **`SKIP-REFSEM`** — reference-changing FP semantics (`-mfpmath=`,
  `-ffast-math`, `-frounding-math`, `-fexcess-precision=`).
  `-fsignaling-nans` left this class in Sprint 160: its only corpus users
  construct NaN/inf via builtins and classify them, so the flag is
  unobservable in the diff.
- **`SKIP-BOGUS`** (`dg-bogus` negative diagnostics), **`SKIP-PTR`** (prints
  raw `%p`, ASLR-nondeterministic), **`SKIP-UB`** (uninitialized heap read).

### Reject triage (no C89/GNU pre-filter)

An early `gcc -std=c11 -Wpedantic` pre-filter over-excluded 1,082 files and
was rejected. Instead every non-skipped test gets a permissive reference
build (`NO-REF` if host GCC itself rejects it on x86-64), zerocc runs on
every test that passes, and only a zerocc **reject** triggers
`_triage_reject` (`gcc -std=c11`/`-std=c99 -pedantic-errors -fsyntax-only`):

- GCC pedantic also rejects in both modes → **`SKIP-C89`** (K&R, implicit
  `int`, obsolete GNU extensions; bucket burned to 0 in Sprint 247).
- `dg-error` directive → **`EXPECTED-REJECT`**.
- Otherwise **`REJECT`** — a true frontend/semantic gap.

A failed AOT link is `LINK-FAIL` per configuration; a nonzero AOT build
without clear phase evidence is `AOT-FAIL`. Both stay in the gate-failing
`REJECT` class unless an execution mismatch takes precedence; neither
reaches C99/C11 skip triage. Compile-only `compile_failures` reporting is
unchanged.

## 2. Baseline buckets

Recorded in `test/torture/baseline.json` across all **3,940** tests
(verified against the file's `totals`):

| Bucket | Count | Meaning |
| :--- | ---: | :--- |
| **`PASS`** | **3,813** | Every tested configuration matched GCC's `(rc, stdout)` |
| **`REJECT`** | **0** | Eliminated Sprint 115f |
| **`MISCOMPILE`** | **0** | Eliminated Sprint 115l (`execute/builtins/complex-1.c`, the m5 bucket) |
| **`SKIP-C89`** | **0** | Eliminated Sprint 247 |
| **`TIMEOUT`** | **0** | Eliminated Sprint 114 (`dg-timeout-factor` was ignored; gate bug) |
| **`REF-BUG`** | **11** | GCC reference build/binary itself broken (gas rejects its asm, gcc-15 ICE, `umaxabs` undefined in reference, FORTIFY `*-chk.c` references tripping their own trap at `-O1`, tests encoding post-gcc-15 behavior); not a ZeroCC failure |
| **`NO-REF`** | **1** | `execute/builtins/uabs-3.c` needs `__builtin_umaxabs`, absent from the gcc-15 reference (Sprint 159 took this bucket 23 → 1; the rest was a harness blind spot) |
| **`SKIP-SUPPORT`** | **87** | `execute/builtins` support files (`<stem>-lib.c` companions, `lib/*.c` helpers) with no `main` of their own; linked into the main test via `main_test` |
| **`SKIP-TARGET:*`** | **12** | mips 4, arm 1, dfp 1, `float128x_runtime` 1, ia64 1, powerpc 1, powerpcibmaix 1, s390x 1, windows 1 — explicit foreign-arch/extension skips (`_Float16` issignaling unskipped 2026-12-03; `__bf16`/`_Float128x` siblings remain skipped, no object model for those widths) |
| **`SKIP-REFSEM`** | **9** | Special FP flags above |
| **`EXPECTED-REJECT`** | **4** | `dg-error` and rejected |
| **`SKIP-BOGUS`/`SKIP-PTR`/`SKIP-UB`** | **1 each** | See pre-skip list |

### Ratcheting invariants

1. **Bad count may never increase**: `bad = MISCOMPILE + REJECT` in the
   current run must be ≤ the baseline's.
2. **No per-test regression**: a baseline `PASS` becoming `MISCOMPILE` or
   `REJECT` fails the gate immediately, even if aggregates improve.
   `PASS → TIMEOUT` is *not* a failure (budgets are load-sensitive) —
   verify against an idle machine via the `last_run.json` per-test diff.
3. The aggregate `PASS` count is intentionally **not** enforced: borderline
   JIT compiles flip `PASS ⇄ TIMEOUT` under load.
4. The baseline is **never regenerated by CI/nightly workflows**; re-record
   only deliberately with `--update-baseline` after fixing bugs. It requires
   a full run (no `--only`/`--limit`/`--quick`/`--only-class`/`--chunk`;
   `--chunk heavy --update-baseline` is the second re-record step). Keep
   re-enabling skipped tests in a separate patch from baseline re-records.

`test/torture/last_run.json` reports nonzero compile-only exits separately
in `compile_failures` (signed `returncode`, numeric `signal` or `null`,
`stderr`); build timeouts have no exit record. These fields never classify,
gate, or enter the baseline. A merged heavy run refreshes the report only
for tests it ran.

## 3. Running the gate

`make test-torture` stages `build/bin/zerocc` and `build/lib/zero_rt.a`
(Sprints 757/882; the archive supplies compiler support such as
`zc_udiv128` to separately linked AOT executables) and runs the main sweep
plus the heavy sub-sweep. Running the Python runner directly in a cold
checkout needs the same prerequisites staged first
(`make build/bin/zerocc build/lib/zero_rt.a`).

```bash
make test-torture                 # full sweep (~3.5 min at adaptive parallel default) + heavy
python3 tools/verify/torture_run.py --quick            # -O1 AOT execute/, -O0 compile/
python3 tools/verify/torture_run.py --only execute/pr --limit 100
python3 tools/verify/torture_run.py --only pr109386,mzero4,fp-cmp-7   # pattern list
python3 tools/verify/torture_run.py --only-class TIMEOUT               # by baseline class
python3 tools/verify/torture_run.py --chunk heavy      # heavy sub-sweep only
python3 tools/verify/torture_run.py --only "execute/930529-1" --repro  # exact repro per config
python3 tools/verify/torture_run.py --keep             # retain artifacts in /tmp/torture_work
python3 tools/verify/torture_run.py --timeout 30       # override run/build timeout (sec)
TORTURE_GCC=gcc-14 python3 tools/verify/torture_run.py # comparative re-run only
python3 tools/verify/torture_run.py --update-baseline  # re-record after fixes (full run)
```

Filtered runs (`--only`/`--limit`/`--quick`/`--only-class`/`--chunk`) never
overwrite `baseline.json`.

- **Heavy sub-sweep**: the 6 `run_expensive_tests` tests (`memclr`,
  `memcpy-a{1,2,4,8}`, `limits-fnargs`) run sequentially, separate from the
  parallel main sweep; their ~2,000-function reference builds get a
  `dg-timeout-factor`-scaled build budget, and results merge into
  `last_run.json`.
- **Timeouts** follow DejaGnu semantics: 5 s base run budget, `dg-timeout N`
  absolute, `dg-timeout-factor N` multiplies (memory-hog tests use 4–8).
  Compile-only ZeroCC build budgets honor `dg-timeout-factor` like the
  reference build. `--parallel` defaults to `cpu_count()+2`.
- **CI vs nightly**: per-push CI runs a pinned 20-file optimizer sample
  (`--ci-subset`, `test/torture/ci_subset.txt`); the nightly workflow runs
  the full corpus (main + heavy, `--parallel 4 --repro`) against the
  checked-in baseline and uploads repro logs. Interpret results by diffing
  `last_run.json` against `baseline.json`, never from a truncated log tail;
  never rebuild `build/bin/zerocc` while a sweep is running.
- **Reference environment (Sprint 735)**: dynamic executables from the
  Bootlin x86-64 reference run under that GCC's own sysroot
  interpreter/libraries (needs `readelf` to distinguish dynamic/static);
  static and system-GCC references launch directly. Loader/startup errors
  are `REF-ENV`, not miscompiles or skips, and cannot enter the baseline; a
  normal exit 1 is still a valid reference result.
- **Decimal64 companion (Sprint 741)**: x86-64 CI separately runs vendored
  `execute/pr80692.c` via `tools/verify/decimal64_signed_zero.py --gcc
  /usr/bin/gcc-14` (decimal-capable system GCC); GCC, ZeroCC JIT, and AOT
  must exit 0 with matching stdout at `-O0`..`-O3`, no skips. The pinned
  Bootlin gate lacks DFP, so corpus/exclusions/baseline are unchanged.

### Hang triage (`--hang-debug`)

Standalone mode (no sweep, no baseline update): confirms the hang with a
plain run (printing the exact `zerocc` invocation), then re-runs under
`gdb` as the inferior's parent (works under `yama/ptrace_scope=1`),
interrupts with SIGINT, and prints `bt` + source line + `x/4i $pc`. Config
order is the baseline's `TIMEOUT` configs (override with repeatable
`--hang-config CFG`); stops after the first hang unless `--hang-all`. AOT
binaries are kept under `/tmp/torture_work/hangdebug/<tid>/`; JIT frames are
frameless but the pc disasm shows the loop.

## 4. Burn-down history (summary)

Full per-sprint detail lives in [`docs/CHANGELOG.md`](../CHANGELOG.md);
this table keeps the milestones and bucket transitions.

| Sprint(s) | Milestone |
| :--- | :--- |
| 57 | Gate bring-up; five compiler bugs fixed (enum bitfield parser hang, implicit `return 0` in `main`, inlined-return width extension, bitfield brace-init packing, short-circuit lowering + optimizer multi-def guards); `execute/` MISCOMPILE 252 → 218 |
| 57–64 | Chunked burn-down M1 (TIMEOUT hangs) / M2 (partial-mode MISCOMPILE) / M3 (all-config MISCOMPILE, incl. `__vector_size__` types) and R1–R4 (REJECT clusters: undeclared builtins, declarator forms, struct-member forms, file-scope declarators) |
| 64 | MISCOMPILE 12 → 0 (later re-exposed in small numbers and re-burned); REJECT 519 → 480; PASS 2,447 |
| 65–75 | REJECT burn-down 480 → 15 (K&R definitions, `_Complex`, declarator/type-identity clusters, static-local initializers, GNU designators); remaining 15 documented architectural limits/stress tests |
| 86–103 | Target-bucket unskips (see pre-skip list); `untyped_assembly` 40 → 0 in Sprint 103 (`__builtin_apply`/`__builtin_apply_args`, non-inlinable snapshot) |
| 104–108 | Standalone `_Complex`, float-suffix order, `freopen`, `section` attribute on objects then functions; `named_sections` eliminated |
| 109–114 | `__int128` value model, wide bitfields/vector lanes (`int128` bucket eliminated, 113); TIMEOUT eliminated (114, `dg-timeout-factor`) |
| 115 | Reference to gcc-14 (C23 fixed enums); `execute/builtins` two-file family testable (115e); REJECT eliminated (115f); MISCOMPILE eliminated (115l, complex builtins inline expansion); external `float _Complex` psABI (115m) |
| 135–141 | `__label__` lists, SKIP-C89 strictness burn-down, reference to mandatory gcc-15 (141) |
| 159–160 | Clause-aware DejaGnu evaluation (NO-REF 23 → 1, REF-BUG 6 → 11); `-fsignaling-nans` unskipped, `_FloatN`/`__builtin_issignaling` |
| 179–247 | SKIP-C89 burn-down in tranches (+25, +25, +2) to 0 (247); PASS reaches 3,813 |
| 418–421 | Baseline refresh ratcheted 3 live miscompiles explicitly (PASS 3,813 → 3,810), then fixed back to 3,813 with no MISCOMPILE entries |
| 533 | Nightly heavy tier: full corpus vs checked-in baseline, never regenerated by the workflow |
| 735/741/757/882 | Reference sysroot launching + `REF-ENV`; Decimal64 signed-zero companion; `zero_rt.a` staging for both entry points |

The retired Stage 2b legacy-fallback sweep (`ZC_FB_TRACE=1` `[FB]` traces
over all 3,940 files) was the Stage 3 burn-down discovery tool; the legacy
parser it traced no longer exists.

## Related Concepts

- Return to [Root Index](./index.md)
- See [Build, Test & Verification Guide](./build-and-verification.md)
- See [Optimization Passes & Safety Invariants](./optimization-passes.md)
- See [Frontend, Type System & Semantic Analysis](./frontend-and-types.md)
