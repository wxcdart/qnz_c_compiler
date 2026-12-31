# ZeroCC Agent Instructions & Workspace Rules

ZeroCC is a multi-ISA C99/C11/C23 compiler targeting x86-64, AArch64, AArch32, and RISC-V with both an in-memory JIT (`--run`) and AOT assembly/ELF backends (`-S`, `-c`, `-o`).

## 1. Knowledge Graph First (`docs/okf/`)

Before scanning the 80+ historical files in `docs/`, **always consult the Open Knowledge Format (OKF v0.2) bundle** at [`docs/okf/index.md`](docs/okf/index.md):

- **Root Navigator**: [`docs/okf/index.md`](docs/okf/index.md)
- **Evolution Log (newest first, ~30 KB cap)**: [`docs/okf/log.md`](docs/okf/log.md); older entries in [`docs/okf-archive/`](docs/okf-archive/)
- **Concept Nodes**:
  - [`docs/okf/architecture-pipeline.md`](docs/okf/architecture-pipeline.md) — Pipeline stages & source file map
  - [`docs/okf/frontend-and-types.md`](docs/okf/frontend-and-types.md) — `ZeroCCType` vs `TypeInfo`, structs, function pointers (`is_func_ptr`)
  - [`docs/okf/ir-and-regalloc.md`](docs/okf/ir-and-regalloc.md) — 545-opcode `Instr` IR (call args / inline-asm operands carried in-stream via `OP_CALL_ARG`/`OP_ASM_ARG`/`OP_ASM_LABEL`; side tables removed), reserved physical registers
  - [`docs/okf/optimization-passes.md`](docs/okf/optimization-passes.md) — Active IR passes (`mem2reg`, `licm`, `auto_vectorize`, etc.) & safety invariants
  - [`docs/okf/abi-sysv-x86_64.md`](docs/okf/abi-sysv-x86_64.md) — System V AMD64 ABI, by-value structs, `sret` (`>16B` struct returns)
  - [`docs/okf/isa-backends.md`](docs/okf/isa-backends.md) — `ZeroCCISABackend` vtable, JIT vs AOT emission, relocations
  - [`docs/okf/build-and-verification.md`](docs/okf/build-and-verification.md) — Build targets, direct compiler testing, and ABI verifiers
  - [`docs/okf/c-torture-gate.md`](docs/okf/c-torture-gate.md) — GCC `c-torture` differential conformance gate (`tools/verify/torture_run.py`, `test/torture/baseline.json`)

## 2. Build & Verification Rules

- **Build Targets**: Use `make all` or `make build/bin/zerocc` (or `make rebuild` when Makefile/headers change). Note that there is no `make build` target.
- **Stale binaries after branch switches / worktree jumps**: `make build/bin/zerocc` rebuilds only when prerequisites are newer than the binary — it does **not** detect that the on-disk binary was built from a different branch's source. After `git checkout`, `git pull --rebase`, or moving between worktrees, always run `make rebuild` before trusting `./build/bin/zerocc` output. Otherwise you run stale machine code and see pre-edit behavior / old bugs. See `docs/okf/build-and-verification.md` "Stale binaries after branch switches / worktree jumps".
- **Project-Header Include Convention**: All project headers in `src/` and `include/` are included relative to the include roots (`-Isrc -Iinclude`): `#include "zero_cc/core/core.h"`, `#include "zero_cc.h"`. Do **not** add `../`-parent-relative (`"../types/types.h"`) or bare-sibling (`"ir.h"`) project includes — they are fragile under file moves. System headers keep the angled form.
- **Code Style**: Follow [`docs/coding_style.md`](docs/coding_style.md) — directory layout, include rules & order, naming (`zero_cc_*` / `ZeroCC*` / `ZERO_CC_*`), header-only `static inline` patterns, error-handling shape, and the commit/sprint/OKF documentation discipline.
- **File size**: If SIZ001 fails, split whole related functions into a module named for its job, not a numbered chunk. Preserve behavior and the baseline; update the build sources for new translation units and confirm output parity for pure moves.
- **Direct Compiler Verification**: `build/test/abi/*` binaries built by `make all` are compiled with host `$(CC)` (`gcc`), whereas `test/jit/*` runs `./build/bin/zerocc`. Whenever modifying parser, IR, optimization, or ABI codegen, **always verify the test directly with `./build/bin/zerocc` in both AOT and JIT modes**:
  ```bash
  ./build/bin/zerocc path/to/test.c -o /tmp/test_bin && /tmp/test_bin
  ./build/bin/zerocc --run path/to/test.c
  ```
