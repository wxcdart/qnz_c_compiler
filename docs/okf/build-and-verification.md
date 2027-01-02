---
type: Guide
title: Build, Test & Verification Guide for Agents
description: Practical commands and rules for building ZeroCC, running the 585-test suite, the optimizer sweep, C23 and differential verifiers, testing JIT vs AOT compilation, and running ABI/OKF verifiers.
resource: workflows/build-and-verification
tags: [build, testing, verification, makefile, sret, c23, vla, okf, opt-sweep]
timestamp: 2027-01-02T12:42:19Z
generated: antigravity-agent
verified: engineering-lead
status: active
---

# Build, Test & Verification Guide for Agents

Follow these workflows whenever modifying ZeroCC. This page is the gate
catalogue and mechanics reference; [AGENTS.md](../../AGENTS.md) carries the
change-class-to-gate map and landing rules, the
[c-torture gate](./c-torture-gate.md) page the torture ratchet in detail, and
[IR & register allocation](./ir-and-regalloc.md) /
[IR text format](./ir-text-format.md) the IR the verifier gates check.

## 1. Building ZeroCC

> **Note**: The Makefile target is `make all` or `make build/bin/zerocc`
> (there is no `make build` target). Incremental builds track header
> dependencies automatically via `-MMD -MP`.

```bash
make all                 # compiler binary and all test binaries
make build/bin/zerocc    # only the ZeroCC compiler binary
make rebuild             # full clean rebuild (Makefile change, branch switch)
```

Build mechanics worth knowing:

- The CLI first links with a bootstrap symbol table and regenerates it from
  the result. If the generator rewrites the table, Make compiles the new
  table into its own object before relinking, so embedded-only symbol lookup
  works on the initial build. A generator or relink failure must not leave
  the bootstrap binary at the final path.
- `make test-driver` stages the bundled x86_64 sysroot through
  `sysroot-x86_64` before the archive-search regression; full `make sysroot`
  uses the same x86_64 target and additionally stages RV32. Linux CI runs
  the driver suite before any compiler build, with no `build` directory,
  then verifies `build/bin/zerocc` is up to date and an ordinary build
  leaves the executable untouched; later checks reuse that build.
- Joint 5 mode matrix (Sprint 1469): `tools/verify/driver_mode_matrix.py`
  builds feature probes in every driver mode and fails on any silent
  cell (rc 0, wrong answer); inventory in
  `docs/joint-5-driver-inventory.md`. Needs `make all` first (zero_rt.a).
  Sprint 1474 closed the last silent row: prioritized constructors and
  destructors run in GNU priority order in every ELF mode from the one
  decision site in `driver/elf_constructors.h`
  (`.init_array.NNNNN`/`.fini_array.NNNNN`; JIT runs the same order).
  Sprint 1487: atomic is_128 flag clear (type-tag stderr leak).
  Sprint 1486: weak function alias all non-shared modes.
  Sprint 1485: text/object zc_* helper note with remedy.
  Sprint 1498: note scoped to exact runtime helpers (1485 broke
  header coverage on user zc_* prototypes); unimplemented -f/-m warn,
  -m32 errors.
  Sprint 1484: own-linker custom sections + x86-64 TLS (zerocc-link).
  Sprint 1483: zero_rt `_exit`/`_Exit` (no atexit/fini).
  Sprint 1482: PE startup stub runs ctor/dtor in priority order;
  Mach-O ctor/dtor diagnoses by mode.
  Sprint 1476 wired the matrix into the CI heavy tier
  (`heavy.yml` `driver-matrix` job).
  Sprint 1475 extracted the mode table
  (`driver/driver_mode_table.h`, one row per mode) consumed by
  dispatch and the link pipeline; unsupported features diagnose by
  mode name.
- A link with no `-o` defaults to `a.out` (Sprint 712), link-mode only
  (Sprint 762): `-c`/`-S` derive one output name per input,
  `-E`/`--emit-zir` write to stdout, `--run`/`--run-pe`/`--run-macho`
  execute in-process, so none of those modes may receive a synthetic `-o`.
  The driver gate pins both sides (`c-multi`, `s-multi`,
  `dep-mmd-default`, `link-no-o-aout`).
- `-Wp,-MD,FILE` writes dependencies through the preprocessor, including
  physical system headers. With no driver `-MD`/`-MMD` its default target
  is the source basename with `.o`, not the driver `-o` path; explicit
  `-MT` still wins. `-E -P` is accepted (ZeroCC already omits line markers
  with plain `-E`; both honor `-o`). `-E -dM` prints the final active macro
  definitions (target builtins, `-D`/`-U`, header definitions), suppresses
  ordinary C text, honors `-o`, and adds no assembly input support.
