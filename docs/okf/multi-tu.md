---
type: Concept
title: Multi-Translation-Unit Driver (T1) & JIT Image Merge
description: How zerocc compiles multiple .c inputs - per-TU compile, the multi-TU JIT image merge (zero_cc_tu_merge), the global-registry snapshot discipline, and the extern-object store/load paths that make cross-TU globals work.
resource: driver/multi-tu
tags: [driver, multi-tu, jit, merge, relocations, globals, linker]
timestamp: 2026-12-23T13:45:02Z
generated: pi-agent
verified: engineering-lead
status: active
---

# Multi-Translation-Unit Driver (T1) & JIT Image Merge

`zerocc a.c b.c …` compiles every input and combines them. AOT combines via
per-TU objects handed to the system linker; JIT combines by merging all TUs
into one executable image before running `main`.

## Driver modes (`src/main.c`)

| Invocation | Behavior |
|---|---|
| `zerocc a.c b.c -o out` | per-TU raw object (`/tmp/zerocc_PID_i.o`) → system linker (`gcc`/cross-gcc) combines them |
| `zerocc a.c b.c --run` | each TU compiles into its own `ZeroCCCompiler`; `zero_cc_tu_merge` folds them into the first; one `zero_cc_execute_jit` on the merged image |
| `zerocc -c a.c b.c` / `-S` | one `.o` / `.s` per input (derived next to the input file); `-o` with `-c/-S` + multiple inputs is an error |
| `zerocc -E a.c` | preprocess-only: preprocessed source to stdout; `-o` for a single input; `-o` + multiple inputs is an error |

### Build-system compatibility (Sprint 52)

Stock Makefile/CMake invocations work: the ubiquitous gcc flags are **accepted and ignored** (`-v` notes each one) — `-g*` (DWARF 4/5 via [`dwarf-debug-info.md`](./dwarf-debug-info.md)), `-W*` (warning controls), remaining `-f*` (after `-fomit-frame-pointer`/`-fno-omit-frame-pointer`), `-m*`, `-std=c89..gnu23`, `-pthread`, `-pipe`, `-static`, `-shared`, `-pie`, `-no-pie`, `-x c|assembly|none`. Optimization aliases: `-O`→1, `-Os`→2, `-Oz`/`-Ofast`→3.

Newly **implemented** flags: `-U<macro>` (command-line undefine, applied in order with `-D` — `gcc -DFOO -UFOO` leaves FOO undefined), `-include <file>` (force-include, as if `#include "file"` on line 1; virtual headers resolve, missing file is a fatal error), `-isystem <dir>` (behaves like `-I`; no system-header diagnostic distinction yet). Unknown flags are still a hard error.

Driver gate: `make test-driver` (`tools/driver_tests.py`, 40 cases in
`test/driver/` — multi-TU JIT/AOT, cross-TU globals & doubles, 3-file call
chains, per-input `-c`/`-S`, duplicate-definition & missing-`main` errors,
plus `-MD/-MMD/-MF/-MT` dependency generation, `-E` preprocess-only, and the
Sprint 52 build-system compatibility flags).
`test/driver/%` is excluded from the `make test` glob like `test/diag/%`.

## Dependency Generation (Toolchain T0: `-MD`, `-MMD`, `-MF`, `-MT`, `-MP`)

ZeroCC supports Makefile-compatible dependency generation:
- `-MD`: Emits a dependency rule with all physical includes, including headers found in `-isystem`, the bundled sysroot or host system search paths. A virtual header has no file prerequisite.
- `-MMD`: Emits the same rule for user headers only. Includes reached through a system header also drop out. If both flags appear, `-MMD` wins.
- `-MP`: Emits phony targets (empty rules with no prerequisites) for each dependency, so `make` does not fail when a header file is deleted. Requires `-MD` or `-MMD`.
- `-MF <file>`: Specifies destination `.d` dependency file path (defaults to output file with `.d` extension, e.g. `main.d` from `main.o`).
- `-MT <target>`: Specifies target name in the dependency rule (normally `main.o` from `main.c`, or `main.s` under `-S`). With `-MD`, an explicit output path is preserved in the target; `-MMD` retains the historical basename default.
- `-E`: Preprocess-only mode — writes the preprocessed source to stdout (or to the `-o` file; `-o` with multiple inputs is an error, as in gcc). Under `-E` the default dep target/file are derived from the **input** name (`main.c` → `main.d`, target `main.o`), matching gcc — not from `-o`.
- Included files are automatically deduplicated.
- Verified in `make test-driver` (`tools/driver_tests.py`), confirming valid GNU Make parsing.

## The merge (`src/zero_cc/core/multi_tu.h`)

The JIT runs **one** image (text+rodata on an RX page, `.data` on an RW page;
every relocation resolved by **name** at patch time in
`zero_cc_execute_jit`). Merging TU `tu` into `base`:

- `.text`/`.rodata`/`.data` are appended at 16/8/8-aligned bases; every
  `tu` offset shifts by the per-section base.