- **Crash Triaging & Debugging with `pytrace`**: When JIT execution (`--run`) or compiled AOT binaries crash (`SIGSEGV`, `SIGILL`, `SIGBUS`, `SIGABRT`), **do not use gdb**. Run under `tools/analysis/pytrace.py` instead. It requires zero host dependencies, runs seamlessly in non-interactive/CI environments, and automatically emits structured crash dumps with fault addresses, full register tables across ISAs (x86-64, AArch64, ARM, RISC-V), disassembly windows around the fault PC, stack memory analysis, and JIT anonymous page classification:
  ```bash
  python3 tools/analysis/pytrace.py ./build/bin/zerocc --run path/to/test.c
  python3 tools/analysis/pytrace.py /tmp/test_bin
  python3 tools/analysis/pytrace.py --strace ./build/bin/zerocc --run test.c  # system call trace
  python3 tools/analysis/pytrace.py -i ./build/bin/zerocc --run test.c        # interactive step/breakpoints
  ```
- **Argument placement vs. moves**: AArch32 base-PCS scalar pairs in variadic signatures read one placement rule in caller lowering, named parameter save, `va_start`, and `va_arg`. Add a row when a class reuses that recipe. Do not re-derive destinations in an emitter; keep instruction choice and register moves per ISA.
- **Regression Suite & Verifiers**:
  ```bash
  make test
  make check-claims        # in-flight/NNN.md claim schema/expiry/overlap + generated IN-FLIGHT.md index (Sprint 970; CI also checks the landing range)
  make check-fast          # style, OKF lint, check-claims, test-driver
  make check-land          # auto-scoped landing gates (tools/verify/gate_select.py; ZC_GATE_SCOPE=none|abbrev|full override, ZC_GATE_BASE=<ref>)
  # Gate cache: make test/test-driver skip re-running on an unchanged code tree
  # (tools/verify/gate_cache.py; MD/claim-only rebases hit and cite stored counts).
  # ZC_GATE_CACHE=off (or CI) bypasses; ZC_TEST_JOBS=1 forces serial tests.
  # Shared pass tickets are opt-in and cover only the structural opcode-table
  # sub-gates; see docs/okf/build-and-verification.md#shared-pass-tickets-opt-in.
  make test-opt            # optimizer sweep: -O0..-O3, JIT + AOT, via zerocc itself
  make test-opt-contracts  # Joint 14 optimizer memory/trap, alias & strict-FP differential gate vs gcc -O2 (tools/verify/opt_contracts_diff.py)
  make test-pic            # Joint 10 Stage 1 x86-64 ELF PIC-lite (-fPIC/-fPIE/-shared/-pie) differential gate (tools/verify/pic_stage1_diff.py)
  make test-san            # zero_san flag-ON soundness sweep: test/san san_ok_*/san_trap_* at -O0..-O3 in JIT + AOT + cross-ISA qemu smoke
  make test-torture        # GCC c-torture conformance gate (ratcheted against test/torture/baseline.json; MANDATORY gcc-15 reference — the gate hard-fails without it, TORTURE_GCC overrides)
  make test-c23            # C23 differential conformance gate: feature-tagged C23 cases (std_version, true/false, constexpr, nullptr, designator sizing, #warning, c23_misc) at -O0..-O3 in JIT + AOT, diffed against a reference gcc (C23_GCC override, else gcc-15/14/gcc) with the matching -std flag (tools/c23/test_c23.py)
  make test-preproc        # preprocessor (-E) differential gate (Sprint 176): test/preproc/*.c corpus through zerocc -E vs gcc -E (PREPROC_GCC override, else gcc-15/14/gcc, pinned -std=gnu11), output normalized (line markers, blank lines, inter-token whitespace, __FILE__ paths) and diffed line-by-line, ratcheted against test/preproc/baseline.json (tools/verify/preproc_diff.py) — MANDATORY after any preprocessor change
  make test-fuzz           # differential fuzzing gate (Sprint 177): seeded random-C generator (tools/fuzz/fuzz_diff.py) scoped to the supported feature set (integers incl. __int128, structs, VLAs, pointers, control flow, recursion, K&R, sizeof, designated init, compound literals); each program self-checks against a Python model of the same AST (UB-free by construction), differential-executed vs reference gcc (FUZZ_GCC override, else gcc-15/14/gcc, -std=gnu11 -O2) at -O0 AOT + -O0 JIT; failing seeds ratchet into test/fuzz/baseline.json (source persisted as test/fuzz/seed_<seed>.c) — run after lowering/ABI/128-bit codegen changes
  make test-perf           # compile-performance budget gate (Sprint 178): ratcheted compile-time budgets over a fixed increasing-size corpus (bench workloads, the temp-id churn stress, cJSON, zlib deflate.c, the 255k-line sqlite3.c, and a pinned 20-file c-torture sample that guards the c-torture sweep's wall time); tracks wall time per -O level (50% tolerance — host wall swings +-50%) plus per-pass optimizer time via --profile-opts for -O>=1 (max(40%, 3ms) tolerance), median of 5-7 runs, ratcheted against test/perf/baseline.json (tools/verify/perf_budget.py) — re-record with --update-baseline after an intentional perf change
  make test-opcode-table  # validate IR registries, README counts and generated backend support docs; run for README-only landings too
  make test-backend-capability  # RV64 VSETVLI initialized slots, raw/text codegen and QEMU execution
  make test-zir-parity     # M1 acceptance gate (Sprint 639): C/ZIR equivalent corpus execution parity at -O0/-O2/-O3, canonical printer-loader-printer byte identity via --emit-zir, all-59 producer-op coverage (tools/verify/zir_parity.py); cross targets under qemu-user when present
  make test-zir-python     # M1 slice 6 (Sprint 640): Python builder generated from hosted_ir_registry.tsv (python/zerocc_zir.py, tools/verify/gen_zir_python_bindings.py) freshness + producer-method coverage + builder fib execution parity (tools/verify/zir_python_gate.py)
  make test-asm            # inline-assembly Phase 1 gate: every test/asm/*.c on the AOT text path (-S) at -O0..-O3, assembled+linked with host gcc, diffed (rc+stdout) vs a host-gcc -O2 reference (tools/verify/asm_diff.py)
  make test-project-diff   # project-differential gate: test/projects/ (cJSON, zlib, sqlite3.c) must compile under zerocc at -O0/-O2, diffed against host-gcc acceptance (tools/verify/project_diff.py)
  make audit-self-host     # self-hosting compilation audit: compiles the stage-1 source TUs with zerocc -c (tools/verify/self_host_audit.py)
  make test-self-host      # self-hosting 3-stage bootstrap fixed-point gate: Stage 1 == Stage 2 bit-for-bit identity (tools/verify/self_host_cycle.py)
  make test-self-host-ownlink # own-linker self-hosting 3-stage bootstrap fixed-point gate: compiled & linked by ZeroCC own-linker (tools/verify/self_host_cycle.py --own-linker)
  make test-baremetal      # embedded baremetal CPU verification gate: linker scripts (-T), LMA/VMA separation, boundary symbols, freestanding env, capacity overflow
  make test-lto            # Cross-TU Link-Time Optimization (-flto) verification battery (tools/verify/lto_tests.py)
  make test-pgo            # Profile-Guided Optimization (-fprofile-generate / -fprofile-use) verification battery (tools/verify/pgo_tests.py)
  make test-pe             # Windows PE/COFF native output (PE32+ .exe / COFF .obj) battery (tools/verify/pe_tests.py)
  make test-macho          # macOS Mach-O 64-bit native output (MH_EXECUTE, MH_DYLIB, MH_OBJECT) battery (tools/verify/macho_tests.py)
  make asan                # host-side ASan/UBSan rebuild of the compiler itself — run after core-pipeline (parser/semantic/IR/optimizer) changes to catch the compiler's own memory bugs before they become user-facing crashes
  python3 tools/verify/sret_verifier.py --verify-all
  python3 tools/verify/type_tag_verifier.py --verify-all
  python3 tools/verify/style_check.py   # C style/convention checker (docs/coding_style.md rules)
  python3 tools/okf/okf.py lint
  ```
