---
type: Guide
title: Build, Test & Verification Guide for Agents
description: Practical commands and rules for building ZeroCC, running the 165-test suite, the optimizer sweep, C99/C11 verifiers, testing JIT vs AOT compilation, and running ABI/OKF verifiers.
resource: workflows/build-and-verification
tags: [build, testing, verification, makefile, sret, c11, vla, okf, opt-sweep]
timestamp: 2026-12-21T14:21:36Z
timestamp: 2026-12-19T13:08:18Z
timestamp: 2026-12-19T13:05:35Z
timestamp: 2026-12-19T12:20:01Z
generated: antigravity-agent
verified: engineering-lead
status: active
---

# Build, Test & Verification Guide for Agents

Sprint 665: the default strict AOT `verify_ir_scan.py --mode aot` corpus also compiles `test/isa_qemu/89_fib_one_edge.c` and `90_scalar_reduce.c` at its standard O0/O2/O3 levels. They cover operand-shape checks for their lowering fast paths; an explicit custom glob retains its own selection.

Follow these workflows whenever modifying ZeroCC.


Main-branch push CI ignores changes confined to `*.md` files (Sprint 615). A push that includes a non-Markdown path still runs CI. Pull-request CI, nightly schedules/manual dispatch, and release triggers are unchanged.

`make test-opcode-table` validates the opcode registries and the generated README IR counts. After changing the opcode registry, run `python3 tools/verify/readme_ir_counts.py --write` to refresh the two marked README spans, then run the gate. Run the gate locally for README-only changes too; CI triggers are unchanged.

`python3 tools/verify/backend_matrix.py --write` refreshes backend wiring and evidence-scoped support docs. Run `make test-backend-capability` for the RV64 VSETVLI pilot: initialized RV64 slots plus x86-64/AArch64 negatives, raw/text codegen and QEMU execution at VLEN 128. It needs RVV 1.0 QEMU and RV64 GNU cross tools and fails if they are absent. The README lists coverage, not results for the current revision or claims of native Windows/macOS execution.
## 1. Building ZeroCC

Hosted x86 emitter diff (Sprint 731) runs two workers across fixtures, one optimization level at a time. The serial level order prevents a fixture that reuses a filename from running alongside another level of itself. The push/PR gate still runs every level and the cross emitter gate is unchanged.

The CLI first links with a bootstrap symbol table and regenerates it from the result. If the generator rewrites the table, Make compiles the new table into its own object before relinking, so embedded-only symbol lookup works on the initial build. A generator or relink failure must not leave the bootstrap binary at the final path.

`-Wp,-MD,FILE` writes dependencies through the preprocessor, including physical system headers. With no driver `-MD` or `-MMD`, its default target is the source basename with `.o`, not the driver `-o` path; explicit `-MT` still wins.

`-E -P` accepts the usual GCC option for preprocessing without line markers. ZeroCC already omits line markers with plain `-E`; both forms honor `-o`.

`-E -dM` prints the final active macro definitions after preprocessing, including target builtins, `-D`/`-U`, and header definitions. It suppresses ordinary C text and honors `-o`. It does not add assembly input support.

The driver gate (`make test-driver`) stages the bundled x86_64 sysroot through `sysroot-x86_64` before running the archive-search regression. The full `make sysroot` target uses the same x86_64 target and additionally stages RV32. Linux CI runs the driver suite before any compiler build, with no `build` directory. It then verifies `build/bin/zerocc` is up to date and an ordinary build leaves the executable untouched. Later checks reuse that build.

A link with no `-o` defaults to `a.out` (Sprint 712, autotools-probe parity). The default is link-mode only (Sprint 762): `-c`/`-S` derive one output name per input, `-E`/`--emit-zir` write to stdout, and `--run`/`--run-pe`/`--run-macho` execute in-process, so none of those modes may receive a synthetic `-o`. The driver gate pins both sides (`c-multi`, `s-multi`, `dep-mmd-default`, `link-no-o-aout`).