- Function table is appended (re-based); a duplicate *definition* is a
  multiple-definition error — **except** for weak/strong and static coexistence
  (Sprint 125): a **strong definition beats a weak one** (the base's weak entry
  is re-pointed at the strong definition and its `is_weak` cleared), weak-vs-weak
  keeps the first, and **same-named `static` (internal-linkage) functions from
  different TUs may coexist** (legal in C and in ELF objects; zlib's 15-TU
  `fixedtables` in `inflate.c`/`infback.c` used to fail the merge). This mirrors
  the host ELF linker's weak/strong + internal-linkage semantics so the JIT
  merge and the AOT `ld` path resolve identically. `__attribute__((weak))` is
  rewritten to a `__zc_weak__` marker by the preprocessor; `ZeroCCFunction`/
  `ZeroCCGlobalVar` carry `is_weak`; AOT emission uses `ELF_STB_WEAK`.
- Relocations need no retargeting: call targets and `&global`/`OP_MOV_GLOBAL`
  references are bare names resolved at patch time against the merged table
  and registry.
- `str_relocs` shift both fields; `data_relocs` shift by the data base
  (rodata targets by the rodata base).

### Global-registry discipline (the trap)

`reset_global_vars()` runs at the **start** of every `zero_cc_compile_c99`, so
compiling TU `i` wipes the merged registry. The driver therefore:

1. snapshots the merged registry (TUs 0..i-1, merged offsets) **before**
   compiling TU `i`;
2. after the compile, re-bases TU `i`'s own entries (the registry's current
   contents) by `align8(base->data.length)`;
3. re-appends the snapshot (via `zero_cc_global_vars_reserve`);
4. only then calls `zero_cc_tu_merge` (which no longer touches the registry).

### Multi-TU static locals & JIT lifecycle

- **Static local variable mangling (`src/zero_cc/parser/decl_local.c`)**:
  Within a translation unit, static local variables are named `__sl_%zu`. In a multi-TU compile, each TU's sequence previously restarted at 0. Because JIT relocations resolve globals by name at patch time, TU 1's `__sl_0` bound to TU 0's memory (e.g. zlib's `deflate.c` `my_version` colliding with `example.c`'s static string). `decl_local.c` now qualifies names as `__sl_%d_%zu` using `c->tu_index` whenever `c->tu_index > 0`, isolating static locals across all merged TUs.
- **JIT `atexit` lifecycle (`src/zero_cc/types/symbol_mgmt.h`)**:
  JIT code registering callbacks with libc `atexit` crashes if host glibc invokes unmapped JIT code pages during process exit. `zero_cc_resolve_symbol` intercepts `atexit` with `zero_cc_jit_atexit`, tracking registered function pointers in `g_jit_atexit_handlers` and running them in reverse registration order before `zero_mmap_free` releases the JIT execution pages.