- **Diagnostics Battery (`tools/verify/diag_battery.py`)**: differential-tests zerocc's compiler diagnostics against gcc on a corpus of deliberately-broken programs (`test/diag/*.c`), classifying each into an error *category* and ratcheting a per-case baseline (`test/diag/baseline.json`): a run regresses if it loses a category, drops an error count, or makes a previously-rejected file compile silently. Run after any parser/semantic/diagnostic change:
  ```bash
  python3 tools/verify/diag_battery.py                # gate on baseline
  python3 tools/verify/diag_battery.py --update-baseline  # re-record after an intentional improvement (e.g. multi-error recovery)
  ```
- **Type-Tag Verifier (`tools/verify/type_tag_verifier.py`)**: cross-checks frontend semantic type tags against backend IR conventions (C99 width marks, OP_OVF_TRAP check width and adjacency, FP value ops, 128-bit operations, in-place extends, COND_SET, unsigned DIV/MOD), reports the I9 unmarked-narrow-op population (Sprint 119 tag-driven codegen: OVF-deferred / pre-canonicalized / load-store-discipline), and checks I10 (Sprint 120 — complex/vector address-form temps are never the dest of a scalar FP/128 value op, the 115l esz / 113 vector-lane bug class) across the sweep corpus compiled at `-O0`, `-O2`, `-O3` (Sprint 534: CI runs the strict full corpus, 351 files at introduction, via `--ci --jobs 4`; compile failure, producer mismatch, missing tags, or a violation all fail):
  ```bash
  python3 tools/verify/type_tag_verifier.py --verify-all
  ```