- Sprint 719 split predefined macros, expression operators, constant-value
  primitives, scalar FP initializers and SysV eightbyte classification into
  their own modules; the SIZ001 ceilings were unchanged (see
  [size and structure](../coding_style.md#41-size-and-structure-adopted-by-the-refactor-program-stage-a)).

### Vendored static-musl host toolchain (Sprint 143)

`build/bin/zerocc` and every test binary linking the compiler library are
built fully statically against the vendored musl
(`third_party/vendor/musl/musl-1.2.6`), removing host-glibc runtime
dependencies (`ldd build/bin/zerocc` reports "not a dynamic executable").

- `tools/musl_host_toolchain.sh` builds static `libc.a` into `build/musl/`
  and emits the `build/bin/musl-gcc` specs wrapper.
- Link flags: `-static -no-pie -Wl,--whole-archive $(MUSL_LIBC)
  -Wl,--no-whole-archive`; `--whole-archive` retains the full libc symbol
  set (`printf`, `sin`, `malloc`, …) in `.symtab` for JIT user programs.
- Musl's static `dlopen`/`dlsym`/`dlclose`/`dlerror` stubs are stripped
  from `libc.a`; `zero_rt/dlfcn/dlfcn.c` implements them via
  `/proc/self/exe` ELF symbol-table inspection.
- JIT external calls: x86 emits `call rel32` with a relocation; at
  finalization near targets (≤2 GB) are patched directly and far targets
  (the usual in-process layout, host libc ~128 GB from the JIT page) are
  re-aimed at a detour trampoline in a pool inside the same RX mapping
  (`ff 25 00 00 00 00` + 8-byte absolute target), so in-process tests need
  no special flag. `comp->jit.mode = 1` before `zero_cc_compile_c99`
  instead emits the 11-byte absolute form (`mov r11, imm64; call *r11`,
  `is_abs_call`), which the CLI `--run` path uses. Undefined externals and
  pool exhaustion remain clean compile errors.

### Opt-in native CMake toolchain (Sprint 703)

`tools/toolchain/zerocc.cmake` locates `zerocc` on `PATH` or accepts an
absolute `ZEROCC_EXECUTABLE` path and passes it into `try_compile`. Its
C-only rules map C99, C11 and C23 to driver dialect flags and use `-MMD`
for project header tracking; they neither advertise granular GNU features
nor alter the compiler ID or predefined macros. C17 remains a driver alias
with the C11 macro value. The sources under `test/cmake/src/` belong to
this stand-alone smoke, not the host-GCC `test/*/*.c` gate:

```sh
cmake -S test/cmake -B build/cmake-smoke \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/tools/toolchain/zerocc.cmake" \
  -DZEROCC_EXECUTABLE="$PWD/build/bin/zerocc"
cmake --build build/cmake-smoke
ctest --test-dir build/cmake-smoke --output-on-failure
```

PIC/shared status: Joint 10 is implemented. One address-materialization
classification (`ZcAddrMatClass`) is consumed by the optimizer and both
emitters; ELF `-fPIC`/`-fPIE`/`-shared`/`-pie`, Initial-Exec and
Global-Dynamic TLS, a hidden-by-default PIC `zero_rt`, own-linker `ET_DYN`
output, and AArch32 PIC (Joint 10.5) are covered by `make test-pic` (see the
gate catalogue below). The top-level `README.md` is the short front door:
it states capabilities and evidence labels and links here, to
`docs/ARCHITECTURE.md`, and to the target plans for detail, rather than
restating gate lists or per-sprint status.

Readability (Sprint 1221, Walter): folded into the existing joints, no
readability joint. Standing rules: split-on-touch under the file-size
ceiling (SIZ001 baseline only ratchets down), file-header contracts naming
the decision a large file owns, and generated tables over hand-written
repetition (Joint 4 header declaration tables next). Board at the same
refresh: Joint 3 complete at `eae74ea3`, Joint 4 the active front, Joint 10
holds PIC-lite, Sprint 1216 landed native ILP32 `va_list`.

Coding style guide (Sprint 1294): `docs/coding_style.md` audited against
current practice (last touched Sprint 1031) and refreshed — directory
layout, readability standing rules, gate-scope table summary, claim-file /
landing-lease / commit discipline, and the vendored-dependency
README + update-script rules. `AGENTS.md` remains the operative contract
where the two overlap.

Joint-hardening plan review (Sprint 1296): external critique verified
against main and folded into `docs/joint_hardening_plan.md` — Joint 12
(aggregate value representation, address-form vs word-form) and Joint 13
(raw/text emitter decision parity, shared decision layer, not an MCInst
rewrite) added unassigned/inventory-first; closure rule recorded (a joint
closes on an enforced invariant/single-consumer contract, not an empty
queue — the Joint 1/2 → Joint 11 lesson); Joint 11 Slice B/C sequenced
before further ABI point fixes, with a canonical type view (one input
over the `ZeroCCType`/`TypeInfo` dual representation) as Slice C's
prerequisite; Joint 6's minimal binding/visibility slice named as the
Joint 10 stage 1 unblock; Joint 9 parked claims (1066–1073, 1075) expire
2026-12-30 with the renew/unpark/release decision recorded, not taken.

### Stale-build guard

`main()` (src/main.c) runs a layout check before anything else:
`zero_cc_ast_node_size() != sizeof(ZeroCCASTNode)`.
`zero_cc_ast_node_size` (declared in `src/zero_cc/parser/parser.h`,
defined in `src/zero_cc/parser/parser.c`) returns the size compiled into
the `parser` object, which `main` compares against its own `sizeof`. A
mismatch means an object was built against an older AST-node layout and
would corrupt the AST at runtime, so the binary aborts with a "stale build
objects" message. **Any change to the `ZeroCCASTNode` struct layout
(adding/removing/reordering fields) requires `make clean &&
make build/bin/zerocc`** — an incremental build recompiling only some
objects leaves the mismatch in place.

### Stale binaries after branch switches / worktree jumps

`make build/bin/zerocc` rebuilds only when prerequisites are newer than
the binary; it does **not** detect that the binary was built from a
*different branch's* source. Worktree hopping (rebuild in A, run
`./build/bin/zerocc` from B whose source lacks the edits), branch switches
and rebases all leave a newer-than-source stale binary, so you see
pre-edit behavior or old bugs. **After switching branches or jumping
between worktrees, run `make rebuild`** (cheap, ~8–10 s) before trusting
`./build/bin/zerocc` output:

```bash
make rebuild       # after git checkout / pull --rebase / worktree move
make test-san      # then re-verify against the fresh binary
```

Header dependencies are tracked correctly via GCC `-MMD -MP` `.d` files,
so ordinary incremental edits within one branch are safe; the stale-binary
class is purely a binary-vs-source-branch mismatch.

### Project-header include convention

All project headers are included **relative to the include roots
`-Isrc -Iinclude`** (normalized Sprint 42): `src/zero_cc/core/core.h` as
`#include "zero_cc/core/core.h"`, `include/zero_cc.h` as
`#include "zero_cc.h"`. Do **not** use `../`-parent-relative or
bare-sibling forms for project headers. System/external headers keep the
angled form. Two dormant freestanding placeholders are exempt:
`"zero_elf.h"` (elf_emitter.h `#else` branch) and
`"zero_posix_baremetal.h"` (posix_libc.h, `ZERO_NOLIBC`/`ZERO_FREESTANDING`
guard), both referencing headers not yet created.

- **Include order** (new/touched files): sibling header first, then system
  (`<...>`), then project (`"zero_cc/..."`). The existing tree is mixed;
  untouched files are not churned.
- **Why `include/` is flat**: `threads.h` emulates the *system*
  `<threads.h>` and must resolve as a bare root name for test binaries
  compiled with host gcc + `-Iinclude`; `zero_cc.h` is a single-file
  umbrella API, and the collision risk a subdirectory guards against only
  materializes when multiple projects share an include path. **Revisit
  trigger:** a second public header family (e.g. the `zero_rt` runtime
  API) → migrate to `include/zero_cc/` + `include/zero_rt/` in one step,
  keeping a `zero_cc.h` shim. Full reference: `docs/coding_style.md`.

### Developer tooling & verification prerequisites

| Category | Tools & minimum versions | Role |
|---|---|---|
| **Core build** | `make` 4.0+, host `gcc` ≥13 (or Clang ≥14), `python3` 3.8+, `git` | Compiler, `zero_rt`, harnesses, orchestration scripts |
| **Dialect conformance** | `gcc-15` (15.0+); `gcc-14`/`gcc-13` for baseline probes | Differential verification (`-std=gnu23`, `c23`, `c11`, `c99`, `gnu89`) via `make test-c23`, diagnostics; overridable via `C23_GCC`. `make test-torture` and `make test-avx512` hard-require a `gcc-15` reference |
| **Host sanitizers** | **GCC 14.4+** (`make asan HOST_GCC=/path/to/gcc`) | Instrumented host compiler only — GCC 14.3 failed some host-built AVX-512 FP16 fixtures under ASan; 14.4 passes. Normal build and differential references are unaffected |
| **Cross-ISA emulation** | `qemu-user-static` 8.0+ (x86-64 gate needs F16C: QEMU 8.2.2 and 10.0.13 verified, 6.2 SIGILLs — Sprint 880), `aarch64-linux-gnu-gcc`, `riscv64-linux-gnu-gcc` | User-mode emulation for cross-ISA gates (`make test-isa128`, `test-isa-qemu`) |
| **AVX-512 EVEX gate** | `make test-avx512` (`tools/verify/avx512_diff.py`) | Diffs raw EVEX object (`zerocc -c`) vs GNU-as `-S` objdump over `test/jit/avx512_*.c` × 4 `-O` levels, rejects `(bad)` decodes, enforces a mnemonic floor; hardware execution only on `avx512f` hosts, skipped per-test for `avx512fp16` sources the host cannot run |
| **Static musl references** | `musl-gcc-<arch>` in `~/.local/bin`, via `tools/toolchain/setup_musl_cross.sh` | Static reference binaries for `make test-isa-qemu`; x86_64 wrapper wraps `gcc-15` (Sprint 142), cross wrappers wrap the installed cross gcc (riscv32 is `ilp32d` only (1543) and uses `rv32imafdc/ilp32d/libgcc.a` from `gcc-riscv64-unknown-elf`; its libatomic is built from pinned GCC source fetched from a mirror list, 1357) |
| **Vendored musl update** | `tools/toolchain/update_musl.sh --version <x.y.z> --sha256 <hex>` (Sprint 1229) | Checksum-verified (fail-closed) replacement of `third_party/vendor/musl/musl-<version>`, header-diff report vs the Joint 4 ledger, functional reference rewrite, riscv32 prefix rebuild; `--dry-run` changes nothing |
| **Vendored dep updates** | `tools/toolchain/update_{bearssl,quickjs,ryu,c_torture,gcc_dg}.sh` (Sprint 1271) | Same checksum-verified (fail-closed) deliberate-update pattern as musl for the remaining `third_party/vendor/` trees, each documented by its `README.md`: BearSSL 0.6 and QuickJS-NG 0.16.2 smoke corpora, c-torture at gcc-mirror `442eb35f`, gcc.dg (six live cases included by c-torture wrappers; Sprint 1293) and Ryu snapshots with version not recorded in-tree. Corpora upgrades change the test and require their own sprint with smoke/baseline re-verification; Ryu is a zero_rt runtime dependency. `--dry-run` changes nothing |
| **Workflow** | `tmux` (or plain `nohup` background job) | Supervising long gates (`make test-torture`) without shell timeouts |
| **Inspection** | `gdb` 15+, `valgrind`, `perf` | JIT disassembly, stack frames, `--profile-opts` timing. For JIT/AOT crashes use `tools/analysis/pytrace.py`, not gdb (AGENTS.md) |

Reference-compiler policy: the primary reference tracks the **latest
stable GCC with complete support for the highest ratified C standard**
(currently GCC 15 for C23; see the
[GCC C status page](https://gcc.gnu.org/projects/c-status.html)).
Experimental support (e.g. GCC 16 C2y) is never the primary reference; at
most an optional informational probe. A host gcc without `_Float16` or
`__bf16` support cannot build `zero_rt` — put a newer gcc first in `PATH`.

## 2. CI vs nightly, and ratchet rules

- **Heavy and nightly cross-emitter checks:** The `coverage-mutation-emitter`
  job installs the GNU AArch64, ARM hard-float, and RISC-V cross compilers
  alongside QEMU. The gate checks for those tools before comparing raw AOT
  with text emission over AArch64, AArch32, RV64, and RV32. It does not
  reuse tooling installed in the separate SIMD or regular CI jobs.
  Nightly provisioning (Sprint 1104): that job also builds the static
  musl reference wrappers (`setup_musl_cross.sh`, as in `ilp32-fuzz`)
  before its five-ISA QEMU differential, and `ungated-suites` installs
  `gcc-aarch64-linux-gnu`/`gcc-riscv64-linux-gnu` for the `test-san`
  cross sweep; both were missing and failed nightly run 51362177489
  on infrastructure, not code. Sprint 1199 completed the
  `ungated-suites` side after run 51609017469 (726 ok / 144 FAIL, all
  provisioning): cross compilers alone cannot static-link without
  `libc6-dev-arm64-cross`/`libc6-dev-riscv64-cross` (crt1.o), and the
  riscv32 asm sweep needs the RV32 musl prefix built by
  `setup_musl_cross.sh` and exported as `ZC_RV32_MUSL`
  (`gcc-riscv64-unknown-elf` supplies its rv32 libgcc.a).

- **Per-push/PR CI** (`.github/workflows/ci.yml`): style check,
  `make test-opcode-table`, cold driver regression + no-op rebuild check,
  header coverage, warning-only gnu23 probe (non-blocking, Sprint 528;
  project std remains gnu17), `make test`, ABI interop, ZIR parity,
  emitter diff, 120-seed differential fuzz, optimizer sweep, IR verifier
  scan + corpus/mutation fuzz, strict full-corpus type-tag gate, c-torture
  CI subset + runperf size gate, NEON/SVE/RVV QEMU gates, AVX-512 gate,
  installed-package NEON gate; cross job: ILP32 fuzz smoke (80 cases),
  full-corpus strict five-ISA QEMU at -O2 plus loop-idiom pair at -O3,
  cross emitter diff.
- **Main-branch push CI ignores `*.md`-only changes** (Sprint 615); a push
  including a non-Markdown path still runs CI. PR CI, nightly and release
  triggers are unchanged. Run `make test-opcode-table` locally for
  README-only changes too: it validates the opcode registries and the
  generated README IR counts (refresh with
  `python3 tools/verify/readme_ir_counts.py --write` after a registry
  change). `python3 tools/verify/backend_matrix.py --write` refreshes
  backend wiring/evidence docs; `make test-backend-capability` is the RV64
  VSETVLI pilot (initialized RV64 slots, x86-64/AArch64 negatives, raw/text
  codegen, QEMU at VLEN 128; needs RVV 1.0 QEMU + RV64 GNU cross tools and
  fails if absent). The README lists coverage, not current-revision
  results or native Windows/macOS execution claims.
- **Nightly heavy tier** (Sprint 533, `.github/workflows/nightly.yml`,
  07:17 UTC + `workflow_dispatch`): full c-torture, 500-seed rotating
  differential fuzz, rotating-seed ILP32 fuzz (`--n 40`, 400 cases), and
  (Sprint 733) a separate Intel SDE AVX-512 job. No `continue-on-error`
  anywhere — a red nightly is a real gate failure; failing cases/seeds are
  in the log/step summary, repro logs uploaded (30-day retention). Not in
  this tier: self-host, Windows/macOS execution. Scheduled workflows run
  only from the default branch (job timeouts: torture 240 min, fuzz
  120 min).
- **Header coverage (Sprint 1145)**: `make test-header-coverage` checks
  x86-64 installed and default virtual routes against the separately
  built host musl header copy. Default GNU11/GNU23 probes ratchet exact
  unresolved names, separate from the reasoned exclusions. Run
  `python3 tools/verify/header_coverage.py --strict-default` with the same
  build/reference settings to fail on all remaining default gaps. An
  implicit-function warning is not proof of coverage even on exit zero.
- **Ratchets**: torture, preproc, fuzz, diag and perf gates compare
  against a checked-in `baseline.json`. A regression (new failure, lost
  diagnostic category, dropped error count, previously-rejected file
  compiling silently, value over budget × tolerance) fails; an improvement
  is reported and re-recorded only deliberately (`--update-baseline` after
  an intentional change). Workflows never regenerate a baseline. Failing
  fuzz seeds persist as `test/fuzz/seed_<seed>.c`. The runperf code-size
  ceiling (`test/runperf/ci_ceiling.json`) is separate from the Sprint 467
  baseline (`test/runperf/baseline.json`): keep the 467 recovery target
  even when an approved ceiling changes, and never gate on wall time.
- **Skips are counted, never silent**: ABI-interop scenarios needing a CPU
  feature or decimal float the host lacks print `[skip]` with the reason;
  cross-emitter and isa-qemu skips print individually and count by reason;
  type-tag `--ci` skips are always 0. A one-time landing exception does
  not turn an incomplete gate into a pass (Sprint 722, SQLite JIT).
- **Long gates**: background `make test-torture` (tmux if present, else
  `nohup … &`), poll the log/`DONE` sentinel, never rebuild
  `build/bin/zerocc` while a gate execs it, and interpret torture results
  by diffing `test/torture/last_run.json` against the baseline, never from
  a truncated log tail (AGENTS.md).

## 3. Running the test suite

```bash
# Run all 585 tests (41 unit, 17 semantic, 38 abi, 479 jit, 10 asm)
make test
make test-unit; make test-semantic; make test-abi; make test-jit
make asan-semantic   # ASan+UBSan semantic harnesses (LeakSanitizer-clean)
make asan            # full suite under ASan+UBSan+LeakSanitizer (GCC 14.4+)
```

`make test` builds test binaries with host `gcc`, so it does **not**
exercise zerocc's optimizer or codegen (see `make test-opt` below).
`make asan` rebuilds the compiler itself instrumented; every in-process
compile is destroyed via `zero_cc_compiler_free`, so it also catches new
per-compile leaks (instance-teardown frees, pool-resident arrays, the
struct/union member-array ownership registry, LICM work tables — Sprint
122 closed the last leak classes). Fixture-portability notes: the
sanitizer atomic fixture uses GCC generic builtins on the glibc host and
ZeroCC's header under zerocc (Sprint 551); decimal fixtures route through
`ZC_DFP_TEST_CC` with static-musl specs so ordinary native builds need no
DFP-capable default compiler (Sprints 547, 819); `@file` response-file
buffers are owned through compilation and released on normal and early
exits (Sprint 540). Later ASan-coverage fixtures (Sprints 544, 545, 552,
919, 921) keep their regressions in the instrumented suite without
sanitizer skips or flag changes.

### Verifying individual C files directly

`build/test/abi/*` binaries are compiled by host `$(CC)`; `test/jit/*`
runs `./build/bin/zerocc`. **Always verify parser/IR/ABI changes directly
with `./build/bin/zerocc` in both AOT and JIT modes**:

```bash
./build/bin/zerocc test/abi/struct_return_funcptr.c -o /tmp/test_bin && /tmp/test_bin
./build/bin/zerocc --run test/abi/struct_return_funcptr.c
./build/bin/zerocc -S test/abi/struct_return_funcptr.c -o /tmp/test.s   # or -dump-ir / -dump-cfg
```

## 4. Gate catalogue

Run the gates matching what you touched (AGENTS.md §6). Mechanics and
ratchets for the load-bearing gates follow the tables.

**Optimizer / IR / sanitizer**

| Gate | What it proves |
|---|---|
| `make test-opt` | Every standalone test at -O0..-O3 via zerocc itself, JIT + AOT, vs -O0 baseline. **Required after any optimizer/LICM/mem2reg/DCE/CSE/copy-prop/regalloc change**; -O1 alone is insufficient |
| `make test-opt-contracts` | Joint 14 differential optimizer memory/trap, alias & strict-FP gate (`tools/verify/opt_contracts_diff.py`, Sprints 1490/1501): runs targeted contract corpus vs `gcc -O2` across ZeroCC `-O0..-O3` (AOT + JIT); auto-selected by `gate_select.py` for `src/zero_cc/opt/*` and `src/zero_cc/simd/*` and run in per-push CI |
| `make test-san` | `-fsanitize=undefined` flag-ON soundness: `san_ok_*` never false-trap (flag on and off), `san_trap_*` SIGILL (rc 132) at every level/mode, cross-ISA qemu smoke. Required after `OP_OVF_TRAP`/extend changes; see [sanitizer roadmap](./sanitizer-roadmap.md) |
| `make test-verify-ir` (+ corpus/mutation) | IR verifier scan, strict AOT corpus (`verify_ir_scan.py --mode aot`, incl. `test/isa_qemu/89_fib_one_edge.c`, `90_scalar_reduce.c` at O0/O2/O3 — Sprint 665; custom glob keeps its own selection); `--jobs` parallel, 180 s/compile timeout (Sprint 528) |
| `type_tag_verifier.py --ci --jobs 4` | Strict full-corpus type-tag gate (Sprint 534, §5) |
| `make test-opcode-table`, `test-zir-parity`, `test-zir-python` | Opcode registries + README counts; ZIR round-trip/C parity (Sprint 639); Python builder freshness (Sprint 640). See [IR text format](./ir-text-format.md) |
| `make test-perf` | Ratcheted compile-time budgets (§5) |
| runperf size gate | Nine x86-64 -O2 checksums + `ci_ceiling.json` text ceilings; never wall time (§5) |
| `make test-loop-unroll`, `cfg_verifier.py --verify-all` | Loop-unroll checks; CFG layer vs independent Python recomputation (tiling, pred/succ, reachability, dominators) |

**Differential / conformance** (reference gcc-15 unless noted)

| Gate | What it proves |
|---|---|
| `make test-torture` | GCC c-torture, 3,940 vendored tests vs `test/torture/baseline.json` (PASS 3,813 at nightly introduction). Per-PR: pinned 20-test `--ci-subset`, full -O/JIT/AOT matrix, cannot update baseline. See [c-torture gate](./c-torture-gate.md) |
| `make test-c23` | C23 feature cases at -O0..-O3 JIT+AOT vs reference gcc (`C23_GCC`, else gcc-15/14/gcc) with matching `-std`; negative cases check accept/reject agreement (Sprint 134) |
| `make test-preproc` | `zerocc -E` vs `gcc -E` (pinned `-std=gnu11`, `PREPROC_GCC`), normalized diff, ratcheted (Sprint 176, §5). **Mandatory after preprocessor changes** |
| `make test-fuzz` | Seeded self-checking random C vs gcc (`FUZZ_GCC`, `-std=gnu11 -O2`), -O0 AOT+JIT, 120 seeds default, ratcheted (Sprint 177, §5) |
| `make test-asm` | `test/asm/*.c` on AOT text path -O0..-O3, host-gcc assembled/linked, diffed vs `gcc -O2` (Sprint 135) |
| `diag_battery.py` | Diagnostics vs gcc on `test/diag/*.c`, category-ratcheted; run after parser/semantic/diagnostic changes |
| `make test-abi-interop` | Bidirectional zerocc.o ↔ gcc.o linking, gcc control + both directions at -O0/-O1/-O2; ground truth for SysV classification — see [SysV ABI](./abi-sysv-x86_64.md) (§5) |
| `make test-abi-matrix` | Joint 11: one type per boundary (fixed, after registers run out, return, variadic, indirect, callback, nested) on five targets, GCC in both directions plus ZeroCC only, raw and text, O0–O3. `test/abi_interop/abi_matrix_known_wrong.txt` may only shrink: a new failure or a listed row that passes fails the run. Local only until slice H wires it into CI. `--matrix --target T --type NAME --levels N` narrows a run; `--update-ratchet` rewrites the list Hosted: the Heavy workflow's `abi-matrix` job (Sprint 1438) runs it with the pinned toolchains from `tools/toolchain/setup_abi_matrix_cross.sh`, which keeps its own musl outside `build/` (1447). |
| `make test-fuzz-avx512` / `test-avx512-sde` | Seeded AVX-512 intrinsic chains vs native gcc (needs AVX-512 host, skips cleanly otherwise; Sprint 343; IFMA fixture Sprint 661); execution under Intel SDE profiles icl/spr/zen4, nightly since Sprint 733, `--require` there, skips exit 0 locally when SDE absent |
| `python3 tools/c11/test_c11.py`, `tools/vla/test_vla.py` | C11 feature/concurrency suite; C99 VLA + matrix VLA suite |
| `sret_verifier.py`, `struct_abi_verifier.py`, `prologue_epilogue_verifier.py` | sret (>16B return) caller/callee patterns (incl. `--target-all` QEMU cross-check); struct classification; prologue/epilogue shapes on all 5 ISAs |
| `style_check.py`, `okf.py lint && index` | C style/convention checker (errors gate, warnings report, `--fix` for whitespace/EOF newline); OKF frontmatter/links/reachability |

**Cross-ISA / output formats / linker**

| Gate | What it proves |
|---|---|
| `make test-isa-qemu` | Raw binary emitter differential, all 5 ISAs under QEMU vs static-musl reference, strict (§5) |
| `make test-emitter-diff` / `-cross` | JIT vs `-S` text twin (hosted x86, two workers, one level at a time — Sprint 731); raw MC vs text twin on aarch64/aarch32/riscv64/riscv32 (Sprint 562, §5) |
| `make test-isa128` | `__int128`/`__float128` cross-ISA differential vs `gcc-15 -static -O2` (§5) |
| `make test-dlfcn-isa` | In-process dynamic loader (`zero_rt/dlfcn/dynlink.c`) on all 5 ISAs: map, ctors/dtors, `zc_dlsym`/`zc_dladdr`, foreign-arch rejection (Sprint 182) |
| `make test-pic` | Joint 10 Stage 1–4 ELF PIC & `-shared` differential gate (`tools/verify/pic_stage1_diff.py`, 66/66 checks, Sprints 1510, 1512–1517, 1520–1522, 1626 AArch32 PIC macro levels (Joint 10.5a)): x86-64 `readelf` zero `TEXTREL` / zero `R_X86_64_64` in `.text`, raw vs text parity at `-O0..-O3`, Initial-Exec (`R_X86_64_GOTTPOFF`) & General-Dynamic (`R_X86_64_TLSGD` + `__tls_get_addr` `dlopen`) multi-thread `pthread` `.so` differential, `-fvisibility=hidden`, `zero_rt_pic.a` / `libzero_rt.so` hidden/no-libc-interposition policy, `-fPIE` copy-reloc avoidance, `LD_PRELOAD` `-fsemantic-interposition` differential vs `gcc -shared -fPIC -fsemantic-interposition`, AArch64 (`ADR_GOT_PAGE`) + RISC-V 64/32 (`GOT_HI20`/`CALL_PLT`) raw-vs-text reloc parity + QEMU `.so` execution, hermetic own-linker x86-64 `ET_DYN` (`.dynsym`/`.gnu.hash`/`.got`/`.plt`/`JUMP_SLOT`/`DT_NEEDED`/`DT_SONAME`, `-shared --zerocc-link`, empty-`PATH` build, glibc + `dynlink.c` + host-`gcc` callback link), and driver flag contracts; auto-selected by `gate_select.py` for `addr_mat.h` and `pic_stage1_diff.py` |
| `make test-simd` | Vector corpora + AVX-512 + NEON/SVE/RVV QEMU gates (several minutes); required for vectorizer/SLP/loop work |
| `make test-linker` / `test-baremetal` | Own-linker differential (`--zerocc-link` static ET_EXEC vs `gcc -no-pie`, far-rel32 thunk pool, static-PIE `--zerocc-link-pie`; see [own linker](./own-linker.md)); linker-script LMA/VMA, boundary symbols, freestanding env, capacity overflow on all ISAs |
| `make test-lto` / `test-pgo` | Cross-TU LTO (`-flto`, Fat-LTO `.zc.lto`, archives, DCE, inlining, struct ABI; Sprints 243) and PGO (`-fprofile-generate/use`, hot/cold inlining budgets, multi-TU profiles; Sprint 244). Native non-LTO `--run -v` shows per-input compile/merge boundaries; `type-tag check:` warnings keep counters and name TU/function |
| `make test-pe` / `test-macho` | Windows PE32+ `.exe`/`.dll`/`.obj` and Mach-O 64-bit executable/dylib/object output batteries, -O0..-O3, `objdump`/`file` cross-checked (Sprints 246/249, 251). Output-format checks, **not** native execution; native evidence is separate CI: Win64 unwind on `windows-2025` (Sprint 917) and Darwin smoke fixtures on `macos-15-intel` (Sprint 1608, `test/abi_interop/darwin_native/run.py`) |
| `make test-sysroot`, `test-release-neon`, `test-release-math`, `test-no-toolchain` | Relocated bundled-musl sysroot with empty PATH (POSIX headers, pthread, math coverage matrix 183/183, 66/66, 11/11 — Sprint 652); installed-artifact NEON/math gates; GNU cross-link interop stays a separate check |

**OpenSSH local build probe (1052).** Unmodified [OpenSSH Portable 10.6p2](https://www.openssh.com/releasenotes.html#10.6p2), source SHA-256 `9ae44872090cf2f06b3cf9ff147e7f16f309671340763ed2f99248398ae29d5b`, completed configure and the full `make` with the Sprint 1061 ZeroCC compiler (`2ba2d43b`) and a GCC/musl reference. Both x86-64 lanes used `-O2`, static linkage, the same Linux UAPI include paths and the same prebuilt static OpenSSL 3.5.10 and zlib 1.4 archives. The prior compiler blockers were fixed separately (1054–1058 and 1061).

`ssh -V` matched exactly. A controlled `ssh -G -F` fixture matched on host, hostname, user, port and connection attempts. Direct local `sftp -D` uploads and downloads preserved a 67-byte fixture in all four GCC/ZeroCC client and server pairings. This was a local build and file-transfer check, not a network SSH session, authentication test or security assessment. It is recorded evidence, not a new CI gate.

**Joint 3 initializer matrix (1062).** `python3 tools/verify/initializer_diff.py` generates declaration siblings by form and scope, then checks GCC, JIT, raw AOT and text AOT at `-O0` through `-O3`. Strict is the default; `--allow-known` is for matching the exact measured migration baseline and rejects stale entries. See the [initializer inventory](../joint-3-initializer-inventory.md) for producer and consumer coverage.

**Projects, smoke, self-host**

| Gate | What it proves |
|---|---|
| `make test-project-diff` / `test-project-runs` | cJSON/zlib/sqlite3.c compile at -O0/-O2 vs host-gcc acceptance; each project's own test program built by both compilers, stdout/stderr/bytes diffed (26 AOT cases, 52 with `--jit`; missing/duplicate/timeout/nonzero are named failures, skips need documented reason — none defined; Sprints 124, 250, 722–723) |
| Pinned smoke gates | QuickJS-NG 0.16.2 (696), BearSSL 0.6 (709), bzip2 1.0.8 (711), XZ 5.6.4 + Zstandard 1.5.7 (712), Lua 5.4.9 (778), suckless sbase/ubase 0.1 (780), nginx 1.28.3 (781), OpenSSL 3.5.10 LTS (1043; `linux-x86_64 no-shared no-asm no-tests no-docs no-engine no-module` — engines need kernel UAPI headers musl lacks, ELF `-shared` provider modules are not implemented so providers build statically; version/SHA-256/SHA3-256/HMAC-SHA256/AES-256-CBC known-vector smoke), plus cares/expat/jansson/libffi/libmpdec/libpng/libusb/libuuid/libuv/libxml2/lz4/mbedtls/ncurses/readline targets: build with `--bundled-sysroot` at the stated -O levels, run deterministic checks, exact-stdout compared. Known exception recorded in-tree: zstd -O2 skipped for a pre-existing -O2 codegen SIGSEGV |
| `make audit-self-host`, `test-self-host`, `test-self-host-ownlink` | Stage-1 TUs compiled by zerocc `-c` without linking (backend `.c` fragments compile through parent units; objects keep repo-relative paths); 3-stage fixed-point bootstrap; same linked by the own linker (Sprint 184) |
| Offline SQLite JIT evidence | `sqlite_jit_evidence.py` validates existing artifacts only (exactly one `sqlite --version [jit]` record, full SHA, trusted oracle file); malformed/simulated/mismatched records exit 1; launches nothing, is not wired into and does not replace the project gate (Sprint 726) |

## 5. Gate mechanics that bite

### Shared pass tickets (opt-in)

Sprint 1019 adds shared reuse for the eight structural Python checks inside
`make test-opcode-table`. Default Makefile callers are unchanged. On a reviewed
Linux host with a clean committed checkout and a Git remote you trust to write
pass evidence, opt in explicitly:

```sh
ZC_GATE_CACHE=shared ZC_GATE_RUNNER=lane-id \
  python3 tools/verify/gate_cache.py run --gate opcode-table -- make test-opcode-table
```

`ZC_GATE_CACHE_REMOTE` defaults to `origin`. Use a non-sensitive runner label.
`CI` and `ZC_GATE_CACHE=off` disable both reuse and publication. A ticket is
trusted-writer evidence, not a signature or proof that arbitrary remote writers
ran the gate. Never point shared mode at an untrusted remote.

The cache fixture clears inherited `CI` and `ZC_GATE_CACHE` for its local
cache cases, then checks that each bypass works on its own. The CI case
checks that a warm cache neither skips the command nor changes on disk.
This fixture does not change the hosted workflow policy.

Each key binds the audited Makefile, actual effective recipe, reviewed Python
sources and transitive imports, source/fixture bytes and path membership, host,
interpreter, standard library and native toolchain libraries. A miss runs a
snapshot of that sub-gate's exact tracked inputs in a temporary directory.
Different Git trees can share the same input key; one input change does not
invalidate unrelated sub-gates. A changed recipe or checker needs re-audit, not
merely a fresh digest. Tracked edits, an unreviewed host, unsupported flags,
missing files or an unproven closure cause an uncached canonical gate run.

Tickets live at `refs/gatecache/<digest>/<sub-gate>` and are written with a
create-only Git lease after the gate passes. Bad, unavailable or expired tickets
never skip a check. Tickets expire after 21 days; an expired ref remains
immutable until a cache administrator prunes it. No off-by-default deployment
or lane switch is implied by landing the code. Run the cross-clone fixture via
`python3 tools/verify/test_gate_cache.py --shared-fixtures`; it uses a disposable
local bare origin and requires the reviewed Linux Python/Make environment.

**Not covered:** native, driver, sanitizer and optimizer execution gates.
Those gates still run without shared reuse in shared mode. `-MMD` alone does
not establish generated, system-header, linker or runtime dependencies. This
pilot does not change the reduced disjoint regate or exact-tree CI requirements.

### Opt-in landing queue

Sprint 1020 provides `tools/verify/landing_lease.py`; Sprint 1026 adds the
API transport below. Current multi-stream practice adopted the lease at the
2026-12-22 cutover: speculative local work and gates proceed in parallel, the
FIFO lease serializes only the final rebase → regate → push window, and there
is no direct-push fallback when the atomic update is rejected. (The heading
keeps its original "opt-in" name so existing anchors stay valid.) Sprint 1295
records this, the Joints 9–11 / PIC-lite board, and the hardening → aports →
kernel sequencing in the [development plan](../development_plan.md).
Use only one authenticated remote with identical fetch and push destinations.
Custom refs and atomic updates must be supported; there is no non-atomic fallback.

Sprint 1026 adds a GitHub API transport (`--transport api`, token from
`ZC_GITHUB_TOKEN` or `GH_TOKEN`) for lanes whose only write path is the API.
GraphQL `updateRefs` updates the lock ref and `main` in one transaction
fenced by `beforeOid`, the same compare-and-swap as the Git transport's
`push --atomic --force-with-lease`; a stale fence rejects both updates.
Candidate commits upload through the Git Data API with per-commit tree-hash
assertion, so the landed tip's tree is the tested tree even when the API
normalizes commit timestamps into a different commit id. Because
`updateRefs` only accepts commit targets, queue state is a commit whose
tree holds `state.json`; both transports still read the Sprint 1020
bare-blob state. The Git transport converts it under the same CAS; the API
transport converts only an empty queue (delete plus create-only update,
losing at most a racing ticket its owner re-enqueues) and refuses a live
blob queue until a Git lane converts it. A lane still running the
1020 tool fails closed on the converted state until it updates.

The `refs/locks/develop` ref stores a versioned FIFO queue and at most one
lease. Compare-and-swap appends tickets in server-accepted order, not by
comparing participants' clocks. The front ticket can acquire or renew a
bounded lease. An explicit `release --retry` preserves its position and a
subsequent acquisition gets a new fence. A crashed holder's expired lease
is removed on the next eligible state change so the queue can advance.
Waiting tickets expire after two hours; cancel a waiting ticket if leaving
rather than blocking the queue. A CAS conflict is not an acquire or release:
read `status`, reconcile, and retry the same ticket where appropriate.

On a disposable remote, `new-id` generates a local ticket, `status` reads the
queue, and `--enable enqueue TICKET --owner RUNNER --lane LANE` adds the ticket.
`--enable acquire TICKET --seconds 300` returns the current fence and deadline.
After fetching, rebasing, and recording the exact required green gates, use
`--enable land TICKET FENCE --base BASE_SHA --head TESTED_SHA`. The `land`
operation does not run gates or check commit authorship for you. Since
Sprint 1420 it does run the candidate tree's `check_claims.py` (tree +
`base..head` range) before any queue write or push and fails closed, so a
landing the hosted Claims workflow would reject cannot go through the lease
path. It checks the current base and local ancestry, then pushes a normal fast-forward to `main`
and a fresh lease generation in one atomic Git transaction. A concurrently
replaced or deleted lease rejects both updates. Use `renew` before expiry;
if a push response is uncertain, read `status` and `main` before another push.

The default Git server compares ref IDs, not timestamps. Participants need
synchronized clocks; the client refuses to start a push after its deadline,
but it cannot guarantee a server-side wall-clock cutoff for an already in-flight
push. A successor's CAS takeover fences the old owner at the actual ref
transaction. Direct pushes by unadopted lanes bypass the queue; this is a
coordination protocol between trusted writers, not access control.
Adopted lanes have no direct-push fallback: a bypass is a process
violation the CAS cannot prevent, not an allowed path.
The fixture command is `python3 tools/verify/test_landing_lease.py`; it does not
use production refs.

### Outside pull requests

Sprint 1391 adds [`CONTRIBUTING.md`](../../CONTRIBUTING.md), the outside-PR
contract distinct from the maintainer streams' claim/lease path above:
explicit MIT confirmation in the PR description (inbound equals outbound,
third-party code disclosed), no sprint claim by the contributor — the
maintainer assigns the next free sprint number at merge and records it in
the landing commit, changelog, and OKF log — gates by change class with
counts quoted in the PR, and explicit maintainer signoff before merge for
IR (opcode registry, `.zir` format/verifier) and ABI (classification,
placement, calling conventions) changes, where green CI alone is not
sufficient. The README Contributing section is the short form pointing at
it. No branch protection or merge queue is claimed; the maintainer merges.

### Optimizer sweep (`make test-opt`)

`tools/verify/opt_sweep.py` compiles/runs every standalone test at
-O0/-O1/-O2/-O3 with `./build/bin/zerocc`, JIT and AOT, comparing
`(exit code, stdout)` against the -O0 baseline (informational `gcc -O2`
diff when buildable). Two hollow-baseline classes are closed and must stay
closed: a non-zero baseline rc with a building gcc reference triggers an
explicit zerocc compile probe, so a persistent compile failure cannot be
adopted as the stable baseline (Sprint 134); embedding tests (including
`zero_cc.h`) get `-Iinclude -Isrc` and are then **explicitly skipped with
a documented reason** because they cannot link standalone — their real
coverage is `make test` (Sprint 138). Timing/nondeterminism-sensitive
tests are flagged `NONDET`/`skipped`, not hard-failed. Targeted runs:
`opt_sweep.py --only <name>`, `--jit-only`, `--aot-only --no-gcc`,
`--timeout 20 --json`.

**Local Linux x86-64 AOT linking.** The system-link path in `zerocc`
invokes the first `gcc` on `PATH`. Use a host-native GCC driver whose
startup files and libraries (including `libm`) match the host loader and
glibc. Keep the pinned Bootlin GCC 15.3 reference separate: `--gcc` selects
the reference build, not the ZeroCC link driver. For an already built
`zerocc`, if `/usr/bin/gcc` is the compatible driver:

```sh
BOOTLIN_GCC=/absolute/path/to/bootlin/bin/x86_64-linux-gcc
PATH="/usr/bin:$PATH" python3 tools/verify/opt_sweep.py --gcc "$BOOTLIN_GCC"
```

If the AOT executable fails before `main` with a version error such as
`GLIBC_2.43 not found`, treat that as a local toolchain setup error, not
an optimizer regression or a passing result. Fix the link driver and
rerun the affected cases. A reference executable that cannot start is
also unavailable as a comparison. This local setup does not change CI.

### Type-tag full-corpus gate (Sprint 534)

CI runs `python3 tools/verify/type_tag_verifier.py --ci --jobs 4` over the
full sweep corpus (test/jit, test/aot, test/licm, test/inline_audit minus
host-API embedding tests, test/san under `-fsanitize=undefined`, plus
pinned isa_qemu/embedding extras; 351 files × -O0/-O2/-O3 at introduction,
replacing the Sprint 487 16-file sample). It cross-checks frontend
semantic type tags against IR side-channel width marks, `OP_OVF_TRAP`
invariants, FP/128-bit and extend ops, `COND_SET`, unsigned division;
reports the I9 unmarked-narrow-op population; checks I10 (complex/vector
address-form temps never dest a scalar FP/128 value op). Strict/fatal:
compile failure, timeout, producer flag/tag mismatch (the in-compiler
`type-tag check:` stderr line, warn-only in the compiler), missing tag
dump, or any I1–I10 violation fails with file/level named; `--ci` skips
are always 0. `--verify-all` keeps exploratory SKIP behavior locally.
Sprint 714 attribution: only surviving operands whose known producer tag
disappeared fail I1/I2; strict mode refuses incomplete snapshots
(`type_tag_verifier_test.py` covers the paths). See
[IR & regalloc](./ir-and-regalloc.md).

### ABI interop and gate-width wiring (Sprint 532)

CI `test` runs `make test-abi-interop` (30 scenarios at introduction;
gcc control + zerocc caller/callee directions at -O0/-O1/-O2) — the oracle
shape that caught the 524/526/527 long-double ABI bugs. CI reference/link
compiler is the runner's system gcc (`ABI_INTEROP_GCC=/usr/bin/gcc`): the
pinned Bootlin gcc 15 is `--disable-decimal-float` and its static glibc is
newer than the runner's. Feature-gated scenarios (avx/avx512f/avx512fp16,
decimal float) print counted `[skip]`s with reasons (Sprint 608: both
`avx512_fp16` and `avx512fp16` host tokens recognized). The cross-ISA
(`ilp32`) job runs the full `test/isa_qemu/` corpus strict at -O2 (header
opt-outs excluded-and-counted, Sprint 542) plus the loop-idiom pair at
-O3; `make test-driver` gates loop-idiom assembly shape on five targets
and native JIT behavior at -O2/-O3 (Sprints 489, 660). ILP32 fuzz smoke:
`ilp32_fuzz.py --seed 1 --n 8 --jobs 4` (80 programs, AArch32+RV32 QEMU);
larger local sweeps remain necessary for shared optimizer work.

### Preprocessor gate (`make test-preproc`, Sprint 176)

`test/preproc/*.c` through `zerocc -E` and `gcc -E` (pinned `-std=gnu11`);
both outputs normalized (line markers and blank lines dropped, inter-token
whitespace collapsed outside literals, `__FILE__` canonicalized) and
diffed line-by-line against `test/preproc/baseline.json` (18 recorded
cases at introduction). gcc-fail/zerocc-succeed **fails** (the corpus must
stay clean under gcc); zerocc-fail/gcc-succeed is a `known-diff` ratchet
that must not grow. Any preprocessor change must pass this gate plus
c-torture. `--update-baseline` only after an intentional improvement.

### Differential fuzz (`make test-fuzz`, Sprint 177)

Seeded random self-checking C from a Python-modeled AST (UB-free by
construction; model and C are two projections of one AST, explicit width
masking, LP64), differential-executed vs reference gcc at -O0 AOT + -O0
JIT (120 seeds default; `--seeds`/`--levels`/`--base-seed` widen). The
model is also the defined-behavior validator: div-by-zero, bad shifts,
signed overflow and OOB raise and discard the case deterministically
(>30% discards = generator bug, exit 2); gcc rejecting generated C is a
generator defect (exit 2), never a green. Ratchet semantics as in §2.
Nightly: 500 seeds at -O0/-O2, base seed = UTC `YYYYMMDD * 1000`
(disjoint ranges nightly, same-night rerun reproduces; `workflow_dispatch`
accepts a `base_seed` override; replay one program with
`--base-seed <absolute-seed> --seeds 1`). Run after lowering/ABI/128-bit
codegen changes. Model fixes from rotating seeds (equal-width unsigned
wins, shift promotion, literal casting, Sprint 605 VLA zeroing, Sprint 915
`__int128` checkpoints) are why the fixed smoke alone is not sufficient.

### Compile-performance and code-size ratchets

`make test-perf` (`tools/verify/perf_budget.py`, Sprint 178) ratchets
compile-time budgets over bench workloads, `synth_large.c`,
`temp_renumber_churn.c`, cJSON, zlib `deflate.c`, the 255k-line
`sqlite3.c` and a pinned 20-file c-torture sample. Per case/level
(default -O0+-O2): wall time (whole `-S` compile) tolerance **50%**
(host wall swings ±50%); per-pass optimizer time via `--profile-opts`
tolerance **max(40%, 3 ms)**; median of 5 runs (7 for churn/sqlite3)
after one warm run. A new pass missing from the baseline fails; a missing
baseline pass counts as 0. Run after parser/lowering/pass/emitter changes.
The runperf size gate verifies all nine x86-64 -O2 checksums and enforces
`test/runperf/ci_ceiling.json` (Sprint 689 ceilings, bytes: copy_loop 783,
fib_calls 202, hash64 257, matmul 1177, qsort_cmp 806, sieve 448,
str_scan 799, struct_update 961, sum_count 1024); it never gates on wall
time, and the Sprint 467 baseline stays as the separate recovery target.
Ceilings move only to measured text for an approved change (Sprints 528,
533, 561, 563, 654, 689).

### Emitter diff gates

Hosted `make test-emitter-diff` links the `-S` text side statically
(`gcc -no-pie -static`, Sprint 298): the Bootlin toolchain's libm tags
symbols at its own glibc version, which the runner's older glibc cannot
satisfy — dynamically linked text binaries died at startup on exactly the
AVX-512/libm tests. The CI opt-sweep step likewise puts a
`gcc -> /usr/bin/gcc` shim first in PATH so AOT binaries and the gcc
reference link against the runner glibc (Sprint 299). Cross gate
`make test-emitter-diff-cross` (Sprint 562) diffs raw MC vs `-S` text twin
on every `test/isa_qemu/*.c` at -O0..-O3 for aarch64/aarch32/riscv64/
riscv32, per-PR in the cross job: text side assembled by cross gcc, then
linked by zerocc's own linker against the same zero_rt as the raw side
(only the emitter differs, no cross libc needed), both run under
qemu-*-static. Skips count by reason (header `isa-skip:` opt-outs,
explicit known-text-gap entries). Before either cross sweep, the GNU
driver builds `tools/verify/qemu_smoke.S` with `-nostdlib` and each
QEMU/CPU environment must print the exact marker and exit zero — failure
is a harness error before any comparison or baseline update; native x86
JIT-vs-text does not use the preflight.

### Cross-ISA raw-emitter gate (`make test-isa-qemu`)

`tools/verify/isa_qemu_diff.py` differential-tests every target ISA's
**raw** binary emitter (the `-o`/`-c` AOT paths route aarch64/riscv
through the text emitter, so only x86-64 raw was exercised before it).
Per test in `test/isa_qemu/` and ISA: static executable via the raw path
(`ZC_RAW_AOT=1` forces raw cross-target; x86-64 raw by default), reference
from a static-musl cross toolchain (`musl-gcc-<arch>`, from
`tools/toolchain/setup_musl_cross.sh`), both run under `qemu-*-static`,
stdout + exit code diffed. A uniform musl-static reference keeps the
baseline consistent across all 5 ISAs; the harness preflights and prints
exactly what is missing plus the setup command. Strict mode subtracts
only fixture-header `isa-skip:` opt-outs from the expected count; every
eligible comparison must pass (Sprint 542). Subsets:
`isa_qemu_diff.py --strict --opt-level 2|3`, `--isa <arch>`;
`python3 -m unittest discover -s test/verify` for runner regressions.

The RISC-V scalar/complex binary128 fixture is self-contained and stays
in the raw corpus. The CI `RISC-V strtold with configured musl` step
packages its two RISC-V musl prefixes with ZeroCC's compiler-support
archive and checks the ISO declaration, binary128 return value and end
pointer through virtual and configured headers at O0–O3. Its own-linker
links do not use the system linker or libgcc. To run one width locally:
`sh test/abi_interop/riscv_strtold_provider/run.sh riscv32 PATH_TO_SYSROOT`.

Toolchain facts: setup builds musl with the system cross gcc
(aarch64/arm/riscv64) and host **`gcc-15`** for x86_64 (Sprint 142,
uniform with c-torture/C23; rebuild with `--ccbin gcc-15`); riscv32 uses
upstream `rv32imafdc/ilp32d/libgcc.a` from `gcc-riscv64-unknown-elf`
(Ubuntu's `gcc-riscv64-linux-gnu` has no RV32 multilib). No cross
`gcc-15` builds exist in the Ubuntu PPA, so cross references stay on the
installed cross toolchain (gcc 13.3): the corpus is C99/C11 +
int128/float128, so the cross reference version is not a constraint.
Bootlin gcc-15.3 cross toolchains were evaluated and deferred (Sprint
142) until the ISA corpora gain C23 cases — that is the adoption trigger.
Prebuilt musl.cc cross toolchains also work rootless (unpack under
`~/musl`, wrapper scripts exec their `*-gcc`; Sprint 353); the runner
sets `QEMU_CPU=rv64,v=true,vlen=128` for riscv64. Since Sprint 157 the
per-arch prefix defaults in-tree (`third_party/vendor/musl-cross/<arch>/`)
and wrappers to `$HOME/.local/bin`; the riscv32 musl tree is committed
but generated `musl-gcc.specs`/`lib/libgcc.a` are untracked machine-local
outputs (Sprint 324), so a fresh clone needs one `--arch riscv32` setup
run — the driver validates `lib/crt1.o` (hard-float) and, for the system
linker, `lib/libgcc.a`, and errors actionably. The driver discovers the RV32 prefix via `$ZC_RV32_MUSL`, else
in-tree relative to the zerocc binary. Provenance, version, license, and
the committed-vs-generated split are documented in
[`third_party/vendor/musl-cross/README.md`](../../third_party/vendor/musl-cross/README.md)
(Sprint 1227). **Strict x86-64 emulator
prerequisite (Sprint 880):** F16C emulation required — QEMU 8.2.2 and
10.0.13 verified, QEMU 6.2 SIGILLs on valid `vcvtph2ps` even with
`QEMU_CPU=max`; upgrade the emulator rather than skipping cases. README
native-result rows are local-run snapshots at an exact commit with digest
recorded ([capture instructions](../results/native/README.md), Sprint
755), not claims about HEAD.

### Cross-ISA `__int128` gate (`make test-isa128`)

`tools/verify/isa128_diff.py` guards the 128-bit (lo,hi) GPR128 and
`__float128` object models: every `test/jit/int128_*.c` at -O0..-O3 in
both AOT paths (raw-binary link and `-S` + cross-assembler; x86-64 links
with `gcc-15`) for x86-64 (native), aarch64 and riscv64 under
`qemu-*-static`, diffed against host `gcc-15 -static -O2` (a wrong
expected constant fails as REF-FAIL). It covers the cross-ISA-only
128-bit bug classes invisible to x86-64-only `make test-opt` (large-offset
scratch clobbers, multiword borrow ordering, spilled MUL128, call-return
high-half, Sprint 110 argument ABI incl. register/stack straddle, Sprint
111 fnptr signatures, Sprint 112 `__float128`). Dependencies (preflighted):
`build/bin/zerocc`, host gcc-15, `qemu-{aarch64,riscv64}-static`,
`aarch64-linux-gnu-gcc`/`riscv64-linux-gnu-gcc`; no musl wrappers. Subset:
`isa128_diff.py --isa aarch64 riscv64 --levels 0 2 --paths asm`.

### Self-host gates

`make audit-self-host` compiles the stage-1 library sources and
`src/main.c` with zerocc `-c` without linking; backend `.c` files
included by those sources compile through their parent units, not as
independent sources. The bootstrap builder additionally compiles host
runtime support and links; builder and fixed-point verifier share the
source inventory, and stage objects keep repository-relative paths so
`semantic/expr.c` and `lowering/expr.c` stay distinct.
`make stage1`/`test-stage1`, `stage2`/`test-stage2`, `test-self-host`
(3-stage bit-identical fixed point) and the `-ownlink` variants
(`self_host_cycle.py [--own-linker]`) complete the ladder (Sprint 184).

### Output-format and feature batteries

- **`make test-pe`** (`pe_tests.py`, Sprints 246/249): PE32+ console `.exe`
  (MZ/DOS stub, `PE\0\0`, `IMAGE_FILE_MACHINE_AMD64`,
  `IMAGE_SUBSYSTEM_WINDOWS_CUI`, image base `0x140000000`), `-shared`
  `.dll` (`IMAGE_FILE_DLL`, `.edata` export directory/address/name/ordinal
  tables, ASCII-sorted names), `-mwindows` GUI subsystem + `WinMain`,
  multi-DLL `.idata` import routing (`KERNEL32.dll`, `msvcrt.dll`, IAT
  jump thunks), section layout/alignment, COFF `.obj`, `objdump`
  cross-check, CLI spellings (`--pe`, `-mpe`, `--target=x86_64-w64-mingw32`,
  `-o *.exe|*.dll`, `-c -o *.obj`), -O0..-O3 sweep.
- **`make test-macho`** (`macho_tests.py`, Sprint 251): `MH_EXECUTE` /
  `MH_DYLIB` / `MH_OBJECT`, `MH_MAGIC_64`, `__PAGEZERO`/`__TEXT`/`__DATA`/
  `__LINKEDIT`, `LC_ID_DYLIB`/`LC_LOAD_DYLINKER`/`LC_LOAD_DYLIB`/`LC_MAIN`,
  `LC_SYMTAB`/`LC_DYSYMTAB` with Darwin underscore symbols, x86-64 and
  ARM64, multi-TU merge, `file` classification, CLI spellings (`--macho`,
  `-mmacho`, `--target=*-apple-darwin`, `.dylib` auto-detection), -O sweep.
  Sprint 1608 adds `LC_UUID` (deterministic, content-derived) and
  `LC_BUILD_VERSION` (minos from `-mmacosx-version-min`, default 11.0)
  checks, plus the `darwin-native` CI job for executing
  `test/abi_interop/darwin_native/` fixtures natively on `macos-15-intel`
  (landed Sprint 1608; a green run is not yet observed, so Darwin native
  execution remains unproven).
- **`make test-lto`** (`lto_tests.py`, Sprint 243): multi-TU AOT and JIT
  at -O0..-O3, separate `-flto -c` Fat-LTO `.zc.lto` sections, archive
  member resolution, cross-TU DCE (dropped symbols checked via `nm`),
  constant propagation/inlining, mixed LTO/non-LTO linking, static symbol
  mangling, struct by-value/return ABI across TU boundaries.
- **`make test-pgo`** (`pgo_tests.py`, Sprint 244): instrumentation and
  profile recording in JIT and AOT, profile-guided optimization -O0..-O3,
  hot inlining budget (250 AST nodes) vs cold suppression, hot loop
  unroll cap, branch frequency/simplification, multi-TU profile
  accumulation, `-fprofile-generate=<path>` / `ZERO_CC_PROFILE_FILE`.
- **`make test-dlfcn-isa`** (Sprint 182): per ISA, a test DSO (internal
  calls, relocated data, ctors/dtors) plus a static-musl runner linked
  with `dynlink.c` under QEMU; verifies map, ctor-before-user-code,
  `zc_dlsym` function/data resolution, `zc_dladdr`, `zc_dlclose`
  unmap+dtors, and `"ELF machine mismatch"` rejection.
- **`make test-linker` / `test-baremetal`**: own-linker objects + `.a`
  archives into static ET_EXEC vs `gcc -no-pie` (target builds `zero_rt.a`
  for stack-protector symbols; far-rel32 detour pool and static-PIE pinned
  by `test/linker/far_thunk.c` / `pie_test.c`); the partial-link GNU
  property fixtures assemble with `-Wa,-mx86-used-note=no` because the
  Bootlin gas injects a USED-property note into every object by default
  (Sprint 1439 — the merge matched GNU ld; the fixture was not hermetic);
  baremetal `-T` scripts,
  LMA/VMA separation, boundary symbols (`_sidata`, `_sdata`, `_edata`,
  `_sbss`, `_ebss`, `_stack_top`), `__STDC_HOSTED__=0`/`__BAREMETAL__=1`,
  capacity-overflow reporting, all 5 ISAs.
- **Cold-tree zero_rt archive** (Sprint 979): AOT links resolve
  compiler-support helpers (`zc_shl128_v`, `zc_ext80_complex_product`,
  AArch32 `zc_shl64`, …) from the per-target `zero_rt*.a` beside the
  compiler binary. A missing archive is no longer silently omitted: a
  failed link (system or own linker) names the expected archive path and
  the remedy (`make all` or the matching `ZERO_RT_*_A`). Gates that
  AOT-link declare the archive dependency (`test-opt`, `test-fuzz`,
  `test-isa-qemu` for all five ISAs), so a cold tree builds it first.
- **AVX-512 fuzz/SDE**: `test-fuzz-avx512` chains 25–50 intrinsics over 14
  vector registers (`FUZZ_FROM`/`FUZZ_TO`/`FUZZ_LEVEL`, default seeds
  1–40 at -O2; needs AVX-512 F/BW/DQ/CD/VL/VBMI/VBMI2/VPOPCNTDQ/BITALG,
  skips exit 0 otherwise, failing sources kept in `build/fuzz-avx512/`,
  not part of `make test`; IFMA fixture Sprint 661 executes only on
  IFMA hosts). `test-avx512-sde` builds with real `-mavx512*` flags and
  runs under Intel SDE profiles `icl`/`spr`/`zen4` (zen4 = Ice Lake model,
  BF16/FP16 tests skipped; SDE via `--sde`/`$SDE`/`$SDE_HOME`/`~/.cache/sde`/
  `build/sde`, absent = skip exit 0, `--require` in nightly;
  `kernel.yama.ptrace_scope=0` on Yama hosts).
- **Pinned smoke specifics**: BearSSL builds all 294 vendored TUs plus
  harness and upstream `testx509`/`testcrypto`; suckless builds every
  sbase tool except `getconf` (absent from the 0.1 tarball) and every
  ubase tool; nginx runs its own `./configure` through a zerocc
  `--bundled-sysroot` wrapper, then `nginx -t` plus loopback HTTP checks;
  Lua adds a `luac` bytecode round-trip; QuickJS-NG runs `lre-test`,
  `api-test`, `function_source`, `qjs -e`, `run-test262`. All exact-stdout
  compared at their stated -O levels.

### In-flight claim gate (`make check-claims`, Sprint 970)

Sprint claims are per-sprint files `in-flight/NNN.md` on `main`
(schema: `in-flight/README.md`); `IN-FLIGHT.md` is a generated index
and closed history is not kept in-tree (landing commit + CHANGELOG +
OKF log). `tools/verify/check_claims.py` (stdlib-only, fixture tests
in `tools/verify/test_check_claims.py`) fails on schema violations,
expired active claims (7-day default expiry; parked claims exempt),
`touch`-glob overlap between active claims without declared
`landing_order`/`after`, generated-index drift, plan-doc prose
restating claim status/expiry (Sprint 1390; plan docs point at
`in-flight/NNN.md` + `IN-FLIGHT.md` instead — parked ratchet rows
and dated history excluded), and — in
`--range A..B` mode — landing commits that do not delete their claim
file or skip a declared `okf_impact` page. CI runs the tree check in
`ci.yml` and the landing-range check in `claims.yml` on every push,
including Markdown-only claim pushes. Gate bundles: `make check-fast`
(style, OKF lint, claims, test-driver), `make check-land` (clean
build, `make test`, test-driver, style, OKF lint, claims). Sprint 970
was claimed under the old hand-edited table, so its migration commit
is the checker's single bootstrap exemption from the deletion rule.

Sprint 1405: gate_select reads claim `touch` globs through
check_claims' frontmatter parser, so inline lists and quoted strings
keep overlap detection; an unparsable claim fails closed.

Sprint 1403: a candidate sitting directly on the current base with no
`ZC_GATE_TESTED_BASE` evidence fails closed to the full gate, because a
rebase hides incoming changes (e.g. a shared header) from every diff and
the selector previously classified on an empty incoming set. Supplying
the original tested base alone restores classification; the inert
carry-over below still requires the full trio.

Sprint 1018 allows compiler gate carry-over only for a proven inert rebase.
Supply the prior green base, head and compiler SHA-256 from the gate ledger
via `ZC_GATE_TESTED_BASE`, `ZC_GATE_TESTED_HEAD`, and
`ZC_GATE_TESTED_COMPILER_SHA` to `make check-land`. Both the incoming base
delta and the entire tested-to-current candidate delta must contain only
regular, non-executable entries on the audited bookkeeping inventory.
The current compiler bytes must also match, the worktree must be clean,
and CI/cache-off cannot use this shortcut. Path disjointness alone still
requires the reduced regate. README and IR/backend docs can feed verification;
unclassified docs and assets do not qualify. Style, OKF lint and claims still run.

Gate-result cache + parallel tests: `make test`/`make test-driver`
run through `tools/verify/gate_cache.py`, keyed by SHA-256 over
code-relevant files (`src/`, `zero_rt/`, `python/`, `test/`, `tools/`,
`Makefile`) + gate + command + toolchain fingerprint. Sprint 1404:
the fingerprint binds Makefile build variables (`CFLAGS`, `LDFLAGS`,
`CC`, `BUILD_DIR`, …) and the built compiler's SHA-256, and excludes
gate-control metadata (`ZC_GATE_TESTED_*`, scope/base, cache plumbing)
so rebase evidence cannot invalidate a result. Markdown and
`in-flight/` changes hit and cite stored counts; only rc=0 runs store.
Cache lives outside the repo (`~/.cache/zerocc-gates`,
`ZC_GATE_CACHE_DIR` overrides, `ZC_GATE_CACHE=off` bypasses — CI
exact-tree runs bypass or use a fresh dir). Fixture:
`tools/verify/test_gate_cache.py` (hit/miss/MD-hit/invalidation).
`test_runner.py --jobs` (env `ZC_TEST_JOBS`, default CPU count) shards
test binaries across threads; driver `check_*` functions shard across
processes with per-function scratch. Both merge results in declaration
order, so counts and failure attribution match the serial run.

## 6. Tool maintenance

Tools live in `tools/` by concern: `verify/` (regression gates),
`analysis/` (codegen inspection: pytrace, riscv_enc_check,
reloc_pair_check, vtable_check, struct/prologue verifiers, …), `okf/`
(okf.py), `toolchain/` (setup scripts), `suites/` (generators), and
`c11/`/`c23/`/`vla/` (dialect suites). When adding/moving/renaming a tool:

1. Place it in the right subpackage; keep it **stdlib-only** (else add to
   `tools/requirements.txt`).
2. Resolve the repo root via `find_repo_root()` from `tools/__init__.py`
   (walks up to `AGENTS.md`/`Makefile`/`docs/okf/index.md`), never
   hardcoded `os.path.dirname` chains:
   ```python
   import sys
   from pathlib import Path
   sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
   from tools import find_repo_root
   ROOT = find_repo_root()
   ```
3. Update all references: `Makefile`, `AGENTS.md`, this page,
   `tools/README.md`, `README.md`, `.agents/skills/*`.
4. Run `python3 tools/okf/okf.py lint && python3 tools/okf/okf.py index`
   if `docs/okf/` was touched.
5. Run `make test`, `make test-san`, `make test-opt` and
   `python3 tools/verify/style_check.py`.

## 7. Gate milestones (chronology, collapsed)

| Sprint(s) | Milestone |
|---|---|
| 41, 42 | sret cross-target pass (aarch64 extend operand fix); include-root convention |
| 100–122 | ASan semantic/full-suite leak closure (`zero_cc_compiler_free` teardown) |
| 109–112, 142 | Cross-ISA `__int128`/`__float128` gates; gcc-15 x86_64 reference, Bootlin cross deferral |
| 115l–120, 487, 534, 714 | Type-tag verifier slices → CI sample → strict full corpus → missing-tag attribution |
| 124, 250, 722–726 | Project diff/runs gates; SQLite JIT exception + offline evidence validator |
| 134–138 | C23 gate; asm gate; opt-sweep hollow-baseline closures |
| 143, 157, 324, 353 | Static-musl host toolchain; machine-relative musl-cross paths; untracked riscv32 setup outputs; musl.cc rootless option |
| 158, 524–532, 608 | ABI interop gate → CI wiring with counted feature skips |
| 176–178 | Preproc, fuzz and perf ratchet gates |
| 182, 184 | dlfcn cross-ISA gate; self-host audit/stage/fixed-point ladder |
| 243–251 | LTO, PGO, PE/COFF, Mach-O batteries |
| 292–299 | Decimal host-gcc exclusions, IR scan CI gate, emitter-diff static link + gcc shim |
| 311–404 | AVX-512 host-guard skips (bf16/FP16 reference-flag root cause, Sprint 390); undeclared-intrinsic error (340); default CFLAGS drop `-g` (404) |
| 343–344, 661, 733 | AVX-512 fuzzer, SDE execution, IFMA fixture, SDE nightly job |
| 467, 528, 533, 561–563, 654, 689 | Runperf baseline and ceiling ratchets to measured text |
| 489, 532, 542, 562, 660 | Loop-idiom gates, gate-width wiring, strict isa-qemu counting, cross emitter diff |
| 528, 533 | Parallel IR scan + gnu23 probe; nightly heavy tier |
| 540–552, 569, 576, 593 | Response-file/ASan fixture portability; SIZ001 baseline bumps; NEON/sysroot release gates |
| 547, 551, 819 | DFP fixture routing; sanitizer atomic fixture |
| 593, 652, 697–701, 785, 869 | Bundled musl sysroot: AArch64 companion, math coverage, pthread/POSIX headers, `limits.h` precedence, virtual `ctype.h` |
| 605, 665, 915 | Fuzz model fixes (VLA zeroing, `__int128` checkpoints); strict AOT scan corpus additions |
| 615, 687, 755, 880 | MD-only push CI skip; five-ISA strict snapshot; native result ledger; QEMU F16C prerequisite |
| 639–640 | ZIR parity and Python builder gates |
| 696–781 | Pinned project smoke gates (QuickJS-NG → nginx) |
| 703, 712, 719, 731, 762 | CMake toolchain; `a.out` default; module splits; parallel hosted emitter diff; link-mode-only default |
| 919, 921 | ASan fixture coverage (wide-literal teardown, FP16, ext80 callback) |

## Related Concepts
- Return to [Root Index](./index.md)
- See [Bundle Log](./log.md)
- See [GCC c-torture Conformance Gate](./c-torture-gate.md)
- See [Two-Pass IR & Register Allocation](./ir-and-regalloc.md) and
  [IR Text Format](./ir-text-format.md)
- See [System V AMD64 ABI & Struct Calling Conventions](./abi-sysv-x86_64.md)
  (the interop gate's ground-truth model)
- See [Compilation Pipeline & Two-Pass Architecture](./architecture-pipeline.md)
- See [Frontend, Type System & Semantic Analysis](./frontend-and-types.md)
- See [Own Linker](./own-linker.md) and
  [Performance Measurements](./perf-measurements.md)

Sprint 991: host-reference fixtures needing libatomic (e.g.
`atomic_complex_part_assign`) build with `$(CC) -latomic`, not the
musl-gcc DFP route; the latter left the test binary missing in CI.