- **JIT command line `main` arguments (`src/zero_cc/jit/execution.h`)**:
  `zero_cc_execute_jit` supplies standard default `argc = 1` and `argv = {"zerocc", NULL}` when invoking JIT `main` with a null context, satisfying command-line assertions (such as SQLite shell's `assert(argc >= 1 && argv && argv[0])`).

## Cross-TU globals: extern-object load/store

An `extern int counter;` declaration is registered in the **function table**
with `is_external=true` (no separate global-var table entry in that TU). The
lowering must therefore handle extern objects on both sides:

- **Load** (`NODE_IDENT`, `lowering/expr.c`): function-table fallback —
  `OP_MOV_GLOBAL` (address patched at run/link time) + deref; FP externs
  (`float`/`double`) must take the `vloadss`/`vloadsd` path, not the integer
  deref (raw IEEE-754 bits).
- **Store** (`NODE_ASSIGN`, same file): the same fallback emits
  `OP_MOV_GLOBAL` + width/FP-correct store. **Pre-T1 this path did not
  exist** — a store to an extern-only global fell off the end of
  `NODE_ASSIGN` and was silently dropped, so `g += 1` on a cross-TU global
  compiled to a no-op.

## Full Multi-TU In-Memory JIT for Large Projects (Sprint 250)

ZeroCC supports full in-memory JIT execution (`--run`) of large multi-TU projects with 100% byte-for-byte behavioral parity with host GCC:
- **15+ Translation Unit ZLIB (`test/projects/zlib/`)**: All 15 core TUs (`adler32.c`, `compress.c`, `crc32.c`, `deflate.c`, `infback.c`, `inffast.c`, `inflate.c`, `inftrees.c`, `trees.c`, `zutil.c`, `uncompr.c`, `gzlib.c`, `gzread.c`, `gzwrite.c`, `gzclose.c`) plus test harnesses (`example.c`, `minigzip.c`) merge into a single JIT image directly in memory.
- **SQLite 3 Amalgamation directly in RAM (`test/projects/sqlite/`)**: Both `shell.c` and the 255k-line `sqlite3.c` amalgamation compile and execute directly in memory via `--run`. Verified on:
  - CLI commands (`--version`).
  - Full on-disk SQL test suite (`sql_suite.sql` on a newly created SQLite database).
  - Pure in-memory SQLite database execution (`:memory:`) running complex queries, joins, triggers, views, CTEs, transactions, aggregations, and window functions directly in RAM.
- **cJSON Complete Unity Battery (`test/projects/cjson/`)**: All 20 Unity test suites (`parse_number`, `parse_array`, `parse_string`, `parse_object`, `parse_value`, `parse_examples`, `parse_hex4`, `parse_with_opts`, `print_number`, `print_array`, `print_string`, `print_object`, `print_value`, `readme_examples`, `misc_tests`, `cjson_add`, `compare_tests`, `json_patch_tests`, `misc_utils_tests`, `old_utils_tests`) and standalone demo execute directly in memory under JIT and match GCC byte-for-byte.
- **Gate**: Validated via `python3 tools/verify/project_runs.py --jit` (51/51 behavior matches, 0 failures, 0 skipped).

## Unnamed prototype parameters (C99 6.7.6.3)

`int f(int, int *);` — parameter nodes must be created for **unnamed**
parameters too (empty name), in **both** parameter-parse loops:
`zero_cc_compile_function` (`jit/compile.h`, file scope — the one that feeds
the function table + semantic scope) and `zero_cc_synchronize_ast`
(`parser/ast_stmt.h`). Pre-fix, unnamed params were silently dropped, so
`int f(int);` parsed as a **0-parameter prototype** and legal calls were
rejected by the Sprint-42 arity checker (and argument promotion to the param
type was skipped). `(void)` remains the zero-parameter marker (explicit
prototype, no param).

## Whole-Program Link-Time Optimization (`-flto`, Sprint 195)

With `-flto`, compilation uses a two-phase pipeline (`src/zero_cc/core/lto.h`) across both AOT (`-o` / `--zerocc-link`) and JIT (`--run`):
- **Phase 1 (`lto_phase = 1`)**: Each TU runs parsing and semantic analysis into its own `ZeroCCCompiler`, cloning function bodies into `tu_ast_arena` (`fn->lto_body`), snapshotting `c->locals` into `fn->lto_locals`, and keeping the semantic `perm` arena (`lto_kept_perm_arena`) alive until after Phase 2.
- **Analysis & Phase 2 Lowering**: `zero_cc_lto_analyze` + `zero_cc_lto_optimize_and_lower` resolve weak/tentative symbols across TUs, propagate read-only scalar globals, run a 3-round constant-return & IPCP fixpoint, refine `lto_can_cross_inline`, and demand-lower live functions from `main`, `_start`, custom sections, `.data` relocs, and non-LTO `ext_roots` before marking dead functions/globals `lto_eliminated`.
- **Static Isolation in `zero_cc_tu_merge`**: For non-0 TUs merged into `base` (`tu->tu_index > 0`), non-eliminated `is_static` functions and globals (plus matching `relocs` and `data_relocs` `target_extern_name` entries) are qualified as `__zc_tu<idx>_<name>` so same-named file-scope `static` symbols across TUs stay isolated in `--run` JIT images. Eliminated functions and globals (`lto_eliminated`) are skipped cleanly.

## Known limitations (documented, out of T1 scope)

- Non-LTO `-O` merges rely on `zero_cc_tu_merge`'s `__zc_tu<idx>_<name>` isolation on `tu_index > 0` for `is_static` symbols without `__asm` collisions, while `-flto` AOT keeps strict per-TU ELF `STB_LOCAL` isolation.
- `_Thread_local` storage is per-compiler and not merged.
- `int *p = &g;` initializers referencing a *cross-TU* global: **fixed
  (Sprint 43, T2)** — the emitter now registers a by-name (kind-2) data
  reloc for extern targets. AOT emits a `.rela..data` `R_X86_64_64` against
  the UND symbol (both the own linker and the system linker resolve it); JIT
  resolves it against the merged global registry at patch time. Gate: the
  `cross_ptr` / `crossptr2` cases in `make test-linker` / `make test-driver`.
- The AOT `-o` path links through the **system** linker by default; the own
  linker (T2, `--zerocc-link`, see `own-linker.md`) is now available for
  x86-64.
- Sprint 371: the JIT `atexit` handler table (`zero_cc_jit_atexit`, `zero_cc_jit_atexit_run`) has one definition in `src/zero_cc/jit/jit_atexit.c`. It used to be `static` state in `symbol_mgmt.h`, so each including translation unit had its own copy and registration and the run at exit only agreed when both happened in one unit. Behavior is unchanged (handlers run last-registered first, table of 64).

## Aggregate array addresses (Sprint 1081)

LTO scalar aggregate folding in expression lowering does not read bytes
for array-valued member and index results. Those nodes still lower to
addresses, so a direct array address and an equivalent initializer
relocation compare equal. Scalar aggregate loads still use the existing
fold when it can prove their values.