- **Cross-ISA Raw-Emitter QEMU Gate (`make test-isa-qemu`)**: differential-tests **every** target ISA's *raw* binary emitter under QEMU (`test/isa_qemu/` battery; raw path via `ZC_RAW_AOT=1`, diffed against a **static-musl** reference, both run under `qemu-*-static`). **Dependency:** `qemu-user-static` + a per-ISA static-musl reference wrapper (`musl-gcc-<arch>`) built by `tools/toolchain/setup_musl_cross.sh` (uniform musl-static baseline across all 5 ISAs; for riscv32 it installs upstream `rv32imac/ilp32/libgcc.a` from `gcc-riscv64-unknown-elf`, falling back to a minimal shim if unavailable) — the harness preflights these and prints the setup command. **Reference compilers:** the x86_64 wrapper wraps **`gcc-15`** (uniform with the c-torture/C23 gates; `--ccbin gcc-15`), the cross wrappers wrap the installed cross gcc (no cross `gcc-15` builds exist; the C99/C11 corpus does not constrain it). **Status:** **All 5 target ISAs (115/115)** are fully green: **x86-64 (23/23)**, **aarch64 (23/23)**, **aarch32 (23/23)**, **riscv64 (23/23)**, and **riscv32 (23/23)** pass cleanly under QEMU (0 skips). Run one ISA: `python3 tools/verify/isa_qemu_diff.py --isa aarch32`.
  - **x86-64 emulator prerequisite (Sprint 880):** the strict raw gate needs F16C emulation. QEMU 8.2.2 (Ubuntu 24.04) and 10.0.13 passed; QEMU 6.2 traps on `vcvtph2ps` even with `QEMU_CPU=max`. Use a verified build and rerun the gate; do not opt out these tests.