Sprint 719 split predefined macros into `preprocessor_builtins.c`, expression operators into `ast_expr_ops.c`, constant-value primitives into `const_value.c`, scalar FP initializers into `init_scalar_fp.c`, and shared SysV eightbyte classification into `sysv_eightbyte.h`. The local initializer leaf-count helper lives with initializer declarations. The existing SIZ001 ceilings remain unchanged; see [size and structure](../coding_style.md#41-size-and-structure-adopted-by-the-refactor-program-stage-a).

> **Note**: The Makefile target is `make all` or `make build/bin/zerocc` (there is no `make build` target). Incremental builds track header dependencies automatically via `-MMD -MP`.

### Opt-in native CMake toolchain (Sprint 703)

`tools/toolchain/zerocc.cmake` locates `zerocc` on `PATH` or accepts an absolute
`ZEROCC_EXECUTABLE` path and passes it into `try_compile`. Its C-only rules map
C99, C11 and C23 to driver dialect flags and use `-MMD` for project header
tracking. They neither advertise granular GNU features nor alter the compiler
ID or predefined macros. C17 remains a driver alias with the C11 macro value.

The sources under `test/cmake/src/` belong to the stand-alone CMake smoke,
not the host-GCC `test/*/*.c` gate. Run it with a fresh compiler:

```sh
cmake -S test/cmake -B build/cmake-smoke \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/tools/toolchain/zerocc.cmake" \
  -DZEROCC_EXECUTABLE="$PWD/build/bin/zerocc"
cmake --build build/cmake-smoke
ctest --test-dir build/cmake-smoke --output-on-failure
```

### Vendored Static-Musl Host Toolchain (Sprint 143)

`build/bin/zerocc` and every test binary linking the ZeroCC compiler library are built fully statically against the vendored musl (`third_party/vendor/musl/musl-1.2.6`), removing all host-glibc runtime dependencies (`ldd build/bin/zerocc` reports "not a dynamic executable").

- **Build script**: `tools/musl_host_toolchain.sh` builds static `libc.a` into `build/musl/` and emits `build/bin/musl-gcc` specs wrapper.
- **Linker flags**: `-static -no-pie -Wl,--whole-archive $(MUSL_LIBC) -Wl,--no-whole-archive`. The `--whole-archive` flag ensures that the full libc symbol set (`printf`, `sin`, `malloc`, etc.) is retained in `.symtab` for JIT user programs.
- **Self-hosting dlfcn**: Musl ships stubs for `dlopen`/`dlsym`/`dlclose`/`dlerror` in static mode. The build strips their `.lo` or `.o` archive members from `libc.a`, and `zero_rt/dlfcn/dlfcn.c` implements them via `/proc/self/exe` ELF symbol table inspection.
- **JIT external call convention**: x86 external calls are emitted as `call rel32` with a relocation. At JIT finalization, near targets (<=2GB) get the rel32 patched directly; far targets (the usual in-process layout, where host libc sits ~128GB from the JIT page) are re-aimed at a detour-style trampoline in a pool inside the same RX mapping (`ff 25 00 00 00 00` + 8-byte absolute target), so in-process tests need no special flag. Setting `comp->jit.mode = 1` before `zero_cc_compile_c99` instead makes the x86 backend emit the 11-byte absolute form (`mov r11, imm64; call *r11`, `is_abs_call`), which the CLI `--run` path uses. Undefined externals and pool exhaustion remain clean compile errors.

```bash
# Build compiler binary and all test binaries
make all

# Build only the ZeroCC compiler binary
make build/bin/zerocc

# Full clean rebuild (use when changing Makefile or switching branches)
make rebuild
```

### Stale-build guard

`main()` (src/main.c) runs a layout check before anything else: `zero_cc_ast_node_size() != sizeof(ZeroCCASTNode)`. `zero_cc_ast_node_size` is declared in `src/zero_cc/parser/parser.h` and defined in `src/zero_cc/parser/parser.c`; it returns the `ZeroCCASTNode` size compiled into the `parser` object file, which `main` compares against its own `sizeof`. If they differ, an object file was built against an older AST-node layout and would corrupt the AST at runtime, so the binary aborts with a "stale build objects" message. **Implication: any change to the `ZeroCCASTNode` struct layout (adding/removing/reordering fields) requires a full `make clean && make build/bin/zerocc`** — an incremental build that recompiles only some objects leaves the mismatch in place.

### Stale binaries after branch switches / worktree jumps

`make build/bin/zerocc` only rebuilds when its prerequisites (source + headers + objects) are newer than the binary. It does **not** detect that the binary on disk was built from a *different branch's* source. Common stale-binary scenarios:

- **Worktree hopping**: you edit + rebuild in worktree A, then run `./build/bin/zerocc` from worktree B (or `main`) whose source lacks those edits. The binary is newer than B's source, so `make` thinks it's up to date and runs stale code — you see pre-edit behavior or old bugs.
- **Branch switch**: `git checkout` swaps source files on disk but `build/bin/zerocc` keeps the previous branch's machine code. Until you rebuild, the binary reflects the old branch.
- **Rebasing / force-pull**: same class — source changes underneath an already-built binary.

**Best practice**: after switching branches or jumping between worktrees, run `make rebuild` (or `make clean && make build/bin/zerocc`) before trusting `./build/bin/zerocc` output. This is cheap (~8-10s) and is the standard reason the Makefile lists "switching branches" under `make rebuild`:

```bash
# After `git checkout`, `git pull --rebase`, or moving between worktrees:
make rebuild
make test-san      # then re-verify against the fresh binary
```

Header dependencies themselves are tracked correctly via GCC `-MMD -MP` `.d` files (`DEPS = $(shell find $(BUILD_DIR) -name "*.d")` + `-include $(DEPS)`), so ordinary incremental edits within one branch are safe. The stale-binary class is purely a *binary-vs-source-branch mismatch*, not a dependency-tracking defect.

### Project-header include convention

All project headers are included **relative to the include roots `-Isrc -Iinclude`** (the single include-root convention, normalized in Sprint 42): `src/zero_cc/core/core.h` is included as `#include "zero_cc/core/core.h"`, and `include/zero_cc.h` as `#include "zero_cc.h"`. Do **not** use `../`-parent-relative (`"../types/types.h"`) or bare-sibling (`"ir.h"`) forms for project headers — they are fragile under file moves. System/external headers keep the angled form (`<stdio.h>`). Two dormant freestanding placeholders are exempt: `"zero_elf.h"` (elf_emitter.h `#else` branch) and `"zero_posix_baremetal.h"` (posix_libc.h, `ZERO_NOLIBC`/`ZERO_FREESTANDING` guard) — both reference headers not yet created.

- **Include order**: prescribed for new/touched files — sibling header first, then system (`<...>`), then project ("zero_cc/..."). The existing tree is mixed (≈half the files lead with project headers); untouched files are not churned.
- **Why `include/` is flat (design decision)**: the common `include/<project>/` subdirectory pattern is deliberately **not** used. `threads.h` emulates the *system* `<threads.h>` and must resolve as a bare root name for test binaries compiled with host gcc + `-Iinclude`; `zero_cc.h` is a single-file umbrella API, and the collision risk the subdirectory pattern guards against only materializes when multiple projects share an include path (this tree does not). **Revisit trigger:** a second public header family (e.g. the `zero_rt` runtime API) → migrate to `include/zero_cc/` + `include/zero_rt/` in one step, keeping a `zero_cc.h` shim for compatibility. Full style reference: `docs/coding_style.md`.

### Developer Tooling & Verification Prerequisites

| Category | Tools & Minimum Versions | Role in ZeroCC Verification |
|----------|--------------------------|-----------------------------|
| **Core Build** | `make` (4.0+), Host `gcc` (13.0+), `python3` (3.8+), `git` | Building compiler binaries, `zero_rt` runtimes, test harnesses, and running test orchestration scripts. |
| **Dialect Conformance** | `gcc-15` (15.0+), `gcc-14` / `gcc-13` | Differential verification across dialects (`-std=gnu23`, `c23`, `c11`, `c99`, `gnu89`) via `make test-c23` (`tools/c23/test_c23.py`) and diagnostic tests (`tools/verify/diag_battery.py`). Overridable via `C23_GCC`. |
| **Cross-ISA Emulation** | `qemu-user-static` (8.0+), `aarch64-linux-gnu-gcc`, `riscv64-linux-gnu-gcc` | User-mode emulation under Linux for cross-ISA verification (`make test-isa128`). |
| **AVX-512 EVEX Gate** | `make test-avx512` (`tools/verify/avx512_diff.py`) | Diffs raw EVEX object (`zerocc -c`) vs GNU-as `-S` objdump across 24 AVX-512/FP16 tests × 4 `-O` levels (96/96 runs, 183 distinct EVEX/mask mnemonics; hardware exec skipped when host lacks AVX-512F). |
| **Static Musl Reference** | `musl-gcc-<arch>` (in `~/.local/bin`, via `tools/toolchain/setup_musl_cross.sh`) | Fully static reference binary generation for raw emitter differential testing (`make test-isa-qemu`); the x86_64 wrapper wraps `gcc-15` (Sprint 142), the cross wrappers wrap the installed cross gcc (riscv32 uses `rv32imac/ilp32/libgcc.a` from `gcc-riscv64-unknown-elf`). |
| **Workflow / Supervision** | `tmux` | Detaching and supervising long-running gates (such as `make test-torture`) without agent/shell command timeout. |
| **Inspection & Profiling** | `gdb` (15+), `valgrind`, `perf` | JIT machine-code disassembly, stack-frame inspection, and `--profile-opts` pass timing. |

## Optimizer guardrails (Sprint 487)

- CI keeps the IR verifier scan and a strict type-tag gate at `-O0`, `-O2` and `-O3` (16-file sample at Sprint 487; full corpus since Sprint 534, below). A failed compile, timeout, missing tag dump, producer mismatch or verifier finding fails the gate.
- `python3 tools/verify/torture_run.py --ci-subset` requires every case in `test/torture/ci_subset.txt` to pass. It exercises the full optimization-level and JIT/AOT matrix for the selected control-flow and alias cases. It cannot update the existing torture baseline.
- `python3 tools/verify/ilp32_fuzz.py --seed 1 --n 8 --jobs 4` covers 80 deterministic programs across AArch32 and RV32 under QEMU. Larger local sweeps remain necessary for shared optimizer work.
- `python3 tools/verify/runperf.py --check --size-only --runs 1` verifies all nine x86-64 `-O2` checksums and enforces `test/runperf/ci_ceiling.json`. It never gates on wall time. `test/runperf/baseline.json` stays at Sprint 467; the checker reports outstanding S-E code-size debt against it separately from CI growth. Keep that recovery target even when an approved ceiling changes. Sprint 528 ratcheted the ceiling to measured text at `756d2abc` (sieve 801->638); Sprint 533 follow-up ratcheted qsort_cmp 1013->1016, str_scan 1139->1142, sum_count 1667->1680 at `ce6de0cf` after the ternary sign-extension correctness fix grew text. Sieve debt vs 467 remained +19 (638 vs 619) until Sprint 561 (S-E allocator hints + loop-weighted spill costs) recovered it: sieve 638->496, all nine ceilings ratcheted down to measured text (copy_loop 883, fib_calls 326, hash64 322, matmul 1247, qsort_cmp 879, str_scan 980, struct_update 1264, sum_count 1239). Sprint 563 (S-F extension tracking) ratcheted all nine down again to measured text (copy_loop 862, fib_calls 314, hash64 319, matmul 1238, qsort_cmp 870, sieve 479, str_scan 959, struct_update 1255, sum_count 1187; total 7636->7483). Sprint 654 follow-up permits only the measured `fib_calls` growth from 314 to 323 bytes for the recursive base-case fast path; all eight other ceilings, checksum checks and the Sprint 467 baseline stay unchanged. Sprint 689 tightens the current x86-64 `-O2` ceilings to the measured post-687 output: copy_loop 783, fib_calls 202, hash64 257, matmul 1177, qsort_cmp 806, sieve 448, str_scan 799, struct_update 961, sum_count 1024 (7,492 to 6,457 bytes total). This is the size ceiling, not a timing or baseline update.
- Sprint 528: `tools/verify/verify_ir_scan.py` runs `--jobs` parallel compiles (default CPU count) with private object paths, largest-file-first, `--timeout` 180s per compile. The nine board fails (exe_test/jit_wx_test/regalloc_test x -O0/-O2/-O3) verify clean uncontended (~1s each; full scan 1008 compiles, 0 findings) and were shard-contention timeouts under the old sequential 60s budget, not verifier findings; no xfail is recorded for them.
- Sprint 528: CI has a non-blocking gnu23 probe (`continue-on-error`) syntax-checking every compiler TU with Bootlin gcc 15 `-std=gnu23`, excluding the five `.c` include-fragments; 174/174 clean at introduction. The project std remains gnu17.

## GCC sanitizer atomic fixture (Sprint 551)

- `test/jit/atomic_compound_rmw.c` tests floating exchange, store, compare-exchange and load through ZeroCC's header when compiled by ZeroCC, and through GCC's generic builtins when compiled for the glibc host sanitizer suite. The repo header maps the standard macros to `_n` builtins, which GCC restricts to integral or pointer operands. Static-musl fixture coverage is unchanged.

## Native decimal fixture compiler (Sprint 547)

- The GitHub `test` job checks the unchanged `test/jit/vector_member_test.c` with GCC 14 for decimal float and fixed-underlying enums. `make test` routes that fixture through `ZC_DFP_TEST_CC` with the existing static-musl specs. Sprint 819 uses the same route for `test/jit/decimal32_deref_bits.c`, which needs decimal float support for its reference executable. Neither change makes ordinary native test builds require a DFP-capable default compiler.

## Loop idiom coverage (Sprint 489)

- `make test-driver` gates loop idiom assembly shape on five targets and native x86-64 JIT behavior at `-O2` and `-O3`. Sprint 660 adds x86-64 member read-width checks in raw objects and GNU-assembled text at `-O0` through `-O3`, with GCC execution comparison and corresponding five-ISA coverage.
- The cross-ISA job also runs `tools/verify/isa_qemu_diff.py --strict --opt-level 2 --only 61_loop_idiom_overlap.c 62_loop_idiom_proof.c` and repeats it at level 3. All 20 comparisons must pass. Missing tools, missing cases, build failures, timeouts, crashes and output or exit-status differences block CI. (Superseded by Sprint 532 full-corpus wiring below; the -O3 loop-idiom pair is kept.)

## Gate-width wiring (Sprint 532)

- CI `test` job runs `make test-abi-interop` (30 cross-TU scenarios, gcc control + zerocc caller/callee directions at -O0/-O1/-O2) — previously local-only, despite being the oracle shape that caught the 524/526/527 long-double ABI bugs. Reference/link compiler in CI is the runner's system gcc (`ABI_INTEROP_GCC=/usr/bin/gcc`): the pinned Bootlin gcc 15 is `--disable-decimal-float` so `s27_decimal` cannot compile under it, and its static glibc is newer than the runner's. Scenarios whose `flags:` need a CPU feature the host lacks (avx/avx512f/avx512fp16 — e.g. FP16 on Zen 4 runners, AVX-512 on older runners), or decimal float when the reference gcc has none, print `[skip]` with the reason and are counted in the summary line; they never pass silently. Locally on the dev VM (no AVX512-FP16): 29/30 ok, 1 skipped, ~70s.
- Sprint 608: the ABI interop runner recognizes either exact host token `avx512_fp16` (Linux) or `avx512fp16` for `-mavx512fp16`. `s21_float16` runs on supporting hosts; CPUs lacking FP16 still get a counted skip. The runner regression is `python3 -m unittest tools.verify.test_abi_interop`.
- CI cross-ISA (`ilp32`) job runs the full `test/isa_qemu/` corpus strict at -O2 (63 files x 5 ISAs, header opt-outs excluded-and-counted per Sprint 542) plus the loop-idiom pair at -O3, replacing the previous 2-file-only step. The job already provisions qemu-user-static and the five static-musl reference wrappers. Local full-corpus strict run ~42s at -O1 on the slow shared VM (250 ok; 61 riscv32 REF-FAILs are this VM's missing libgcc infra, not CI's — CI builds the riscv32 wrapper with `gcc-riscv64-unknown-elf` libgcc), so no sharding was needed. First real CI run is the verification for runner-side duration and the riscv32 reference.
- The strict type-tag sample covered 16 files (48 compiles) including local promotion, a distant use, signed shifts, `_Bool` normalization, complex varargs, LICM, SCCP and loop idioms. Superseded by Sprint 534 full-corpus wiring below.

## Nightly heavy tier (Sprint 533)

- `.github/workflows/nightly.yml` runs on a schedule (07:17 UTC) plus `workflow_dispatch`; per-PR CI is unchanged. Three jobs, no `continue-on-error` anywhere — a red nightly is a real gate failure, with failing cases/seeds in the job log and step summary and repro logs uploaded as artifacts (30-day retention).
- **Full c-torture**: `torture_run.py --parallel 4 --repro` over the whole 3,940-test corpus, then `--chunk heavy` (the 6 `run_expensive_tests`), against the checked-in `test/torture/baseline.json` ratchet (baseline totals at introduction: PASS 3,813 of 3,940). The baseline is never regenerated by the workflow; new MISCOMPILE/REJECT or a PASS regression fails the job. Per-PR CI still runs only the pinned 20-test `--ci-subset`. Reproduce locally with `make test-torture` (gcc-15 reference required).
- **Rotating-seed differential fuzz**: 500 seeds at `-O0`/`-O2` AOT + JIT, vs the per-PR fixed smoke (120 seeds, base seed 20261114, `-O0`). Seed policy: base seed = UTC date `YYYYMMDD * 1000`, so consecutive nights sweep disjoint ranges and a same-night rerun reproduces the same programs; the seed is printed in the log and summary. Replay a night with `python3 tools/fuzz/fuzz_diff.py --base-seed <seed> --seeds 500 --levels 0 2`, or one failing program with `--base-seed <absolute-seed> --seeds 1`. `workflow_dispatch` accepts a `base_seed` override.
- Sprint 915: signed `__int128` fuzz checkpoints use two in-range `ULL` tokens in a typed expression. Negative checkpoints use a representable magnitude minus one to cover `INT128_MIN` without signed overflow. This fixes seed 20261220139, which failed the GCC self-check before reaching ZeroCC. Replay the original Dec 20 window with `--base-seed 20261220000 --seeds 500 --levels 0 2`; no seed exceptions or baseline changes.
- **Rotating-seed ILP32 fuzz**: same derived seed, `--n 40` (400 cases across AArch32/RV32 under QEMU) vs per-PR `--seed 1 --n 8` (80 cases). Reproduce with `python3 tools/verify/ilp32_fuzz.py --seed <seed> --n 40 --jobs 4` (musl reference wrappers required).
  Sprint 566 compares raw output bytes and escapes invalid bytes only in displayed compile diagnostics.
- First rotating-seed slice (base 20261213000) found a generator-model defect at seed 20261213051, not a compiler bug: `uac()` in `tools/fuzz/fuzz_diff.py` returned the signed type for equal-width mixed operands, so the model evaluated `unsigned long > long` signed while gcc and zerocc both convert the long to unsigned. Fixed in the same sprint: unsigned wins at equal width, `apply_bin` masks operands to the common type before div/mod/bitwise, shifts use the promoted left-operand type (C 6.5.7), and every non-`int` model literal is cast to its model type on emit (bare literals are `int` in C; only >=64-bit literals were cast before, and the signed-wins bug masked the <64-bit divergence); `uac()` applies integer promotions first, and model arithmetic right shift floors (`-14 >> 3 == -2`, not truncation). The fixed 120-seed smoke never generated these shapes. A second disjoint 500-seed range found a real compiler bug (seed 20261214209): ternary arms moved into the result temp raw, so a signed arm of an unsigned common type stayed sign-extended in the 64-bit temp and widened to -10830 where C has 4294956466; the joined result is normalized to the common type in `ir/lowering/expr/ternary.c`. Regression: `test/jit/ternary_unsigned_common.c`.
- Not in this tier: self-host (496-499, known broken), Windows/macOS execution. (Emitter-diff on non-x86 twins landed in per-PR CI in Sprint 562, below.) Scheduled workflows only run from the default branch, so the first nightly run after landing is the verification for runner-side duration (job timeouts: torture 240 min, fuzz jobs 120 min).

## Type-tag full-corpus gate (Sprint 534)

- CI `test` job runs `python3 tools/verify/type_tag_verifier.py --ci --jobs 4`: the full sweep corpus (test/jit, test/aot, test/licm, test/inline_audit minus host-API embedding tests, plus test/san under `-fsanitize=undefined`) and the pinned extras (isa_qemu shapes and the embedding fixtures the sweep excludes) — 351 files x -O0/-O2/-O3 at introduction, replacing the 16-file sample. `--jobs N` parallelizes compiles; results and counts are order-deterministic.
- Strict/fatal: compile failure, timeout, producer flag/tag mismatch (the in-compiler `type-tag check:` stderr line, warn-only in the compiler itself), missing tag dump, or any I1-I10 violation fails the gate with the file/level named; skips are counted in the summary and are always 0 in `--ci` mode. `--verify-all` keeps exploratory behavior (compile failures are SKIP lines) for local investigation.
- Sprint 714: the verifier requests a tag-ID snapshot after compaction and before optimization. For I1/I2 missing tags, it separates IDs outside the tag table, user temps without producer evidence, and surviving operands whose known producer tag disappeared. Only the last category fails; strict mode refuses incomplete snapshots. This does not attribute missing tags from before compaction. Run `python3 tools/verify/type_tag_verifier_test.py` to verify the attribution and failure paths with synthetic dumps.
- First strict full-corpus run (dev VM, 1.5 shared CPUs): 351 files, 40,784 functions, 192,439 tagged temps, RESULT OK, 0 skipped, 4m03s at `--jobs 4` (old sample 14s; sequential sweep 343 files 5m06s). No findings, so no compiler fix and no xfail/skip list was needed. Per-PR cost is acceptable inside the 60-minute test job; no nightly split needed.

## 2. Running the Test Suite

### Driver response-file storage (Sprint 540)

`@file` expands whitespace-delimited arguments into a vector borrowing
strings from the original argv and from owned file buffers. The driver
keeps these buffers through compilation or execution, then releases them
on both normal and early exits. The driver verifier exercises multiple
files, argument-vector growth, and success and error exits. This keeps
LeakSanitizer from failing the driver when `make asan` builds `zero_rt`.

Host sanitizer development builds require GCC 14.4 or newer. Run `make asan HOST_GCC=/path/to/gcc` if your default GCC is older. GCC 14.3 failed some host-built AVX-512 FP16 fixtures under ASan; the same fixtures passed under GCC 14.4. This rule is for the instrumented host compiler, not for the normal build or GCC differential references.

Sprint 545 runs the standalone SCCP nonlocal-goto source at `-O2` through an instrumented host JIT harness in `make asan`. The same source stays in the standalone optimizer and type-tag checks; no sanitizer skip or flag changes.

Sprint 919 frees the compiler-owned wide-literal intern table with its compiler instance. `wide_literal_intern_teardown` exercises the original lifetime under host LeakSanitizer; the nine stock runtime archive recipes also compile the affected `zero_rt/complex/complex.c` source.

Sprint 919 keeps the packed and scalar FP16 checks under host ASan by avoiding GCC fake-stack misaligned 64-byte moves. The signed-zero fixture checks host-independent `fmin` cases on GCC and keeps mixed-zero runtime parity with the selected libm on ZeroCC. The ASan C11 thread fixture includes the host libc header; the static-musl build keeps the repository header. No sanitizer flags or exclusions changed.

Sprint 921 runs the unchanged `long_double_ext80_nested.c` regression in the instrumented ZeroCC JIT under `make asan`: the captured callback still receives the spilled integer, ext80 aggregate and complex ext80 arguments without a host GCC stack trampoline. Native and standalone optimizer paths stay unchanged.

The LICM store-hoist and loop-idiom widening JIT fixtures (Sprint 544) use local result checks so their payloads do not depend on resolving `abort` or `memcmp` from the host libc in the dynamic sanitizer build. The loops and expected results are unchanged.

```bash
# Run all 186 tests (13 unit, 17 semantic, 38 abi, 118 jit)
make test

# Run specific category
make test-abi
make test-jit
make test-semantic
make test-unit

# ASan+UBSan build of the semantic harnesses (LeakSanitizer-clean;
# the harnesses tear down via zero_cc_compiler_free, see types/symbols.h)
make asan-semantic   # 17/17 as of Sprint 100

# The full suite under ASan+UBSan+LeakSanitizer.  Green (180/180) as of
# Sprint 122, which closed the last leak classes the instrumented driver
# exposed: instance-teardown frees (temp_type_tags / fn_hash / tls section /
# driver include-dirs + preprocessor defines), pool-resident fn_params
# arrays (type-pool-owned, freed at end-of-compile), the struct/union
# member-array ownership registry (recorded per-compile by
# zero_cc_free_all_struct_arrays, released once in zero_cc_compiler_free -
# the structs/typedefs tables persist across compiles, so per-compile frees
# were wrong in both directions: dangle across compiles, or leak an array
# retired by a redefinition overwrite), and the LICM per-loop work tables
# (opt_loop.c loop_analysis_free).  Every in-process compile is destroyed
# via zero_cc_compiler_free, so this gate also catches new per-compile leaks.
make asan
```

### Emitter diff gate (`make test-emitter-diff`) links the text side statically (Sprint 298)

`tools/verify/emitter_diff.py` links the `-S` (text emitter) binary with `gcc -no-pie -static`: the CI-pinned Bootlin toolchain's libm tags some symbols (e.g. `sqrtf`) at its own glibc version (2.43), which the runner's older system glibc cannot satisfy - dynamically linked text binaries died at startup (rc=1, empty output) on exactly the AVX-512/libm tests while the JIT side passed, a toolchain/glibc mismatch, not an emitter divergence. The same mismatch hits zerocc's AOT link, which shells out to `gcc` (Bootlin via the PATH shim): the CI opt-sweep step therefore puts a `gcc -> /usr/bin/gcc` shim first in PATH so AOT binaries and the gcc reference link against the runner's glibc (Sprint 299).

### Cross emitter diff gate (`make test-emitter-diff-cross`, Sprint 562)

`emitter_diff.py --isa aarch64 aarch32 riscv64 riscv32 --jobs 4` diffs the raw MC emitter against the `-S` text twin on every `test/isa_qemu/*.c` at -O0..-O3 (65 files x 4 ISAs x 4 levels = 1,040 tasks; ~2 min at --jobs 4 on the slow shared VM, wired per-PR into the CI cross job, no nightly shard). Text side: `-S` assembled by the cross gcc, then linked by zerocc's own linker against the same zero_rt as the raw side, so only the emitter differs and no cross libc is needed (riscv32 included); both sides run under qemu-*-static. Skips print individually and count by reason: header `isa-skip:` opt-outs, plus explicit known-text-gap entries in the tool (nested-function bodies not emitted by the text twin; aarch32 VFP float-backfill placement and `_Complex` va_arg marshalling in the text call emitter). First run found 158 divergences, all text-twin bugs, fixed in-sprint: FP call arguments moved sequentially (clobbering sources already in argument registers) on aarch64/riscv/aarch32 — now stack parallel moves like the int side, with stack FP args stored before register destinations and spilled stack FP args copied from their spill slots; aarch32 `fcmpd` missing `vmrs apsr_nzcv, fpscr`; riscv32 double parameters saved with `fsw`; aarch64 signed narrow extend in W-form (zeroed bits 63:32); aarch32 width-4 extend emitting no instruction; aarch32 setjmp/label-address/indirect-jump/nonlocal-goto falling through to x86 `leaq`/`jmp`; aarch32 VFP spill loads past the +/-1020 offset range. After fixes: 1,000 same, 0 differ, 40 skipped (24 known-text-gap, 16 isa-skip).

Before either cross differential sweep, the configured GNU driver builds `tools/verify/qemu_smoke.S` with `-nostdlib`. Each selected QEMU and CPU environment must execute that guest, print the exact marker, and exit zero. A failure is a harness error before any corpus comparison or baseline update. Ordinary guest exit codes still participate in the original differential comparison. Native x86 JIT versus text does not use the QEMU preflight.

### Profile-Guided Optimization battery (`make test-pgo`, Sprint 244)

`tools/verify/pgo_tests.py` verifies ZeroCC's Profile-Guided Optimization (`-fprofile-generate` / `-fprofile-use`):
- Instrumentation emission and profile file recording in both in-memory JIT (`--run`) and AOT (`-o`) modes.
- Profile loading and guided optimizations across `-O0..-O3`.
- Hot function inlining budget scaling (up to 250 AST nodes) and cold function inlining suppression.
- Loop unrolling trip cap expansion for hot loop headers.
- Branch execution frequency tracking and branch simplification.
- Multi-translation unit profile accumulation and consumption.
- Runtime profile output path customization via `-fprofile-generate=<path>` and `ZERO_CC_PROFILE_FILE`.

```bash
make test-pgo
python3 tools/verify/pgo_tests.py
```

### Windows PE/COFF Native Output battery (`make test-pe`, Sprint 246, Sprint 249)

`tools/verify/pe_tests.py` verifies ZeroCC's cross-platform Windows PE/COFF binary output:
- Standalone PE32+ console executables (`.exe`) with DOS "MZ" header, DOS stub, PE signature ("PE\0\0"), COFF file header (`IMAGE_FILE_MACHINE_AMD64`), and 64-bit optional header (`IMAGE_SUBSYSTEM_WINDOWS_CUI`, default image base `0x140000000`).
- Windows PE32+ dynamic link libraries (`.dll`, `-shared`): `IMAGE_FILE_DLL` (0x2000), `.edata` export table with Export Directory Table (`IMAGE_DIRECTORY_ENTRY_EXPORT`), Export Address Table (EAT), Export Name Pointer Table (ENT, ASCII-sorted), and Export Ordinal Table (EOT).
- Windows GUI subsystem (`-mwindows`): Optional Header subsystem `IMAGE_SUBSYSTEM_WINDOWS_GUI` (2) and `WinMain` entry point resolution.
- Multi-DLL import routing in `.idata`: `KERNEL32.dll` (`ExitProcess`), `msvcrt.dll` (standard C library functions: `puts`, `malloc`, `free`, `printf`, etc.), and IAT indirect jump thunks (`jmp *[rip + disp]`) emitted in `.text`.
- Section table layout: `.text`, `.rdata`, `.data`, `.idata`, `.edata` with page alignment (4 KB) and file sector alignment (512 B).
- Relocatable COFF object files (`.obj`) with section headers, symbol table, and relocation records.
- Cross-checking via host binutils `objdump` (`pei-x86-64` and `pe-x86-64`).
- CLI driver options (`--pe`, `-mpe`, `-shared`, `-mwindows`, `-mconsole`, `--target=x86_64-w64-mingw32`, `--target=pe-x86-64`, `-o *.exe`, `-o *.dll`, `-c -o *.obj`).
- Optimization sweep across `-O0..-O3`.

```bash
make test-pe
python3 tools/verify/pe_tests.py
```

### macOS Mach-O 64-bit Native Output battery (`make test-macho`, Sprint 251)

`tools/verify/macho_tests.py` verifies ZeroCC's cross-platform macOS Mach-O 64-bit binary output for Darwin:
- Standalone 64-bit executables (`MH_EXECUTE`) with `MH_MAGIC_64` (0xfeedfacf), `__PAGEZERO` segment (4GB null guard page), `__TEXT` (`__text`, `__cstring`), `__DATA` (`__data`, `__bss`), and `__LINKEDIT` segments.
- Dynamic libraries (`MH_DYLIB` / `.dylib`, `-shared`) with `LC_ID_DYLIB`, export tables, and dynamic link commands.
- Relocatable object files (`MH_OBJECT` / `.o`, `-c`) with sections and symbol table.
- Darwin dynamic loader load commands: `LC_LOAD_DYLINKER` (`/usr/lib/dyld`), `LC_LOAD_DYLIB` (`/usr/lib/libSystem.B.dylib`), and `LC_MAIN` entry point offset.
- Symbol tables: `LC_SYMTAB` and `LC_DYSYMTAB` emitting `ZeroCCNlist64` (`struct nlist_64`) symbols decorated with standard Darwin leading underscores (`_main`, global symbols).
- Target architectures: x86-64 (`CPU_TYPE_X86_64`) and Apple Silicon ARM64 (`CPU_TYPE_ARM64`).
- Multi-TU object merging into unified Mach-O binaries.
- Host Linux `file` utility parsing and classification (`Mach-O 64-bit executable`, `Mach-O 64-bit object`, `Mach-O 64-bit dynamically linked shared library`).
- CLI driver options: `--macho`, `-mmacho`, `--target=x86_64-apple-darwin`, `--target=aarch64-apple-darwin`, and `.dylib` auto-detection.
- Optimization sweep across `-O0..-O3`.

```bash
make test-macho
python3 tools/verify/macho_tests.py
```

### Link-Time Optimization battery (`make test-lto`, Sprint 243)

`tools/verify/lto_tests.py` verifies ZeroCC's cross-translation-unit Link-Time Optimization (`-flto`):
- Direct multi-TU AOT compilation across `-O0..-O3`.
- Direct multi-TU in-memory JIT execution (`--run -O0..-O3`).
  In native non-LTO `--run -v`, stderr shows per-input compile and merge
  boundaries and the start/end of execution (including JIT preparation).
  Existing `type-tag check:` warnings retain their counters and name the
  translation unit and function where known; they do not locate a later exit.

**Offline SQLite JIT evidence (Sprint 726).** The companion validator reads
only existing artifacts. Supply a JSON array with exactly one object for
`sqlite --version [jit]`: `case`, `capture_kind` (`observed` or `simulated`),
`compiler_revision` (full Git SHA), `exit_status`, `stdout`, and `stderr`.
Supply the expected revision and a separately trusted SQLite version-output
file. The JSON result records one named row and the last completed phase.

```sh
python3 tools/verify/sqlite_jit_evidence.py --records RECORDS.json \
    --oracle TRUSTED_VERSION.txt --revision EXPECTED_FULL_COMMIT
python3 -m unittest tools.verify.test_sqlite_jit_evidence
```

Missing, duplicate, malformed, incomplete, mismatched, or simulated records
exit 1. The validator checks consistency, not who collected an artifact or
which binary was actually installed. It does not launch a subprocess and is
not wired into or a replacement for the project gate. A passing unit test
or a valid trace from another program is not a SQLite JIT pass.
- Separate object compilation (`-flto -c`) with Fat-LTO embedded `.zc.lto` ELF sections, linked via `-flto`.
- Static archive (`.a`) Fat-LTO member resolution and whole-program cross-TU analysis.
- Cross-TU dead-code elimination (verified by checking dropped unreferenced static/global symbols via `nm`).
- Cross-TU constant propagation and function inlining across TUs.
- Mixed LTO (`.zc.lto`) and non-LTO object linking.
- Static symbol name-mangling and isolation between translation units.
- Struct by-value passing and struct return ABI preservation across LTO boundaries.

```bash
make test-lto
python3 tools/verify/lto_tests.py
```

### Optimizer regression sweep (`make test-opt`)

The normal suite compiles the `test/abi`/`test/semantic`/`test/unit` binaries with the host `gcc`, so it **never** exercises zerocc's optimization pipeline. `make test-opt` closes that gap with `tools/verify/opt_sweep.py`: it compiles and runs every standalone test at `-O0/-O1/-O2/-O3` **using `./build/bin/zerocc` itself**, in **both JIT (`--run`) and AOT (`-o`)** modes, and compares each level's `(exit code, stdout)` against the `-O0` baseline. It also (informationally) diffs against `gcc -O2` when the host compiler can build the test. **Baseline probe (Sprint 134):** a non-zero baseline rc with a *building* gcc reference triggers an explicit zerocc compile probe — `zerocc --run` on an uncompilable source exits rc=1 like any process, so pre-Sprint 134 a persistent compile failure was adopted as the stable baseline and the test reported `[OK]` (how the stale `test/jit/c23_features.c` hid for ~50 sprints). Intentional non-zero program exits (successful compile) remain legitimate. **Sweep integrity (Sprint 138):** two further hollow-baseline sources were found while verifying the c-torture strictness burn-down. (1) The sweep's zerocc and gcc compile commands did not pass `-Iinclude -Isrc`, so the 58 **embedding tests** (those including `zero_cc.h` to drive the compiler API) *failed to compile* — their "baseline" was a masqueraded compile failure and every `-O` level "matched" it without running anything; the sweep now passes the include paths. (2) The embedding tests still cannot link standalone (they call zerocc internals like `arena_alloc` that only the zerocc library/process provides), so the sweep now **explicitly skips them** with a documented reason — their real coverage is `make test` (host-gcc build linked against the zerocc library). Post-fix sweep state: the ~93 standalone tests are swept in all applicable modes with **zero** "AOT baseline unavailable" / "gcc reference unavailable" skips. (The same investigation completed the virtual `<elf.h>` — it lacked `EM_RISCV`, `EM_386`, `STB_LOCAL`, `STB_WEAK`, `SHN_UNDEF`, which the embedder headers in `zero_cc.h` use.)

```bash
# Full optimizer sweep (the definitive gate for any optimizer/pass change)
make test-opt

# Targeted runs
python3 tools/verify/opt_sweep.py --only break_continue
python3 tools/verify/opt_sweep.py --jit-only
python3 tools/verify/opt_sweep.py --aot-only --no-gcc
python3 tools/verify/opt_sweep.py --timeout 20 --json > /tmp/sweep.json
```

Any change to an optimization pass, LICM, mem2reg, DCE, CSE/GVN, copy propagation, or register allocation **must** pass `make test-opt`. A `-O1`-only pass is not sufficient: later passes at `-O2`/`-O3` transform `-O1` output into code none of the earlier passes saw. Tests that are timing- or nondeterminism-sensitive are flagged `NONDET`/`skipped` rather than hard-failed.

### zero_san regression sweep (`make test-san`)

`make test` builds test binaries with the host `gcc` and `make test-opt` runs without the sanitizer flag, so neither exercises `-fsanitize=undefined` at all. `make test-san` (`tools/verify/san_sweep.py`, `test/san/`) is the flag-ON soundness gate for the zero_san v1 signed-overflow check (see [zero_san roadmap](./sanitizer-roadmap.md) and [Two-Pass IR & Register Allocation](./ir-and-regalloc.md), `OP_OVF_TRAP`):

- `san_ok_*.c` — valid C that must **never** false-trap: run with `-fsanitize=undefined` at `-O0..-O3` in both JIT (`--run`) and AOT (`-o`), expecting exit 0 — and also run **without** the flag to prove the instrumentation is behavior-preserving on defined code. Covers mixed-width usual arithmetic conversions (`int + long` must not check at 32-bit), unsigned wrap, 64-bit values beyond the 16-bit range, register-pressure/spill cases, loops, and CSE-shaped duplicate adds.
- `san_trap_*.c` — a real signed overflow that must **SIGILL (rc 132)** at every `-O` level in both modes — guards the pass interaction (a hoisted/dropped/orphaned check would let the program exit 0 instead).
- Cross-ISA smoke: `san_ok_cross_smoke.c` compiled with the flag for aarch64/riscv64/riscv32 (raw-AOT default object path) and run under `qemu-*-static` (skipped, not failed, when qemu is missing) — guards the invariant that x86 check bytes never leak into other ISAs' binaries.

```bash
make test-san
python3 tools/verify/san_sweep.py --no-cross --json > /tmp/san.json
```

Any change to `OP_OVF_TRAP` lowering/emission, the width-extension post-passes, or the extend emitters **must** pass `make test-san` in addition to the usual gates (the c-torture gate and `make test-opt` run without the flag, so a flag-only miscompile is invisible to them).

### Preprocessor differential gate (`make test-preproc`, Sprint 176)

`tools/verify/preproc_diff.py` differential-tests zerocc's preprocessor against the reference `gcc -E` (pinned `-std=gnu11`) over `test/preproc/*.c` (18 cases: stringify/paste order per C11 6.10.3.1p2, `##` token fusion, the GNU `x, ##__VA_ARGS__` comma drop, phase-2 splices in bodies/param-lists/code, conditional groups, predefined macros, `#pragma GCC assembly`, object-macro edges, string literals in expansions). Output is normalized on **both** sides (gcc line markers dropped, blank lines dropped, inter-token whitespace collapsed outside string/char literals, `__FILE__` path canonicalized) and diffed line-by-line, ratcheted against `test/preproc/baseline.json`.

Gate semantics: gcc-fail / zerocc-succeed cases FAIL (the corpus must stay clean under gcc — e.g. `#if sizeof(int)` is a C99 conformance *gcc does not implement*, kept out of the corpus); zerocc-fail / gcc-succeed cases are `known-diff` ratchet (the gap list must not grow, and ratcheted cases must eventually flip to match). **Any preprocessor change must pass this gate** plus the c-torture gate (whose `#ifdef`-heavy and macro-heavy execute tests catch `-E`-independent fallout).

```bash
make test-preproc
python3 tools/verify/preproc_diff.py --update-baseline   # after an intentional improvement
```

Sprint 176 also fixed the preprocessor bugs the gate first exposed: hash-used parameters are now substituted **without** pre-expansion (C11 6.10.3.1p2: `#define X 42` + `STR(X)` gave `"42"`, now `"X"` like gcc); a space is inserted before pasted operands that would fuse into a pp-number (C11 6.4.2); the spliced code newline is preserved and counted (gcc parity in `__LINE__` and `-E` layout); `#define` parameter lists accept splices; and `-E` (`preproc_only`) keeps handled-pragma lines like gcc while compile mode consumes them.

### Differential fuzzing gate (`make test-fuzz`, Sprint 177)

Sprint 605: the generated program explicitly zeros each VLA element before random initializer expressions can read the VLA, matching the Python model. The regression for seed 20261216107 runs with `python3 -m unittest tools.fuzz.test_fuzz_diff`.

`tools/fuzz/fuzz_diff.py` generates random **self-checking** C programs from a seeded AST scoped to ZeroCC's supported feature set (integers incl. `__int128`, structs with by-value/pointer use, VLAs, pointers, if/for/switch, recursion, K&R definitions, `sizeof`, designated initializers, struct compound literals) and differential-executes them against the reference gcc (`FUZZ_GCC` override, else gcc-15/14/gcc, `-std=gnu11 -O2`) while zerocc runs at `-O0` AOT + `-O0` JIT (default 120 seeds; `--seeds`/`--levels`/`--base-seed` to widen). C text and the Python model are **two projections of the same AST** (arbitrary-precision ints + explicit width masking per C usual-arithmetic-conversions, LP64), so each program embeds compile-time self-checks (`if (v != EXPT) { printf(...); return 1; }`) computed by the model — a pass is exact `(rc, stdout)` equality, not approximate.

The model doubles as a defined-behavior validator: div-by-zero, out-of-range shifts, signed overflow, and out-of-bounds index all raise and the case is *discarded* (deterministic per seed; >30% discards = generator bounds bug, exit 2). Generated C that gcc rejects is a **generator defect** (exit 2), never a green. Gate semantics ratchet like the other gates: `test/fuzz/baseline.json` records pass/diff per case (case = base_seed + index); a new failure or a changed ratcheted failure FAILs the gate, a ratcheted failure that now passes is an improvement; failing seeds' sources persist as `test/fuzz/seed_<seed>.c`. **Run after lowering/ABI/128-bit codegen changes** (the gate found two bugs in its first sweep, both fixed in Sprint 177): (1) a segfault in `lower_stmt_decl` — `strcmp` on `s.str` pointers borrowed from the realloc-able `c->locals` table (compound-literal decls with a parenthesized initializer, `test/jit/int128_unsigned_widen.c` sibling `test/fuzz/seed_20261121.c`); (2) 64-bit **unsigned** values sign-extended into **signed** `__int128` stores/returns/casts (the extension kind followed the *target's* signedness, not the source's, C 6.3.1.3 — `test/jit/int128_unsigned_widen.c`).

### AVX-512 intrinsic fuzzer (`make test-fuzz-avx512`, Sprint 343)

`tools/fuzz/avx512_fuzz.py` generates seeded programs that chain 25-50 AVX-512 integer intrinsics (add/sub/min/max/abs/blend/shift/logic/permute/popcnt/lzcnt/compress/expand, mask and maskz forms) over 14 vector registers, dumps the vectors, and compares zerocc output with native gcc. `FUZZ_FROM`/`FUZZ_TO`/`FUZZ_LEVEL` pick seeds (default 1-40) and the zerocc level (default -O2). It needs a host with AVX-512 F/BW/DQ/CD/VL/VBMI/VBMI2/VPOPCNTDQ/BITALG and skips with exit 0 otherwise. Each seed is deterministic; failing sources are kept in `build/fuzz-avx512/seed_N.c`. It is not part of `make test`. First runs: 215+ programs at -O0 to -O3, one real bug at -O3 (Sprint 342, narrow conditional-select vectorization).

Sprint 661 adds an IFMA-only fixture to the AVX-512 gate. It compiles with IFMA enabled and `vpmadd52luq` is mandatory even on encoding-only runners; only real IFMA-capable hosts execute that fixture. The separately configured SDE profiles do not opt into the new fixture.

### AVX-512 execution under Intel SDE (`make test-avx512-sde`, Sprint 344)

`tools/verify/avx512_sde.py` builds every `test/jit/avx512_*.c` with zerocc using real `-mavx512*` flags (so the EVEX emitters run, not the C fallback) and runs it inside Intel SDE with a CPU model, diffing stdout and rc against the same source built by gcc and run under the same model. SDE enforces the model's feature set, so an instruction outside it faults even on a bigger host. Profiles: `icl` (`-icl`), `spr` (`-spr`, adds BF16 and FP16) and `zen4`. SDE has no AMD model, so `zen4` runs the Ice Lake model and skips tests that mention `avx512bf16` or `avx512fp16` (Zen 4 = Ice Lake features + BF16, no FP16). SDE is found via `--sde`, `$SDE`, `$SDE_HOME`, `~/.cache/sde` or `build/sde`; the script skips with exit 0 when it is absent (`--require` makes that an error). SDE is free, runs rootless, and needs `kernel.yama.ptrace_scope=0` on Yama hosts. Since Sprint 733, the hosted SDE run is a separate job in [Nightly heavy tier](../../.github/workflows/nightly.yml), scheduled at 07:17 UTC and available through **Run workflow**. Check **Run Intel SDE only** to run it without the torture and fuzz jobs. The same three profiles run at -O2 with `--require`; an SDE setup or execution failure marks the job red, but SDE is not a required push/PR check. The separate `make test-avx512` codegen gate and its conditional hardware execution still run on pushes and PRs. First results: -O0 to -O3, icl and spr, 0 diffs (icl runs 18 tests and skips 10 that need BF16/FP16; spr runs all 28).

### Compile-performance budget gate (`make test-perf`, Sprint 178)

`tools/verify/perf_budget.py` ratchets **compile-time budgets** over a fixed corpus of increasing size so a compile-speed regression is a gate failure, not a silent slowdown. The corpus (all in-repo, no new vendored code): the four `test/bench/` workloads (`arith_heavy`, `call_heavy`, `loop_heavy`, `memory_heavy`), `synth_large.c` (the per-pass baseline workload from `docs/okf/perf-measurements.md`), `test/jit/temp_renumber_churn.c` (131k temp-ids — the parser/lowering stress), `test/projects/cjson/cJSON.c`, `test/projects/zlib/deflate.c`, the 255k-line `test/projects/sqlite/sqlite3.c`, and a pinned 20-file c-torture sample (`execute/*.c`, first 20 sorted) that directly guards the c-torture sweep's per-test fixed cost.

Per case and `-O` level (default `-O0` + `-O2`; `--levels` to widen) it measures:
- **Wall time** (whole `-S` compile: parse → lower → optimize → asm emit, no assembler/linker). Tolerance **50%** — the `perf-measurements.md` methodology notes host wall times swing ±50% under variable load, so a tighter floor would flap.
- **Per-pass optimizer time** via the existing `--profile-opts` flag (in-process `CLOCK_MONOTONIC`, unaffected by page-cache/linker variance) for `-O>=1`. Tolerance **max(40% relative, 3 ms absolute)**: per-pass times on the large single-function workloads (churn, sqlite3) jitter ±20% run-to-run even in-process (measured: GVN on churn spans 6.5–10.6 ms across 12 runs), so the floor must absorb median-of-N sampling noise while still catching a 2× pass regression. A *new* pass not in the baseline FAILs (must be ratcheted); a baseline pass absent from the run is treated as 0 (removed pass = improvement).

Each value is the **median of 5 runs** (7 for churn/sqlite3, the noisiest; `--runs` to override), after one discarded warm run. Ratcheted against `test/perf/baseline.json`: a case/level missing from the baseline FAILs; a measured value above budget × (1+tolerance) FAILs; improvements are reported informationally (re-record with `--update-baseline` to pull the budget down). This is the continuation of the `perf-measurements.md` per-pass cost baseline (mem2reg/GVN fixed in Sprints 36/38; LICM is the current dominant pass) and protects both user compile times and gate wall time (the c-torture sweep is the largest consumer). **Run after any change to parser, lowering, an optimization pass, or the backend emitters.**

```
make test-perf                      # CI sweep (median of 5-7 runs per case)
python3 tools/verify/perf_budget.py --only sqlite3 --runs 7
python3 tools/verify/perf_budget.py --levels 0 2 3 --verbose
python3 tools/verify/perf_budget.py --update-baseline   # re-record after an intentional perf change
```

## 3. Verifying Individual C Files with ZeroCC Directly

Note that `build/test/abi/*` binaries built by `make all` are compiled by the host `$(CC)` (`gcc`), whereas `test/jit/*` and `tools/verify/sret_verifier.py` invoke `./build/bin/zerocc`. **Always test new ABI features directly with `./build/bin/zerocc` in both AOT and JIT modes**:

```bash
# 1. AOT Executable mode (-o)
./build/bin/zerocc test/abi/struct_return_funcptr.c -o /tmp/test_bin && /tmp/test_bin

# 2. JIT Execution mode (--run)
./build/bin/zerocc --run test/abi/struct_return_funcptr.c

# 3. Inspect generated assembly (-S) or IR (-dump-ir)
./build/bin/zerocc -S test/abi/struct_return_funcptr.c -o /tmp/test.s
```

## 4. Automated C99/C11, ABI & OKF Verification Tools (`tools/`)

`make audit-self-host` checks the stage-1 library objects' source files and
`src/main.c` without linking. Backend `.c` files included by those sources
are compiled through their parent units, not as independent sources.
The full bootstrap builder additionally compiles host runtime support and
links the resulting objects. The builder and fixed-point verifier share
the source inventory. Stage objects keep their repository-relative paths,
so `semantic/expr.c` and `lowering/expr.c` produce distinct objects.

Active verification suites live at the top level of `tools/` (historical one-off debugging scripts are archived in `tools/archive/`):

```bash
# Optimizer regression sweep: -O0..-O3 x {JIT, AOT} via zerocc itself (126 tests)
make test-opt

# zero_san (-fsanitize=undefined) flag-ON soundness sweep: test/san san_ok_*/san_trap_*
# at -O0..-O3 x {JIT, AOT} + cross-ISA qemu smoke (see the test-san section above)
make test-san

# Type-tag verifier (Sprint 118 Slice 1 + 119 Slice 2 + 120 Slice 3): cross-checks frontend
# semantic type tags against lowered IR side-channel width marks, OP_OVF_TRAP invariants,
# FP/128-bit ops, extend ops, COND_SET, and unsigned division; reports the I9 unmarked-
# narrow-op population (OVF-deferred / pre-canonicalized / load-store-discipline) and checks
# I10 (complex/vector address-form temps are never the dest of a scalar FP/128 value op -
# the Sprint 115l esz / 113 vector-lane bug class) across 160 corpus files at -O0/2/3
python3 tools/verify/type_tag_verifier.py --verify-all

# Verify the CFG layer (-dump-cfg) against an independent Python recomputation
# of blocks/loops from -dump-ir: tiling, jump targets, pred/succ consistency,
# reachability, C-vs-Python loop-set equality, and Sprint 149 dominator /
# post-dominator dataflow (checks 6/7: idom and post_idom cross-checked vs
# Python round-robin set dataflow). Skips non-standalone tests.
python3 tools/verify/cfg_verifier.py --verify-all

# Dump a function's CFG (stable plain text: blocks, succ/pred, loop headers)
./build/bin/zerocc -dump-cfg -O0 test/cfg/nested_loops.c -o /tmp/x

# Run C11 feature & concurrency verification suite (11/11 tests: _Alignas, _Alignof, anonymous structs/unions, _Generic, _Static_assert, atomics, <threads.h>)
python3 tools/c11/test_c11.py --verbose

# Run C23 differential conformance gate (Sprint 134): feature-tagged C23 cases
# (std_version, true/false, constexpr, nullptr, designator sizing, #warning,
# c23_misc) compiled & run under zerocc at -O0..-O3 in JIT + AOT, diffed
# against a reference gcc (C23_GCC override, else gcc-15/14/gcc) with the
# matching -std flag; negative cases check accept/reject agreement.
# Wired as `make test-c23`.
python3 tools/c23/test_c23.py --all

# Run the preprocessor (-E) conformance gate (Sprint 176): test/preproc/*.c
# corpus (stringify/paste order, ## token fusion, ##__VA_ARGS__ comma drop,
# phase-2 splices, conditional groups, predefined macros, ASMNAME,
# pp-numbers) preprocessed by zerocc -E and by gcc -E (PREPROC_GCC override,
# else gcc-15/14/gcc, pinned -std=gnu11), output normalized (line markers,
# blank lines, inter-token whitespace, __FILE__ paths) and diffed
# line-by-line, ratcheted against test/preproc/baseline.json.
# Wired as `make test-preproc`.
python3 tools/verify/preproc_diff.py

# Run the differential fuzzing gate (Sprint 177): seeded random-C generator
# scoped to the supported feature set; self-checking programs (Python model
# of the same AST, UB-free by construction) differential-executed against
# the reference gcc (FUZZ_GCC override, else gcc-15/14/gcc, -std=gnu11 -O2)
# at -O0 AOT + -O0 JIT; failing seeds ratchet into test/fuzz/baseline.json
# (source persisted as test/fuzz/seed_<seed>.c).
# Wired as `make test-fuzz`.
python3 tools/fuzz/fuzz_diff.py

# Run the inline-assembly Phase 1 differential gate (Sprint 135): every
# test/asm/*.c compiled under zerocc at -O0..-O3 on the AOT TEXT path (-S),
# assembled + linked with the host gcc, run, and diffed (rc + stdout)
# against a host-`gcc -O2` reference. Guards the OP_ASM lowering, the
# IRAsmArgs side table (incl. the arena-rebuild/DCE-remap invariant), the
# no_spill LRA, clobber spill/forbidden-mask, and template interpolation.
# Wired as `make test-asm`.
python3 tools/verify/asm_diff.py

# Run C99 VLA & multi-dimensional matrix VLA verification suite
python3 tools/vla/test_vla.py

# Verify System V AMD64 sret (>16B struct return) callee & caller assembly patterns (6/6 checks)
python3 tools/verify/sret_verifier.py --verify-all

# Verify prologue/epilogue emission: selective CSR omission, fallthrough jump
# elimination, Red Zone, frameless leaves, and omit-frame-pointer shapes
# (balanced SP adjustments, SP-based CSR symmetry) on all **5 target ISAs**
python3 tools/verify/prologue_epilogue_verifier.py

# Own-linker (T2) differential battery: link zerocc objects + .a archives with
# --zerocc-link into a static ET_EXEC, run it, and compare against a
# gcc -no-pie link of the same objects (57/57).
# The target builds zero_rt.a for stack-protector runtime symbols.
# The own linker also supports the x86-64 far-rel32 detour-thunk pool and a
# static-PIE (ET_DYN, self-relocating _start) link via --zerocc-link-pie;
# both are pinned by the driver tests test/linker/far_thunk.c and
# test/linker/pie_test.c (built/run by the normal suite, see own-linker.md).
make test-linker

# Embedded Baremetal CPU gate: verifies linker script (-T) parsing, LMA/VMA
# separation, boundary symbols (_sidata, _sdata, _edata, _sbss, _ebss, _stack_top),
# freestanding environment (__STDC_HOSTED__=0, __BAREMETAL__=1), and capacity
# overflow reporting across all target ISAs (x86-64, aarch64, aarch32, riscv32, riscv64).
make test-baremetal

# C style/convention checker (ruff-style; codifies docs/coding_style.md):
# include conventions, tab-free indentation, EOF newline, header guards,
# <module>_<action> public-function prefix. Errors gate, warnings report.
# --fix repairs trailing whitespace + missing EOF newline in place.
python3 tools/verify/style_check.py

# Diagnostics battery: differential-tests zerocc's compiler diagnostics
# against gcc on the broken-program corpus in test/diag/*.c. Classifies each
# diagnostic into an error category and ratchets test/diag/baseline.json
# (regression = lost category, dropped error count, or a previously-rejected
# file compiling silently). Run after parser/semantic/diagnostic changes;
# --update-baseline re-records after an intentional improvement.
python3 tools/verify/diag_battery.py

# Cross-verify sret (>16B struct return) execution across x86-64, AArch64, and RISC-V under QEMU
python3 tools/verify/sret_verifier.py --target-all
# NOTE (Sprint 41): all three targets PASS. The aarch64 `-S` emitter used to emit
# `sxtw xD, xD` / `uxtw xD, xD` (the source must be a W register: `sxtw xD, wS`);
# aarch64_asm.c `aarch64_emit_extend_asm` now emits `x<dst>, w<src>` for the
# width-4 (sxtw/uxtw) case.
# Cross-target output defaults to direct RAW binary object emission via
# elf_writer (ELF64/ELF32), with ZC_TEXT_AOT=1 available as a text escape hatch.
# Coverage for recent revisions is recorded below; this command runs the raw five-ISA gate.

# Differential-test EVERY target ISA's RAW binary emitter under QEMU (make target below).
make test-isa-qemu
# Strict runner: subtract only fixture-header isa-skip opt-outs from its
# expected count. Every eligible comparison must pass (Sprint 542).
python3 tools/verify/isa_qemu_diff.py --strict
python3 -m unittest discover -s test/verify  # runner-only regression tests

# Cross-ISA __int128 gate: test/jit/int128_*.c x {x86-64, aarch64, riscv64} x
# -O0..-O3 x {raw AOT, -S + cross-as} under QEMU, diffed vs gcc-15 -static -O2.
make test-isa128

# Self-hosting compilation audit (Sprint 184): compiles the stage-1 translation units in src/ with zerocc -c
make audit-self-host
python3 tools/verify/self_host_audit.py

# Self-hosting Stage 2 (Sprint 184): builds zerocc-stage1 using zerocc -c and verifies against gates
make stage1
make test-stage1

# Self-hosting Stage 3 (Sprint 184): builds zerocc-stage2 using zerocc-stage1 -c and verifies fixed point
make stage2
make test-stage2
make test-self-host
python3 tools/verify/self_host_cycle.py

# Own-linker self-hosting (Sprint 184 Stage 4): builds stage1/stage2 linked with ZeroCC own-linker
make stage1-ownlink
make test-stage1-ownlink
make stage2-ownlink
make test-stage2-ownlink
make test-self-host-ownlink
python3 tools/verify/self_host_cycle.py --own-linker

### Cross-ISA Raw-Binary-Emitter Differential Test (`make test-isa-qemu`)

Prebuilt static musl cross toolchains from https://musl.cc (`{x86_64,aarch64,riscv64,riscv32}-linux-musl-cross`, `armv7l-linux-musleabihf-cross`) work rootless: unpack under `~/musl` and make `musl-gcc-<arch>` wrapper scripts exec their `*-gcc`. The runner sets `QEMU_CPU=rv64,v=true,vlen=128` for riscv64 (zerocc emits RVV; the default qemu rv64 CPU has no V). Sprint 353.

`tools/verify/isa_qemu_diff.py` is the differential harness that was missing for the
**raw** binary emitters (the `-o`/`-c` AOT paths route aarch64/riscv through the
*text* emitter, so only x86-64's raw path was ever exercised). For each test in
`test/isa_qemu/` and each ISA it: builds a static executable via zerocc's **raw
binary path** (`ZC_RAW_AOT=1` forces raw for cross-targets; x86-64 is raw by
default), builds a reference with a **static-musl** cross toolchain
(`musl-gcc-<arch>`, from `tools/toolchain/setup_musl_cross.sh`), runs **both** under the
matching `qemu-*-static`, and diffs stdout + exit code.

**Dependency (required, preflighted):** `qemu-user-static`
(`qemu-x86_64-static`, `qemu-aarch64-static`, `qemu-arm-static`, `qemu-riscv64-static`,
`qemu-riscv32-static`) **and** a per-ISA static-musl reference wrapper
(`musl-gcc-<arch>`) installed by `tools/toolchain/setup_musl_cross.sh` (which builds static
musl with the system cross gcc — `aarch64-linux-gnu-gcc`, `arm-linux-gnueabihf-gcc`,
`riscv64-linux-gnu-gcc`, host **`gcc-15`** for x86_64 (Sprint 142 — uniform with the
c-torture/C23 gates; rebuild with `--ccbin gcc-15`) — and, for riscv32, upstream `rv32imac/ilp32/libgcc.a` from `gcc-riscv64-unknown-elf`).
(Note: GCC's RISC-V backend targets both RV32 and RV64 from a single binary via `-march=rv32gc -mabi=ilp32`; Ubuntu's `gcc-riscv64-linux-gnu` is built without multilib and lacks an RV32 `libgcc.a`, whereas `gcc-riscv64-unknown-elf` ships full RV32+RV64 multilibs whose OS-independent arithmetic/soft-fp `libgcc.a` links cleanly with Linux musl RV32 objects.)
**Strict x86-64 emulator prerequisite (Sprint 880).** The full x86-64 raw gate requires user-mode F16C support. Ubuntu 24.04's QEMU 8.2.2 and Debian's QEMU 10.0.13 both passed the full suite at `-O2` and `-O3`; QEMU 10 is not required. QEMU 6.2 reports `SIGILL` in `117_complex_float16_arith.c`, `118_scalar_float16_convert.c`, and `126_a32_competitor_interop.c` at the valid `vcvtph2ps` instruction in `zc_half_from_bits`, including with `QEMU_CPU=max`. The same binaries pass natively and under both verified QEMU versions, matching GCC. Upgrade the x86-64 emulator rather than skipping the cases. The other ISA emulator requirements are unchanged.

Since Sprint 157 the script's defaults are machine-relative: the per-arch prefix
lands in the in-tree `third_party/vendor/musl-cross/<arch>/` (rebuild in place) and
the wrapper in `$HOME/.local/bin`; the **riscv32 musl tree is committed** (4 MB, gitignored
for the other arches), but since Sprint 324 the generated `musl-gcc.specs` and
`lib/libgcc.a` are untracked (machine-local setup outputs: the specs embed the
checkout path, the shim archive is host-built), so a fresh clone needs one
`--arch riscv32` setup run before the RV32 system-link path works — the driver
validates both `lib/crt1.o` and `lib/libgcc.a` and errors actionably when either
is missing. The driver itself also
discovers the RV32 prefix for the system-linker AOT path (`--target riscv32 -o`):
`$ZC_RV32_MUSL` (a prefix dir containing `lib/`), else the in-tree
`<exe_dir>/../../third_party/vendor/musl-cross/riscv32` relative to the zerocc
binary (the zero_rt-archive discovery pattern), with a clear actionable error when
neither exists — replacing the pre-157 hardcoded absolute paths in `main.c`.
No cross `gcc-15` builds exist for aarch64/riscv64 in the Ubuntu PPA, so the cross-target references
stay on the installed cross toolchain (gcc 13.3); the corpus is C99/C11 + int128/float128, so the
cross reference version is not a constraint.

**Decision (Sprint 142)**: Bootlin provides prebuilt gcc-15.3 cross toolchains for aarch64/riscv64/riscv32 (glibc + musl), but we defer adoption until the ISA corpora grow C23 test cases. Rationale: the current corpora are C99/C11 + int128/float128 — gcc-13.3 produces correct reference values (both gates 0 mismatches); bootstrapping adds ~1 GB + setup overhead with no immediate benefit. When `test/isa_qemu/` or `test/jit/int128_*.c` gain C23 features (`nullptr`, `true`/`false`, `constexpr`, etc.), that is the trigger to switch the cross references to Bootlin gcc-15 and rebuild the musl wrappers. Documented in AGENTS.md and README prerequisites.

**Reference tracking policy**: we follow the [GCC C status page](https://gcc.gnu.org/projects/c-status.html) for C standard support. The primary reference compiler tracks the **latest stable GCC with complete support for the highest ratified C standard** (currently GCC 15 for C23). When a new C standard is ratified and GCC ships complete support in a stable release, we migrate the differential gates to that version (ratcheting the c-torture baseline). Experimental/pre-release support (e.g., GCC 16's C2y draft support) is **not** used as the primary reference; it may be added as an optional informational probe (`make test-gcc-trunk`) but never replaces the ratified baseline.
A uniform musl-static reference is used across all 5 ISAs so the differential
baseline is consistent. The harness lists exactly what is missing if absent and
prints the `setup_musl_cross.sh` command to build each reference.

**README native result ledger (Sprint 755):** the row is a local-run snapshot, not a claim about HEAD. Its [capture instructions](../results/native/README.md) require a fresh build and unfiltered TAP output at one exact commit. Both the result digest and the full source commit are recorded; the offline check redraws only the generated README span. The Sprint 614/687 claims remain pre-ledger snapshots.

**Sprint 687 snapshot (raw emitters):** the strict gate passed **529/529** cases at each of `-O2` and `-O3`, with zero mismatches, build failures or timeouts. Per level: x86-64 107, AArch64 106, AArch32 105, RV64 106, and RV32 105. Run `python3 tools/verify/isa_qemu_diff.py --strict --opt-level 2` (or `3`); add `--isa <arch>` for one target. This gate compares functional output and exit status, not performance. Native timing and guest instruction counts are recorded separately in [Performance Measurements](./perf-measurements.md#recent-generated-code-benchmarks).

### Cross-ISA __int128 Differential Gate (`make test-isa128`)

`tools/verify/isa128_diff.py` is the differential guard for the 128-bit (lo,hi) GPR128
value model and the `__float128` object model. For every `test/jit/int128_*.c` test (arith,
return-ABI, arg-ABI, fnptr-signatures, float128, type/
sizeof) and each ISA (`x86-64` native, `aarch64`, `riscv64`) it compiles at
`-O0..-O3` in **both** AOT paths — the raw-binary link and `-S` +
cross-assembler + static link (x86-64 links with **`gcc-15`**, Sprint 142) —
runs under `qemu-*-static` (x86-64 runs
native), and diffs `(stdout, exit)` against a host `gcc-15 -static -O2`
reference (the reference itself is the ground truth: a source whose expected
constants are wrong fails the gate as REF-FAIL). Every Sprint 109 128-bit
regression — the RISC-V `t5`/AArch64 `x16` large-offset scratch clobbers,
the multiword borrow `sltu`/carry ordering, all-spilled and mixed MUL128, the
AArch64 mul-before-umulh ordering, and the 128-bit call-return high-half
protection — was cross-ISA only and invisible to `make test-opt` (x86-64
only). Sprint 110's `__int128` **argument** ABI (two-unit register pairs,
caller-stack overflow, register/stack straddle), Sprint 111's 128-bit
**function-pointer signatures** + O2 inliner high-half fixes, and Sprint 112's
`__float128` type/ABI (plus the >64-call FP-arg MC-path bug the float128 test's
143-call `main` exercises) are guarded here too. Current state:
**144/144 runs pass** (6 tests x 3 ISAs x 4 levels x 2
paths).

**Dependency (required, preflighted):** `build/bin/zerocc`, host `gcc`
(reference), `qemu-aarch64-static`/`qemu-riscv64-static`, and the
cross compilers `aarch64-linux-gnu-gcc`/`riscv64-linux-gnu-gcc` (same
toolchains as `test-isa-qemu`; no musl wrappers needed). Run a subset with
`python3 tools/verify/isa128_diff.py --isa aarch64 riscv64 --levels 0 2 --paths asm`.

# Verify struct ABI classification and register usage
python3 tools/verify/struct_abi_verifier.py --test test/abi/struct_return_20byte.c

# RISC-V raw binary emitter encoding oracle (T1: spec round-trip + celebi independent oracle)
python3 tools/analysis/riscv_enc_check.py --zerocc

# RISC-V ELF relocation pairing & section symbol verifier (T2: HI20/LO12 pairs + section addends)
python3 tools/analysis/reloc_pair_check.py --zerocc

# Multi-ISA backend vtable slot auditor (T3: ZeroCCISABackend conformance vs active BE(c)-> calls)
python3 tools/analysis/vtable_check.py --diff riscv64 riscv32

# Validate the docs/okf/ Open Knowledge Format bundle (YAML frontmatter & graph links)
python3 tools/okf/okf.py lint
python3 tools/okf/okf.py index

# GCC c-torture conformance gate (3,940 vendored tests vs gcc reference,
# ratcheting test/torture/baseline.json; see c-torture-gate.md)
make test-torture
python3 tools/verify/torture_run.py --quick

# Project-differential gate (Verification & Scale #1): real-world TUs from
# test/projects/ (cJSON, zlib, the sqlite3.c amalgamation) must compile
# under zerocc at -O0/-O2, differential against host gcc acceptance
# (54 TUs at -O0/-O2/-O3 as of Sprint 124).
make test-project-diff
python3 tools/verify/project_diff.py --levels 0 2 3

# Project run + behavior-diff gate (Verification & Scale #1, phases 2/3, Sprint 250):
# builds each project's own test program with BOTH host gcc and zerocc,
# runs both on identical inputs and compares stdout/stderr and generated bytes.
# The gate expects 26 AOT cases, or 52 with --jit. Missing/duplicate results,
# setup/build failures, timeouts and nonzero exits are named failures. An
# explicit skip requires a documented case and reason; none are defined today.
make test-project-runs
python3 tools/verify/project_runs.py --jit
python3 -m unittest tools.verify.test_project_runs

# Sprint 722 landing note: the SQLite JIT cases remain required and unverified.
# A one-time landing exception does not turn an incomplete gate into a pass.

# Sprint 723: SQLite SQL inputs use only core expressions. Check the GCC
# reference and ZeroCC AOT both exit zero and reach DONE, on disk and in RAM.
python3 tools/verify/project_runs.py --projects sqlite

# Pinned QuickJS-NG 0.16.2 x86-64 O0/O2 smoke gate (Sprint 696):
# builds QuickJS-NG v0.16.2 with --bundled-sysroot at -O0 and -O2 and runs
# lre-test, api-test, function_source, qjs -e, and run-test262 -c tests.conf.
make test-quickjs-smoke
python3 tools/verify/quickjs_smoke.py --levels 0 2

# Vendored + pinned upstream BearSSL 0.6 x86-64 O0/O2/O3 smoke gate (Sprint 709):
# builds all 294 vendored BearSSL TUs + crypto/PEM/TLS harness (diffed vs GCC)
# and upstream BearSSL 0.6 testx509 + testcrypto at -O0, -O2, and -O3.
make test-bearssl-smoke
python3 tools/verify/bearssl_smoke.py --levels 0 2 3

# Pinned bzip2 1.0.8 x86-64 O0/O2/O3 smoke gate (Sprint 711):
make test-bzip2-smoke
python3 tools/verify/bzip2_smoke.py --levels 0 2 3
make test-xz-smoke
python3 tools/verify/xz_smoke.py --levels 0
make test-zstd-smoke
python3 tools/verify/zstd_smoke.py --levels 0 1
python3 tools/verify/project_runs.py
python3 tools/verify/project_runs.py --jit

# Pinned XZ Utils 5.6.4 x86-64 O0/O2/O3 smoke gate (Sprint 712):
# builds liblzma with --bundled-sysroot at -O0, -O2, -O3 and links a small
# consumer that exercises lzma_stream_buffer_bound and lzma_version_string.
make test-xz-smoke
python3 tools/verify/xz_smoke.py --levels 0 2 3

# Pinned Zstandard 1.5.7 x86-64 O0/O2/O3 smoke gate (Sprint 712):
# builds the zstd command-line tool with --bundled-sysroot at -O0 and -O3
# and runs a compress/decompress round-trip.  -O2 is skipped: a pre-existing
# ZeroCC -O2 code-generation defect causes a SIGSEGV in zstd's file-reading
# path (tracked separately).
make test-zstd-smoke
python3 tools/verify/zstd_smoke.py --levels 0 3

# Pinned Lua 5.4.9 x86-64 O0/O2/O3 smoke gate (Sprint 778):
# builds core+library sources and lua/luac with --bundled-sysroot
# (LUA_USE_POSIX) at -O0, -O2, -O3 and runs a deterministic script
# (strings/tables/metatables/coroutines/math/io/os) plus a luac
# bytecode round-trip, exact-stdout compared.
make test-lua-smoke
python3 tools/verify/lua_smoke.py --levels 0 2 3

# Pinned suckless sbase/ubase 0.1 x86-64 O0/O2/O3 smoke gate
# (Sprint 780): builds every sbase tool except getconf (the 0.1
# tarball omits scripts/getconf.sh) and every ubase tool with
# --bundled-sysroot at -O0, -O2, -O3, then runs deterministic
# utility checks (sort/grep/sed/tar/sha256sum, df/free/stat/...).
make test-suckless-smoke
python3 tools/verify/suckless_smoke.py --levels 0 2 3

# Pinned nginx 1.28.3 x86-64 O0/O2/O3 smoke gate (Sprint 781):
# nginx's own ./configure probes through a zerocc --bundled-sysroot
# wrapper (http_rewrite/http_gzip disabled, no PCRE/OpenSSL/zlib,
# stub_status enabled), make builds objs/nginx, then nginx -t plus
# loopback HTTP checks (static file, stub_status, 404).
make test-nginx-smoke
python3 tools/verify/nginx_smoke.py --levels 0 2 3

# External ABI interop gate (Verification & Scale #5, Sprint 158):
# bidirectional zerocc.o <-> gcc.o linking over 13 calling-convention
# scenarios (test/abi_interop/), each with a gcc-only control, a zerocc-main
# (A) and a gcc-main (B) binary at -O0/-O1/-O2, stdout+exit-code diffed.
# Ground truth for the System V struct classification rules (MEMORY args,
# 9-16B unit merge, sret) - see abi-sysv-x86_64.md. Excluded from the
# generic `make test` sweep (the triples are not standalone programs).
make test-abi-interop
python3 tools/verify/abi_interop.py
```

## Tool Maintenance

ZeroCC's verification tools live in `tools/` organized by concern. When adding,
moving, renaming, or modifying a tool, follow this checklist to keep the repo
consistent:

### Cross-ISA Dynamic Loading Differential Gate (`make test-dlfcn-isa`)

`tools/verify/dlfcn_isa_diff.py` (Sprint 182) differential-tests the in-process dynamic loader (`zero_rt/dlfcn/dynlink.c`) across all **5 target ISAs** (x86-64 native, AArch64 under `qemu-aarch64-static`, AArch32 under `qemu-arm-static`, RISC-V 64 under `qemu-riscv64-static`, and RISC-V 32 under `qemu-riscv32-static`). For each architecture, it compiles a test DSO with internal calls, relocated data pointers, constructors, and destructors, compiles a static-musl test runner linked with `dynlink.c`, executes under QEMU user emulation, and verifies:
- `zc_dlopen()` loads and maps the DSO.
- Constructors run before user code.
- `zc_dlsym()` resolves functions and relocated data pointers.
- Function execution computes correct return values.
- `zc_dladdr()` resolves code pointers to DSO filename and symbol.
- `zc_dlclose()` unmaps memory and executes destructors.
- Incompatible foreign-architecture DSOs are rejected with descriptive `"ELF machine mismatch"` diagnostics.

Run with `make test-dlfcn-isa` or `python3 tools/verify/dlfcn_isa_diff.py [--isa <arch>]`.

### Tool Layout Conventions

| Subpackage | Purpose |
| :--- | :--- |
| `tools/verify/` | Regression gates (san_sweep, opt_sweep, torture_run, diag_battery, test_runner, driver_tests, zir_parity, linker_tests, project_diff/runs, abi_interop, asm_diff, cfg_verifier, loop_unroll_verifier, style_check, sret_verifier, type_tag_verifier, isa_qemu_diff, isa128_diff, dlfcn_isa_diff, regress_exec_diff, extension_verifier, self_host_audit) |
| `tools/analysis/` | Codegen inspection (elf_verify, elf_min, riscv_enc_check, reloc_pair_check, vtable_check, cross_isa_comparator, struct_abi_verifier, struct_return_verifier, struct_asm_analyzer, prologue_epilogue_verifier, simd_regression_suite, literal_verifier, qemu_test_runner) |
| `tools/okf/` | Knowledge graph tooling (okf.py) |
| `tools/toolchain/` | Toolchain setup (setup_musl_cross.sh, musl_host_toolchain.sh, embed_symtab.py, setup_dev_env.sh) |
| `tools/suites/` | Test suite generators (struct_test_generator.py) |
| `tools/c11/`, `tools/c23/`, `tools/vla/` | Standalone dialect verification suites |

### Path Resolution (`find_repo_root`)

Every tool locates the repository root via `find_repo_root()` (`tools/__init__.py`)
instead of hardcoded `os.path.dirname(...)` chains. It walks up from the tool's
directory until it finds a repository marker (`AGENTS.md`, `Makefile`,
`docs/okf/index.md`). Import pattern:

```python
import sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
from tools import find_repo_root
ROOT = find_repo_root()
```

This keeps paths correct regardless of nesting depth or future moves to the
`tools/` folder.

### Checklist for Adding / Modifying / Moving a Tool

1. **Place it in the right subpackage** — choose by purpose (see table above).
2. **Use `find_repo_root()` for path resolution** — never hardcode relative
   `../../` paths or assume a fixed tools/ depth.
3. **Keep it stdlib-only** — all tools must run with `python3` and no
   third-party packages. If a dependency is truly necessary, add it to
   `tools/requirements.txt`.
4. **Update all references** — after adding/moving/renaming a tool, update
   paths in:
   - `Makefile` (test target prerequisites and recipe commands)
   - `AGENTS.md` (Build & Verification Rules)
   - `docs/okf/build-and-verification.md` (this file)
   - `tools/README.md` (tool inventory table)
   - `README.md` (top-level quick commands)
   - `.agents/skills/*` (skill documentation, if referenced)
5. **Run OKF maintenance** — `python3 tools/okf/okf.py lint &&
   python3 tools/okf/okf.py index` to verify YAML frontmatter schemas,
   relative markdown links, and graph reachability if you touched `docs/okf/`.
6. **Run the gates** — `make test`, `make test-san`, `make test-opt`, and
   `python3 tools/verify/style_check.py` must all pass.

### Sprint 294 OKF Catch-up: CI & Style Landings Without Entries
- **a4d07966 — CI compiles `soft_decimal.c` with a DFP-capable host gcc**: the workflow installs a DFP-capable gcc (Bootlin) and the Makefile builds the `_Decimal` runtime through `ZC_DFP_CC`, since the runner's default gcc lacks DFP support.
- **982c67cd — CI adds an IR verifier scan gate**: the workflow runs the verifier scan (`tools/verify/verify_ir_scan.py`) as a gate so IR-verifier regressions fail CI directly.
- **0a5b96d9 (Sprint 292) — decimal tests excluded from host-gcc test binaries**: the Makefile no longer compiles `_Decimal` tests into binaries built by the host gcc (which cannot compile them); zerocc-compiled decimal coverage is unchanged.
- **8f78b837 — Style doc names the three design-pattern joints and records the approved size-baseline skips** (`docs/coding_style.md`).

### Sprint 296: FP16 cvt test alignment fix
- `test/jit/avx512_fp16_cvt_test.c` dereferenced `*(__m256h *)hs` on a `uint16_t[32]` stack array. The cast promises 32-byte alignment the array does not have, so gcc correctly emitted an aligned `vmovdqa` and the test died with a GPF on FP16 hosts (CI included). The masked-convert case now loads through `memcpy`, matching the unaligned `loadu` style used everywhere else in the SIMD tests.

## Related Concepts
- Return to [Root Index](./index.md)
- See [Bundle Log](./log.md)
- See [Frontend, Type System & Semantic Analysis](./frontend-and-types.md) (fnptr member star topology, t2ti memo)
- See [GCC c-torture Conformance Gate](./c-torture-gate.md)
- See [System V AMD64 ABI & Struct Calling Conventions](./abi-sysv-x86_64.md) (the interop gate's ground-truth model)
- See [System V AMD64 ABI & Struct Calling Conventions](./abi-sysv-x86_64.md)
- See [Compilation Pipeline & Two-Pass Architecture](./architecture-pipeline.md)
- Sprint 311: AVX-512 jit tests that lacked a host-CPU guard (bf16, cvt_shift, va_arg_wide, vbmi, vbmi2, vl_mask_*, vnni, vector_align) skip cleanly on hosts without the needed AVX-512 features, so CI no longer fails when a runner lands on a non-AVX-512 machine
- Sprint 349: `tools/verify/avx512_hw_exec.sh` skips tests that mention `avx512bf16` on AVX-512 hosts whose cpuinfo lacks `avx512_bf16` (Skylake-X, Ice Lake), the same way it already skipped AVX512-FP16 tests. Compiled by zerocc the runtime cpu-supports guard is gone, so those binaries would SIGILL. Suspected cause of the red AVX-512 gate on CI runs for 346 and 347 (the step passed for 345); the CI job log was not readable, so the cause is unconfirmed until the next run.
- Sprint 350: the real cause of the red AVX-512 gate on CI for 346 and 347, read from the job log: `tools/verify/avx512_diff.py` (not only `avx512_hw_exec.sh`) ran `avx512_bf16vl_test.c` on a runner with AVX-512 but no BF16 and got SIGILL (rc -4 vs 0). `avx512_diff.py` now skips hardware execution for tests that mention `avx512bf16` when `/proc/cpuinfo` lacks `avx512_bf16`, as it already did for FP16; the encoding checks still run.
- Sprint 363: `tools/verify/avx512_diff.py` prints `host CPU: <model name> | avx512 flags: ...` as the first line of the gate. The AVX-512 gate went red again on CI for Sprint 358 (b2e5d924): `avx512_bf16vl_test.c` at -O0..-O3, rc 0 vs -4, while the gate had chosen hardware exec. The job log named no CPU, so the runner type could not be identified. No gate logic change. The dev host (Intel Xeon with avx512_bf16 and avx512_fp16) passes the same test, 4/4.
- Sprint 390: the real cause of the recurring CI red on `avx512_bf16vl_test.c` (rc 0 vs -4), found by disassembly: the -4 was the GCC reference binary, not the zerocc one. `GCC_FLAGS` carried `-mavx512fp16`, so GCC emitted `vmovw` (an AVX512-FP16 instruction) in the BF16-only test, and the AMD Zen 4 runner (has AVX512-BF16, no FP16) raised SIGILL. `avx512_diff.py` now drops `-mavx512fp16` / `-mavx512bf16` from the reference build when the host lacks that feature, and reports a failed reference build as FAIL. The reference output is byte-identical without the flag; the zerocc binary has no FP16 instructions in that test.
- **Undeclared Intel intrinsics are an error (Sprint 340)**: a call to an undeclared name starting with `_mm_`, `_mm256_` or `_mm512_` no longer falls back to a gnu89 implicit `int f()` declaration (which linked against a nonexistent function or read garbage). `sem_implicit_fn_decl` in `semantic/visitor.c` now reports `call to undeclared intrinsic '<name>' (not provided by the bundled intrinsics headers)`. Other implicit declarations keep the gnu89 warning. Covered by diag battery case `test/diag/18_undeclared_intrinsic.c`. A probe of 97 common AVX-512 integer intrinsics found 35 that the bundled headers did not define, which this change turns from silent miscalls into compile errors until they are added.
- Sprint 404: the default CFLAGS no longer include -g. Static test binaries drop from about 23 MB to 12 MB (build/test 9.7 GB to 5.2 GB); the symtab used by the JIT dlsym path stays. Add -g via the CFLAGS environment variable to debug.

- Sprint 552: `alloc_hint_coalesce.c` uses unsigned word arithmetic for its intentional rolling checksum and frees the test-owned input buffer. The stock GCC host sanitizer suite retains the allocator regression and its assertions.

Sprint 569: SIZ001 size baselines in `tools/verify/style_baseline.json` bumped (disclosed) for dwarf.c, decl_struct.c, type_parser.h, zero_cc_declarator_stack.h, compile.c, compile_unit.c, decl_local.c, asm_emitter.c and aarch32.c after Sprint 569 growth; style_check 0 errors.

- Sprint 576: the hosted AArch64 NEON execution step uses a step-local cross GCC driver with static target libm. The freestanding archive alone does not provide the rounding and square-root libc functions the NEON fixtures reference.

- Sprint 593: `make sysroot-aarch64` builds the separate AArch64 sysroot from vendored musl. Its `libzerort.a` carries ZeroCC's `soft_quad.c` and `complex.c` built with the producer's AAPCS64 binary128 `long double` ABI, not `libgcc.a`. Musl `libc.a` provides math; `libm.a` is an empty compatibility archive. `make test-release-neon` installs the native x86-64 tarball, verifies and unpacks the matching target companion, and passes it by `--sysroot`. CI and release use a clean container and require 12 NEON and four floating-`printf` runs. `make test-neon-qemu-gnu` remains the separate GNU cross-link interop check.

- Sprint 869: virtual `ctype.h` exposes the libc `isblank(int)` and `isascii(int)` function declarations. This also covers function designators; no macro or implementation is substituted for either libc symbol.
- Sprint 785: bundled musl `limits.h` has precedence under a configured sysroot. Musl POSIX feature selection exposes `SSIZE_MAX` to callers such as sbase; the no-sysroot virtual header stays in place. The relocated sysroot gate checks the macro and signed size type at `-O0` and `-O2`.

- Sprint 701: the relocated x86-64 sysroot builds and runs the hosted POSIX header fixture at `-O0` and `-O2` with no consumer GCC or binutils. It checks `tm_gmtoff`, `environ`, `_SC_OPEN_MAX`, `TIOCGWINSZ`, `POLLNVAL`, and the nanosecond `stat` fields.

- Sprint 699: relocated x86-64 `make test-sysroot` builds and runs its `alphasort` and `waitid`/`siginfo_t` fixture with the bundled musl headers at `-O0`/`-O2` and no consumer toolchain. The virtual headers are unchanged outside sysroot mode.

- Sprint 697: `make test-sysroot` exercises `pthread_attr_t` and init/destroy against the relocated x86-64 musl sysroot at `-O0` and `-O2` without GCC, ld or as on PATH. The musl `pthread.h` now has the same sysroot include precedence as `math.h` and `errno.h`.

- Sprint 652: bundled musl math coverage. In sysroot mode the shipped musl `math.h`/`errno.h` win over the freestanding virtual headers (which omit hyperbolics, special functions, the long-double family, `FP_*` classes and `EDOM`); other virtual headers keep precedence. `make test-release-math` runs the installed-artifact gate, which now also compiles `test/sysroot/math_smoke.c` with `-lm` through the own linker and an empty PATH for the x86-64 native sysroot (64 checks, incl. long double) and the AArch64 companion (58 checks, incl. long double) at -O0..-O3, and prints a declared-vs-defined coverage matrix parsed from each sysroot's headers and `libc.a` symbol table (math.h 183/183, complex.h 66/66, fenv.h 11/11 on both targets; both `libm.a` files must be empty compatibility archives). AArch64 `long double` is IEEE double (8 bytes), matching musl's `long double` model; external `long double` libm calls work correctly at the ABI boundary. `__float128` (binary128) remains a separate type outside the claimed libm coverage. `make test-neon-qemu-gnu` remains the separate GNU interop check.