- **Cross-ISA `__int128` Gate (`make test-isa128`)**: differential-tests the 128-bit (lo,hi) GPR128 emitters and the `__float128` object model — every `test/jit/int128_*.c` test (arith, return-ABI, type/sizeof, argument ABI, function-pointer signatures, float128) compiled at `-O0..-O3` in **both** AOT paths (raw-binary link and `-S` + cross-assembler) for x86-64 (native), aarch64, and riscv64, run under `qemu-*-static` and diffed against a host **`gcc-15 -static -O2`** reference (Sprint 142; the x86-64 `-S`-path link also uses `gcc-15`). Guards the cross-ISA-only 128-bit bugs (large-offset scratch clobbers, multiword borrow ordering, spilled MUL128, call-return high-half protection, the Sprint 110 two-unit **argument** ABI incl. register/stack straddle, the Sprint 111 128-bit function-pointer signatures + O2 inliner high-half loss, and the Sprint 112 `__float128` type/ABI + >64-call FP-arg MC bug) that the x86-64-only `make test-opt` cannot see. **Dependency:** `qemu-{aarch64,riscv64}-static` + `aarch64-linux-gnu-gcc`/`riscv64-linux-gnu-gcc` (same toolchains as `test-isa-qemu`; no musl wrappers) + host `gcc-15` (preflighted). **Status:** **144/144** runs green (6 tests). Subset: `python3 tools/verify/isa128_diff.py --isa aarch64 --levels 0 2 --paths asm`.
- **AVX-512 Encoding Gate (`make test-avx512`)**: QEMU TCG cannot execute AVX-512 (and the dev host lacks it), so `tools/verify/avx512_diff.py` diffs the `objdump -d` of the raw EVEX object (`zerocc -c`) against the GNU-as assembly of the `-S` output for every `test/jit/avx512_*.c` at `-O0..-O3`, rejects `(bad)` decodes, and enforces a mnemonic coverage floor; on a host with real `avx512f` it also runs and diffs vs `gcc-15 -O2` (execution is skipped per-test for sources needing `avx512fp16` when the host lacks that flag — the zerocc build compiles out the tests' runtime guard and would SIGILL). Run after any EVEX emitter / `OP_V512_*` change.
- **Cross-ISA Dynamic Loading Gate (`make test-dlfcn-isa`)**: differential-tests the in-process dynamic loader (`zero_rt/dlfcn/dynlink.c`) across all **5 target ISAs** (x86-64 native, AArch64, AArch32, RISC-V 64, and RISC-V 32 under QEMU, `tools/verify/dlfcn_isa_diff.py`). Verifies dynamic segment mapping, ISA-specific relocation handlers (`R_X86_64_*`, `R_AARCH64_*`, `R_AARCH32_*`, `R_RISCV_64_*`, `R_RISCV_32_*`), constructor/destructor lifecycle ordering, `dladdr` symbol lookup, and incompatible architecture rejection (`"ELF machine mismatch"`). **Status:** **5/5** green across all 5 ISAs.
- **Optimizer Changes Require the Sweep**: `make test` compiles test binaries with the host `gcc`, so it does **not** exercise zerocc's optimizer. Any change to an optimization pass, LICM, mem2reg, DCE, CSE/GVN, copy propagation, or register allocation **must** pass `make test-opt` (which runs every test at `-O0/-O1/-O2/-O3` in both JIT and AOT and compares against the `-O0` baseline). A `-O1` pass is not sufficient: later passes (CSE/GVN/LICM at `-O2`, strength reduction at `-O3`) can transform `-O1` output into something none of the earlier passes saw.
- **Long gates: background them** (the multi-minute outlier — the full c-torture sweep — must not block the loop; each agent command runs in an ephemeral shell, so the work must be detached from it). **Use tmux only if it exists on the host** (`command -v tmux`): `tmux kill-session -t torture 2>/dev/null; tmux new-session -d -s torture "make test-torture 2>&1 | tail -40 > /tmp/gate.log; echo DONE >> /tmp/gate.log"`. **Without tmux**, the same discipline with a plain background job: `nohup bash -c 'make test-torture 2>&1 | tail -40 > /tmp/gate.log; echo DONE >> /tmp/gate.log' >/dev/null 2>&1 &`. Either way: poll the log file and `test/torture/last_run.json` mtime; the `DONE` sentinel (not the pane) is the completion signal. Two hard rules, independent of the supervisor: **(1) never rebuild `build/bin/zerocc` while the gate runs** — the running gate execs the binary and dies with `PermissionError` on the replaced file; finish/kill the gate, rebuild, relaunch. **(2) interpret results by diffing `test/torture/last_run.json` against `test/torture/baseline.json`** (per-test class + per-config status), never by reading the truncated log tail. Everything shorter than a couple of minutes runs foreground with a timeout. Tear down the session (`tmux kill-session`) when done.

## 4. Adding or Modifying Verification Tools

ZeroCC's tools live in `tools/` organized by concern:

| Subpackage | Purpose |
| :--- | :--- |
| `tools/verify/` | Regression gates (san_sweep, opt_sweep, opt_contracts_diff, pic_stage1_diff, perf_budget, torture_run, diag_battery, test_runner, driver_tests, zir_parity, linker_tests, lto_tests, pgo_tests, baremetal_test, project_diff/runs, abi_interop, asm_diff, cfg_verifier, loop_unroll_verifier, style_check, check_claims, emitter_diff, sret_verifier, type_tag_verifier, isa_qemu_diff, isa128_diff, dlfcn_isa_diff, regress_exec_diff, extension_verifier, self_host_audit, self_host_cycle) |
| `tools/analysis/` | Codegen inspection & debugging (pytrace, pymemcheck, elf_verify, elf_min, riscv_enc_check, reloc_pair_check, vtable_check, cross_isa_comparator, struct_abi_verifier, struct_return_verifier, struct_asm_analyzer, prologue_epilogue_verifier, simd_regression_suite, literal_verifier, qemu_test_runner) |
| `tools/okf/` | Knowledge graph tooling (okf.py) |
| `tools/toolchain/` | Toolchain setup (setup_musl_cross.sh, musl_host_toolchain.sh, embed_symtab.py, build_stage1.py, setup_dev_env.sh) |
| `tools/suites/` | Test suite generators (struct_test_generator.py) |
| `tools/c11/`, `tools/c23/`, `tools/vla/` | Standalone dialect verification suites |

When adding a new tool or modifying an existing one, follow this checklist:

1. **Place it in the right subpackage** — choose by purpose (see table above).
2. **Use `find_repo_root()` for path resolution** — import it from `tools/__init__.py` instead of hardcoded `os.path.dirname(...)` chains. This keeps paths correct regardless of nesting depth or future moves:
   ```python
   import sys
   from pathlib import Path
   sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
   from tools import find_repo_root
   ROOT = find_repo_root()
   ```
3. **Keep it stdlib-only** — all tools must run with `python3` and no third-party packages. If a dependency is truly necessary, add it to `tools/requirements.txt`.
4. **Update all references** — after adding/moving/renaming a tool, update paths in:
   - `Makefile` (test target prerequisites and recipe commands)
   - `AGENTS.md` (Build & Verification Rules)
   - `docs/okf/build-and-verification.md` (verification workflows)
   - `tools/README.md` (tool inventory table)
   - `README.md` (top-level quick commands)
   - `.agents/skills/*` (skill documentation, if referenced)
5. **Run OKF maintenance** — `python3 tools/okf/okf.py lint && python3 tools/okf/okf.py index` to verify graph reachability if you touched `docs/okf/`.
6. **Run the gates** — `make test`, `make test-san`, `make test-opt`, and `python3 tools/verify/style_check.py` must all pass.

## 3. Maintaining the OKF Knowledge Bundle

When completing a feature, bug fix, or architectural change:
1. Update the relevant concept file(s) in `docs/okf/` (or add a new OKF v0.2 single-concept `.md` file linked from `docs/okf/index.md`).
2. Run `python3 tools/okf/okf.py update <page.md> --log "Summary"` to bump timestamps and prepend to `docs/okf/log.md` (newest first; and update `docs/CHANGELOG.md`).
3. Run `python3 tools/okf/okf.py lint && python3 tools/okf/okf.py index` to verify YAML frontmatter schemas (duplicate frontmatter keys fail lint), relative markdown links, and graph reachability.
4. **Log cap (Sprint 954):** `docs/okf/log.md` is newest-first and capped at ~30 KB (roughly the current month) so it stays cheap to read. `okf.py update` warns when the log exceeds the cap; when it does, rotate the older entries verbatim to `docs/okf-archive/log-YYYY.md` (outside the bundle, so lint/reachability are unaffected), keep the pointer line at the top of `log.md`, and rewrite archived `./` links to `../okf/`. Do not let the log regrow unbounded between rotations.
5. To bootstrap the OKF skill and rules in a new repo using this portable script: `python3 tools/okf/okf.py setup --repo /path/to/repo --copy-script`.

## 5. Code Map

Read [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) for the pipeline, the pass order, the directory map, the IR invariants and the gate map. It is hand-kept: update it in the same patch as any pass-order, directory or gate change. The OKF bundle (section 1) stays the detailed knowledge base; ARCHITECTURE.md is the short map into it.

## 6. Change Class to Gate

Run the gates that match what you touched.

| Change | Gates |
| :--- | :--- |
| Any optimizer pass | `make test`, `make test-opt`, `make test-opt-contracts` |
| Vectorizer, SLP or loop passes | the row above, plus `make test-simd` (runs `vec_corpus.py`, `vec_corpus_int.py`, `test-avx512`, `test-neon-qemu`, `test-sve-qemu`, `test-rvv-qemu`; several minutes) |
| An emitter (machine code or text) | `make test`, `make test-opt`, `make test-isa-qemu`; EVEX or `OP_V512_*`: `make test-avx512`; change both emitters of the pair |
| Float lowering or conversion | `make test-torture`, `python3 tools/verify/abi_interop.py`, `make test-opt` |
| Lowering, ABI or calls | `make test`, `make test-opt`, `python3 tools/verify/abi_interop.py`, `make test-fuzz` |
| Parser, preprocessor, semantic | `make test`, `make test-preproc`, `python3 tools/verify/diag_battery.py` |
| Compile-time sensitive change | `make test-perf` |
| Anything large | `make test-self-host` fixed point |

Every miscompile fix lands with a regression test named for the bug.

## 7. Patch Conventions and Run Limits

- One logical change per commit. Commit format `type(scope): summary`, body gives the root cause and the gate results.
- **Commit identity**: author AND committer are always Walter Chang <Walter.Chang.th@dartmouth.edu> — no agent/Instinct identity anywhere, no trailers. Tool defaults can stamp their own committer on commit/rebase/amend, so set both explicitly (`git -c user.name=... -c user.email=...`) and verify the committer field before pushing.
- **Sprint numbers**: every commit subject carries the sprint number, in the style of the history (e.g. `feat: complete Sprint 241 ...`, `Sprint 277: ...`). Claim a number before starting. For parallel streams, follow [section 9](#9-working-in-parallel); otherwise take the next unclaimed number after the latest sprint on `main`.
- **Changelog**: every behavior-affecting commit (fix, feature, ABI, gate or CI change) adds an entry under `[Unreleased]` in `docs/CHANGELOG.md` in the SAME commit, naming the sprint. Pure refactors that keep output byte-identical add one line too.
- State the base commit and, for several commits, their order. Patches are delivered as `git format-patch`, applied with `git am`. Fetch and rebase onto the current `origin/main` before landing. See [section 9](#9-working-in-parallel) for the landing and delivery order.
- Push only when authorized. Stage specific paths. Never `git checkout -- .`; restore named files only.
- Remove the stray `-` file that `tools/verify/opt_sweep.py` can leave in the repo root before committing.
- Never run two gate chains at once (they share the test binary directory) and never rebuild or edit during one. Kill a chain early on a failure.
- A new fix that touches a machine-code emitter also checks its text-asm twin, and the reverse.

## 8. Host Toolchain Notes

- **Host ASan/UBSan development builds require GCC 14.4 or newer.** Set `HOST_GCC=/path/to/gcc` when running `make asan` and its category targets. GCC 14.3 failed some host-built AVX-512 FP16 fixtures with ASan; the same fixtures passed under GCC 14.4. Normal/reference compiler requirements are unchanged.
- `make test-avx512` and `make test-torture` need a `gcc-15` reference. A host gcc without `_Float16` or `__bf16` support cannot build `zero_rt`; put a newer gcc first in `PATH`.
- On hosts without AVX-512 FP16, tests that need it skip their execution step (the encoding diff still runs).
- RVV qemu runs need a qemu-user that implements the vector extension (qemu 7.2 or newer); the NEON, SVE and RVV scripts skip cleanly when qemu is missing.
- Machine-code QEMU gates need the per-ISA musl references from `tools/toolchain/setup_musl_cross.sh`.

## 9. Working in Parallel

1. **Isolate every agent.** Give each agent its own Git worktree or checkout in a separate sandbox, with a separate build directory. Never share a working tree, index, or build output. Agree on ownership of directories, files, or specific code before editing; queue overlapping changes rather than rewriting the same code in parallel.
2. **Claim before editing.** Claims are per-sprint files `in-flight/NNN.md` on `main` (schema and rules: [`in-flight/README.md`](in-flight/README.md)); [`IN-FLIGHT.md`](IN-FLIGHT.md) is a generated index and hand edits fail CI. Fetch `origin/main`, check existing claim files and the highest landed sprint in `git log`, take the next free number (never reuse one, parked or released included), add `in-flight/NNN.md` with scope, owner, base SHA, status, `touch` globs, `okf_impact`, and a 7-day `expires_at`, regenerate the index (`python3 tools/verify/check_claims.py --write-index`), and publish fast-forward. The claim counts once it is on shared `main`; an unpushed claim file reserves nothing. Update only your own claim file when scope, status, or order changes, and renew `expires_at` before it lapses: an expired active claim fails `make check-claims` on `main` until renewed, parked (`status: parked` + reason), or released. Two active claims whose `touch` globs intersect must declare ordering (`landing_order`/`after`); overlap without order fails the checker, overlap with order means the later landing regates in full. Independent crews coordinate through the claim files, not direct messages; the maintainer resolves conflicts. The hand-edited `IN-FLIGHT.md` table procedure is dead as of the Sprint 970 migration commit; every stream uses claim files from that SHA on, and closed history lives in landing commits, `docs/CHANGELOG.md`, and the OKF log, not in-tree.
3. **Catch collisions at three points.** First, check scope and sprint claims before touching code. Second, Git rejects a claim or landing push if it is no longer fast-forward. Fetch and recheck the new claim files and scope before retrying; never overwrite someone else's claim. `make check-claims` (CI: tree + landing-range check on every push) catches unordered `touch` overlap, expired claims, index drift, and landing commits that keep their claim file or skip a declared `okf_impact` page. Third, rebase and run the required gates against the combined tree. Text conflicts in shared bookkeeping such as `docs/CHANGELOG.md` are expected: keep both entries where they apply. Gates help catch semantic collisions; they do not excuse conflicting claims.
4. **Reviews propose; probes decide.** Reproduce findings on the named revision, check `main` for an existing fix, and test the affected paths. Use an independent compiler or known-good output where useful. Add a focused regression for a confirmed miscompile. Drop or narrow duplicate work.
5. **Gates are the landing contract.** Follow the [change-to-gate map](#6-change-class-to-gate). For docs-only changes, run the build, style check, and OKF lint. Record the verified candidate commit and tree SHA with the gate results. If `main` moves or the candidate changes after verification, rebase as needed and compare the result with the tested tree. Carry existing compiler gate results only for a proven inert rebase (see below), with unchanged compiler SHA-256. If code, tests, or build inputs changed, rerun the affected gates on the exact tree you will push. Skipped, failed, or unfinished required gates are not green. Never run two gate chains in the same build directory.
   - **Gate-scope decision table (Sprint 983).** `make check-land` selects scope automatically (`tools/verify/gate_select.py`: diff vs base + claim `touch` globs + incoming files; explicit override `ZC_GATE_SCOPE=none|abbrev|full`; `none` requires the same inert-rebase proof):

     | Situation | Scope |
     | :--- | :--- |
     | Proven inert rebase of a tested candidate | No compiler regate; run style, OKF lint and check-claims; carry prior counts |
     | Conflict-free rebase, disjoint files | Abbreviated: `make test` + `make test-driver` + affected catching gates; CI is the exact-tree check |
     | Overlap: shared headers, IR registry/opcode tables, build files (`Makefile`), gate infra, or incoming files intersecting the claim `touch` globs | Full regate: clean build + `make test` + `make test-driver` + catching gates + style/OKF/claims |
     | Gate-cache hit (`tools/verify/gate_cache.py`) | Cite counts and the cache key; local hits require identical code-tree, gate and toolchain keys, and shared structural hits require a proven per-sub-gate closure |
     | CI | Runs the exact landed tree with `ZC_GATE_CACHE=off` (cache never validates itself) |

   - **Tested-base evidence (Sprint 1403).** A candidate sitting directly on the current base with no `ZC_GATE_TESTED_BASE` (the base it was originally tested on) fails closed to the full gate: a rebase hides incoming changes from every diff, so an empty incoming set proves nothing. Supplying the tested base alone restores abbrev/full classification; a fresh branch supplies its branch point (equal to the current base when nothing landed since).
   - **Inert rebase proof (Sprint 1018).** From the green gate ledger pass `ZC_GATE_TESTED_BASE`, `ZC_GATE_TESTED_HEAD`, and `ZC_GATE_TESTED_COMPILER_SHA` to `make check-land`. These are the original tested base/commit and SHA-256 of the tested compiler, not values reconstructed after the rebase. The selector checks both incoming-base and tested-to-current tree deltas, ancestry, a clean worktree and matching compiler bytes. Only regular non-executable entries on the audited bookkeeping inventory qualify. Other Markdown or assets are not automatically inert; README/IR/backend docs feed the opcode and support checks. Reaudit the inventory if a compiler gate begins consuming a listed path. No carry with `ZC_GATE_CACHE=off`.
   - **CI tiers (Sprint 984, sharded Sprint 986).** Per-push wall target ~10 min: emitter diff (per-level matrix), optimizer sweep (JIT/AOT matrix), IR verifier, and type-tag run as parallel jobs beside `test`/`ilp32`/`package-neon`; no suite leaves per-push CI in the sharding. `isa_qemu_diff.py` shards fixtures across processes by default (`--jobs N`, `ZC_ISA_QEMU_JOBS`, `--serial` fallback; merged output identical to serial). Per-push CI (`ci.yml`) runs the fast tier: style/claims, test, test-driver, abi-interop, zir parity, emitter diff (x86), fuzz 40 seeds, verify-ir corpus, type-tag, torture subset, package-neon, ILP32 + five-ISA differential at one opt level. Heavy suites (NEON/SVE/RVV/AVX-512 full, header coverage, verify-ir mutation, cross emitter-diff) run nightly (`nightly.yml`) and path-filtered on push/PR (`heavy.yml`, paths = isa/ir/opt/linker/parser/lexer/semantic/core/include/test/isa_qemu/tools/verify/Makefile). Nightly also runs five-ISA at both opt levels, full fuzz, and the previously ungated suites (test-san, baremetal, linker, lto/pgo, pe/macho, c23, preproc, asm, project-diff, smoke lua/suckless/nginx, isa128, dlfcn-isa). Self-host is weekly (`weekly.yml`). All workflows run with `ZC_GATE_CACHE=off`.
     Affected catching gates are selected from the claim `touch` globs / changed paths (linker -> `test-baremetal`, parser/semantic -> diag battery, preprocessor -> `test-preproc`, ISA -> `test-isa-qemu`, optimizer/SIMD -> `test-opt`); sprint-specific gates beyond the map still run by hand and are recorded in the ledger.
   - **Shard wide gate boards from the start.** Run independent cross-reference builds, QEMU ISA runs, and ILP32 checks on separate workers rather than putting the whole board on one sandbox. Worker CPU speed can vary. Pin the toolchain and reference versions for each target, use the same candidate tree across shards, and combine commands and results in one checkpoint ledger. Wait for every required shard to pass before taking the landing slot.
6. **Checkpoint after every verified gate milestone.** Send the patch and ledger to durable storage outside the sandbox. Record the base commit SHA, patch SHA-256, toolchain versions, completed gate commands and results, and the next unfinished gate. Verify the base and checksum on recovery and record any gate that needs a rerun.
7. **Parallelize the work; serialize landings.** The maintainer's own agents use the direct-to-`main` queue, not PRs. Follow the [commit conventions](#7-patch-conventions-and-run-limits). In your slot, fetch, reconfirm the sprint number, rebase onto the latest `origin/main`, and rerun the applicable gates. The landing commit deletes your `in-flight/NNN.md` and regenerates `IN-FLIGHT.md` in the same commit as code, OKF, and CHANGELOG — no separate board-close commit. Push the authorized change fast-forward on green, verify the remote, then send the patch File with the landed commit and base. No force-push to keep a slot. If a second independent human joins, their changes and their fleet's come through reviewed PRs with green CI. Protect `main` and use a merge queue then, not in the current setup.
   - The [landing lease](docs/okf/build-and-verification.md#opt-in-landing-queue) is the landing path since the 2026-12-22 cutover: speculative local work and gates proceed in parallel, and the FIFO lease serializes only the final rebase, regate, and push window. Land by explicit SHA with a tree-hash assertion, never `HEAD`. There is no direct-push fallback when the atomic update is rejected. Never test its writes on production refs.
8. **Keep `develop` current.** Rebase `develop` onto `origin/main` at the start of each session and at least daily when active. Land its work on `main` in small, independently gated slices via the same queue, never as one big merge. Reconcile landed slices on `develop`; do not rewrite shared history without approval.

### Coordination flow

```mermaid
flowchart TD
    Streams["Maintainer · maintainer's crew · develop crew<br/>One worktree or sandbox per worker"]
    Streams --> Claim["Publish in-flight/NNN.md claim + generated index"]
    Claim --> Work["Implement and verify in parallel"]
    Work --> Queue["Take the landing lease (FIFO)<br/>Fetch and rebase onto landed main"]
    Queue --> Gates["Run required gates on the rebased tree"]
    Gates -->|Green| Main["Land under lease: delete claim file in product commit, fast-forward main, send patch File"]
    Gates -->|Not green: fix and recheck| Work
    Main -.- Future["If a second independent human joins, their fleet uses PRs<br/>Protect main: review, green CI, and a merge queue"]
```

If `main` moves before a claim or landing push, fetch and recheck rather than force-push. The future PR path does not apply while one maintainer directs all crews.
