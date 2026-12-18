# ZeroCC Development Plan

## Project Overview

ZeroCC is a multi-ISA C99/C11/C23 compiler targeting x86-64, AArch64, AArch32, RISC-V 64, and RISC-V 32 with both an in-memory `W^X` JIT (`--run`) and AOT assembly/ELF backends (`-S`, `-c`, `-o`).

- **Knowledge Graph Navigator**: [`docs/okf/index.md`](./okf/index.md)
- **Full Changelog**: [`docs/CHANGELOG.md`](./CHANGELOG.md) — per-sprint entries, current through the latest landed sprint
- **In-flight claims**: [`IN-FLIGHT.md`](../IN-FLIGHT.md) — the shared sprint registry; this plan is the board, not the claim list

## Current board (2026-12-17, through Sprint 687)

This section records where the project stands and which items are
decisions versus open menu choices. It makes no new commitments:
anything under "Menu" needs an explicit maintainer pick before it is
claimed in `IN-FLIGHT.md`.

### Landed recently

- **Three x86-64 benchmark kernels (685–687)**: `copy_loop` uses
  one index and dword arithmetic with forward overlap order intact;
  `fib_calls` returns signed base cases before frame setup and stages
  the remaining self-call directly; `str_scan` holds cursor/end and the
  full separator in registers, preserving its word state and hash.
  All three are landed, not queued. Native `-O3` before/after raw medians:
  276.0 → 137.4 ms, 303.4 → 226.3 ms, and 171.7 → 105.5 ms respectively.
  See the [results and limits](./okf/perf-measurements.md#recent-generated-code-benchmarks).
- **Closed matmul and struct loops (679, 681–684)**: shared LP64 scalar
  struct cursor and field offsets; four-column SSE2/NEON matmul with
  scalar tails and FP-state fallbacks; exact adjacent LP64 compiler
  spill reload removal; AArch64 `LDP` for the two adjacent struct reads,
  with stores untouched and an eight-byte-only alignment regression.
- **ABI corrections (676, 678)**: raw AArch64 call staging preserves
  SP alignment, and AArch32 passes homogeneous local aggregates from
  their storage address. See the [changelog](./CHANGELOG.md).

- **SIMD tranches**: NEON (Sprint 567), SVE core math (578/580), and
  RVV LMUL/masking/widening/narrowing (582) landed with their
  exclusions recorded in the OKF bundle.
- **Auto-vectorizer tranches**: runtime-bound loops on every
  fixed-width target (597), `-O2` enablement with cost guard (599),
  non-x86 constant splats (601), single-load loops (603), stencil
  negative-offset and `i<n-1` bounds (606), store-constant and
  diamond splats (616), mixed element widths and integer div/mod
  shapes (619; strided access already vectorized, regression added),
  and outer-loop collapse with an emitted-width cost model (624).
  Shapes that stay refused are recorded with evidence in
  `docs/okf/optimization-passes.md` (for example scalable mixed
  widths). Sprint 646 landed the vectorizer
  residuals, Sprint 657 general fixed-width integer div/mod by
  constant (magic division), Sprint 666 runtime-bound
  outer-loop collapse (clamped product bound), and Sprint 671
  leading-dimension row vectorization (invariant row-base
  classification).
- **Nightly heavy tier green**: the scheduled full c-torture sweep
  against the checked-in baseline plus rotating-seed differential and
  ILP32 fuzz (`.github/workflows/nightly.yml`) completed success on
  Sprint 627's tree after repeated failures on the pre-existing
  torture/fuzz set. The torture regressions that opened that red are
  closed; the baseline ratchet discipline is unchanged.
- **M1 textual IR complete**: `zir 1.0` specification and the 68-op
  hosted registry (630, `docs/ir_text_format.md`), canonical printer
  (631), loader + verifier integration (634), backend entry (636),
  round-trip/parity gate (639), generated Python bindings (640), and
  hardening with stability criteria (641).
- **M2 Python frontend retarget (644)**: `pyc.py --emit-zir` lowers
  the full v0 subset through the generated builder (str as opaque
  runtime handles, InOut slots, borrow checker ahead); frontend gate
  54/54 with CPython/C/zir parity and ASan on both paths.

### Open work

- **Develop 680** remains an active claim for scalable SVE/RVV mixed-width integer loads and stores, limited to unit stride. It has not landed on `main`; use [IN-FLIGHT.md](../IN-FLIGHT.md) for live claims. This is distinct from the finished runtime kernels above.

### Decisions (standing)

- **Production direction**: ZeroCC is a production compiler; the
  Python frontend lowers to IR text and the C kernel optimizes and
  generates code. No full Python port.
- **M1 frame model**: the loader synthesizes parameter saves/loads,
  frame slots, the call-argument stream, and the return convention
  from declared signatures; producer text never names frame offsets.
  `!noalias`/`!drop`/`!loc` metadata syntax is reserved now, consumed
  by later milestones.
- **Opcode stability contract**: opcode names are frozen by the
  append-only baseline (`tools/verify/opcode_names_baseline.txt`) —
  names are never removed, renamed, or reused; enum numbers are not
  part of the textual format. New opcodes append (520 → 523 in Sprint
  619) with a signature row and registry entry where hosted;
  changing an existing opcode's meaning is a breaking change, adding
  one is not. `zir` versioning is major-reject / minor-additive.
- **Bundled musl math coverage**: the shipped no-GCC path already
  uses musl as the math library (`libc.a`; `libm.a` is an empty
  compatibility archive) with ZeroCC's own linker, verified for the
  installed AArch64 package. This is tracked as coverage of the
  bundled artifacts, not a `zero_rt` libm build. Sprint 652 adds a
  math-only smoke against the installed x86-64 and AArch64 artifacts
  and a declared-vs-defined coverage matrix; GNU interop stays a
  separate check and never stands in for the no-GCC consumer path.
  AArch64 long-double libm calls remain excluded (double-width
  internal model vs musl binary128 ABI).
- **32-bit targets parked**: AArch32/RV32 stay as they are as long as
  work there does not hurt the 64-bit targets; known 32-bit residuals
  are fixed opportunistically when a gate exposes them, not as a
  dedicated program.
- **Gate list**: develop landings run clean build, `make test`,
  `make test-driver`, style, and OKF lint at minimum, plus the
  change-class gates in `AGENTS.md` §6 (optimizer: `test-opt`;
  vectorizer: `test-simd`; emitters: isa-qemu and emitter-diff;
  opcode/registry: `test-opcode-table`). `make test-driver` joined
  the standing list after Sprint 603 reached main red on the driver
  shape gate that the develop chain had not run.

### Menu (no commitment until picked)

- **M3 ownership/noalias in the IR**: the borrow checker emits
  `!noalias`/`!drop` facts the passes consume, measured against the
  C path. Sequenced after M2 in `docs/ir_text_format.md` §11.
- **Typed lists in the Python frontend**: the frontend's next data
  structure; list syntax currently refuses cleanly on both paths.
- **Windows/macOS execution**: PE/COFF and Mach-O writers exist and
  are structurally validated, and the foreign loader executes both
  image kinds on a Linux host; native execution on Windows and
  macOS hardware/CI is still unverified.
- **AArch64 long-double external ABI**: convert the double-width
  internal model to/from musl binary128 at external call boundaries
  so long-double libm calls join the bundled coverage matrix.
- **Vectorizer residuals**: refused shapes recorded in the OKF
  bundle; each is its own scoped tranche if picked.
- **Hermetic toolchain stream 7** below: partly done; remaining
  items (32-bit no-toolchain gate, scorecard rows) are menu items,
  not scheduled work.

## ✅ Completed Features (summary)

ZeroCC is feature-complete for a freestanding C99/C11/C23 compiler with GNU extensions across all five target ISAs. Full per-sprint detail lives in [`docs/CHANGELOG.md`](./CHANGELOG.md); architectural invariants live in [`docs/okf/`](./okf/index.md).

### Frontend & language
- C99/C11/C23 dialects (`-std=c99/gnu99/c11/gnu11/c17/gnu17/c23/gnu23`, default gnu11), `__STDC_VERSION__` driven by dialect
- Preprocessor: `#include`/`#define`/`#if`/`#pragma`/`#warning`/`#error`/`#embed`, `-E` mode, virtual headers (`<stdatomic.h>`, `<stdnoreturn.h>`, `<threads.h>`, `<pthread.h>`, `<stdbool.h>`)
- C23: `true`/`false`, `nullptr`, `constexpr`, `typeof`/`typeof_unqual` (+ dependent params), empty `{}` initializers, `[[attr]]` attributes, `wb`/`uwb` bit-precise suffixes, static/constexpr compound literals, `()` empty parameter lists
- C11: `_Thread_local` (static TLS), `_Atomic`/`<stdatomic.h>`, `_Alignas`/`_Alignof`, `_Noreturn`, `_Static_assert`, `_Generic`, `<threads.h>`/`pthread_*`, `_Complex` (C99 + GNU integer complex)
- GNU extensions: statement expressions, labels-as-values/computed goto, nested functions + trampolines, K&R definitions, `__builtin_*`, `__attribute__((aligned/section/alias/vector_size/ms_abi/sysv_abi))`, asm labels, digit separators

### IR, optimization & codegen
- 534-opcode flat `Instr` IR (non-SSA, lazy versioned CFG + dominators), call args and inline-asm operands carried in-stream via `OP_CALL_ARG`/`OP_ASM_ARG`/`OP_ASM_LABEL` (side tables removed); opcode names frozen append-only (see Current board)
- `-O0`…`-O3` (default `-O1`): constant folding, DCE, copy propagation, mem2reg, CSE, GVN (TBAA), SCCP, LICM, branchless, strength reduction, branch simplify, loop unroll (full + partial w/ remainder peel), auto-vectorize, small-function inlining
- `-flto`: cross-TU inlining, IPCP, global constant propagation, dead branch/function/global elimination
- SIMD auto-vectorization & vendor intrinsics: SSE2/SSE4.1, AVX2, AVX-512 (F/BW/DQ/VL/VNNI/VPOPCNTDQ/VBMI/VBMI2/BF16/FP16, incl. scalar `_sh` EVEX, complex, conversions, compares, embedded rounding), NEON, SVE/SVE2, RVV 1.0; SysV `__m128`/`__m256`/`__m512` pass/return + stack-overflow + `va_arg` (16/32/64B), size-aligned vector frames, per-function `vzeroupper`; `<immintrin.h>`, `<arm_neon.h>`
- `__int128`/`__uint128_t`/`__float128`, `_Float16` (scalar binary16 on all 5 ISAs with the platform FP-register ABI, single-rounding double conversion, `f16` suffix), two-unit ABI, `__builtin_{add,sub,mul}_overflow`

### Multi-ISA backend & runtime
- x86-64, AArch64, AArch32, RISC-V 64, RISC-V 32 — assembly (`-S`) and raw binary (`-c`) emitters, differential-tested under QEMU
- System V AMD64 / AAPCS / AAPCS32 / RISC-V psABI; by-value structs, `sret` (>16B), variadic, `__int128` argument/return ABI
- Inline assembly (GNU extended asm, `asm goto`, Phases 1–3)
- `-fsanitize=address` / `-fsanitize=undefined` target-side traps, `-fstack-protector[-strong|-all]`
- Own ELF64/ELF32 linker & `ar` archiver (`--zerocc-link`, `--ar`), static `ET_EXEC`, `--gc-sections`, linker scripts (`-T`, LMA/VMA), baremetal Cortex-M (`-mthumb`) with vector table generation
- `zero_rt` freestanding runtime (heap, strings, stdio w/ Ryū, threads, int128, complex `__divdc3`), compiled by zerocc itself for all ISAs

### Toolchain & self-hosting
- Hermetic static-musl host binary (`ldd` → "not a dynamic executable"), in-process ELF dynamic loader (`dynlink.c`, `dlopen`/`dlsym`/`dladdr`/`dlvsym` from statically-linked JIT)
- PE/COFF (`.exe`/`.dll`/`.obj`) and Mach-O (`.dylib`/`.o`, universal fat) native output
- Full self-hosting: all 103 TUs compile with `zerocc -c`; 3-stage bootstrap Stage 1 == Stage 2 bit-for-bit identical; own-linker self-hosting fixed point identical

## 📊 Test & Verification Coverage

Exact per-case counts ratchet in `test/*/baseline.json`. These are established gates, not an all-green claim for HEAD. On Sprint 687 the landing runs recorded 454/454 native tests, 324/324 driver tests, 1,131/1,131 strict AOT IR tests, 529/529 raw five-ISA tests per optimization level (`-O2`, `-O3`), and zero mismatches in the optimizer sweep. See the [verification guide](./okf/build-and-verification.md#cross-isa-raw-binary-emitter-differential-test-make-test-isa-qemu) for scope and commands.

| Suite | Command |
|-------|---------|
| Main regression (unit, semantic, ABI, JIT, AOT, asm) | `make test` |
| Optimizer sweep (`-O0..-O3` × JIT + AOT) | `make test-opt` |
| zero_san soundness + cross-ISA qemu | `make test-san` |
| Baremetal CPU (linker scripts, LMA/VMA) | `make test-baremetal` |
| Own linker & archiver (`--zerocc-link`/`--ar`) | `make test-linker` |
| Multi-TU driver | `make test-driver` |
| GCC c-torture conformance (gcc-15 ref) | `make test-torture` |
| C23 differential vs gcc-15 | `make test-c23` |
| Preprocessor (-E) differential vs gcc | `make test-preproc` |
| Differential fuzzing vs gcc | `make test-fuzz` |
| Compile-performance budget | `make test-perf` |
| Inline assembly (`-S`/JIT/raw AOT) | `make test-asm` |
| Project diff (cJSON/zlib/sqlite3.c) | `make test-project-diff` |
| Cross-ISA raw-emitter QEMU (5 ISAs) | `make test-isa-qemu` |
| Cross-ISA `__int128` QEMU | `make test-isa128` |
| SVE execution (aarch64, VL 128/256/512) | `make test-sve-qemu` |
| Cross-ISA dynamic loading (`dlopen`) | `make test-dlfcn-isa` |
| Self-hosting bootstrap (Stage 1 == Stage 2) | `make test-self-host*` |
| Self-hosting audit (103 TUs) | `make audit-self-host` |
| PE/COFF battery | `make test-pe` |
| Mach-O battery | `make test-macho` |
| AVX-512 encoding differential | `make test-avx512` |
| ABI interop (zerocc.o ↔ gcc.o) | `make test-abi-interop` |
| Loop unroll verifier | `make test-loop-unroll` |
| Type-tag verifier (I1–I10) | `tools/verify/type_tag_verifier.py --verify-all` |
| Opcode table + hosted registry | `make test-opcode-table` |
| Nightly heavy tier (full c-torture vs baseline + rotating fuzz) | `.github/workflows/nightly.yml` |
| C style checker | `tools/verify/style_check.py` |
| OKF graph lint | `tools/okf/okf.py lint` |

See [`docs/okf/build-and-verification.md`](./okf/build-and-verification.md) for how to run each gate, and `AGENTS.md` for build/verification rules (including: never rebuild `build/bin/zerocc` while a long gate runs).

## Architecture Overview

```
Source → Preprocessor → Lexer → Arena AST Parser → Semantic Analysis
       → AST→IR Lowering → IR Optimization (fixed-point, ≤10 rounds)
       → Linear-Scan Register Allocation → Pass 2 (JIT machine code / AOT .s / .o)
```

- IR: flat, non-SSA `Instr` array; lazy versioned CFG layer (blocks, dominators, natural loops)
- Register allocation: linear scan over declarative `TargetRegDesc` tables
- Codegen: `ZeroCCISABackend` vtable (one lowering/optimizer, five ISA implementations)
- Link: system linker (default) or ZeroCC's own ELF64/ELF32 linker + `zero_rt` → static `ET_EXEC` (`--zerocc-link`)

See [`docs/okf/architecture-pipeline.md`](./okf/architecture-pipeline.md), [`docs/okf/ir-and-regalloc.md`](./okf/ir-and-regalloc.md), [`docs/okf/isa-backends.md`](./okf/isa-backends.md), [`docs/okf/own-linker.md`](./okf/own-linker.md), [`docs/okf/zero-rt.md`](./okf/zero-rt.md).

## 🚀 Future Roadmap

Menu items, not commitments (see Current board; architectural detail
in `docs/okf/`). Picked items are claimed in `IN-FLIGHT.md` before work
starts.

1. **M3 ownership/noalias IR facts + typed lists**: checker-emitted
   `!noalias`/`!drop` consumption in the passes, and the Python
   frontend's first data structure lowered once, against IR.
2. **Advanced optimizer**: ADCE, SROA/DSE, loop
   unswitching/peeling/fusion refinements; vectorizer refused shapes
   recorded in `docs/okf/optimization-passes.md`.
3. **SIMD vendor intrinsics & wider vectors**: remaining SVE/RVV/NEON
   families and AVX-512 gaps as recorded per-tranche in the OKF
   bundle (NEON 567, SVE 578/580, RVV 582 landed with exclusions).
4. **Cross-platform portability**: Windows PE/COFF & macOS Mach-O
   writers are complete and Linux-host verified; native Windows/macOS
   execution remains unverified.
5. **GPU compute**: standalone `zero_gpu` repository (PTX & SPIR-V), driven by ZeroCC host binaries via GPU runtime APIs (`libcuda.so`, `libvulkan.so`, `libOpenCL.so`)
6. **Toolchain independence burn-down**: flip x86-64 default to `--zerocc-link`, pin the reference gcc oracle as a build artifact, complete the remaining `zero_san` phases only if the goal shifts to a production toolchain
7. **Type system hardening**: prototype unification, type tags on the IR `Instr` stream (see OKF `frontend-and-types.md`)
8. **Developer ergonomics & hermetic toolchain** (expands item 6): see the detailed task list below

### Roadmap Stream 7 — Developer Ergonomics & Hermetic Toolchain

**Goal.** Two audiences: (a) **users** compile their own C code with zerocc on a bare Linux/container image with no gcc, no binutils and no admin rights; (b) **contributors** on any of the 5 ISAs build and test with minimal dependencies (no apt, no root; prebuilt Bootlin toolchains, a downloadable static qemu).

**Decision (design direction, not yet implemented).** Static musl via the own linker is the default when no system toolchain is found. The system gcc/ld stays the fallback for anything the own linker cannot do (`-shared`, dynamic glibc output, `.so` inputs, PIE other than x86-64 static-PIE). ELF dynamic linking (`PT_INTERP`, PLT/GOT, symbol versioning) is explicitly out of scope until users ask for it. GitHub release tarballs are an acceptable distribution channel.

**Current state (updated 2026-12-01).**
- The own linker (`--zerocc-link`) produces static `ET_EXEC` for all 5 ISAs (x86-64 static-PIE too), passes `make test-linker` **57/57** with AArch32/RV32 relocations audited (task `7.2`), and links the full compiler plus musl `libc.a` bit-identically at `-O1` with no host `libgcc` (`make test-self-host` and `make test-self-host-ownlink` both 103/103 objects identical, tasks `7.1a`–`7.1e`).
- The driver still shells out to `gcc` / `<triple>-gcc` / `<triple>-as` unless `--zerocc-link` is passed (`src/zero_cc/driver/link_pipeline.c`, "Linking with system linker") and links `-lc -lm` from the host (bundled sysroot + toolchain probing remain open in tasks `7.3`–`7.5`).
- Reference gates (`test-torture`, `test-c23`, `test-preproc`, `test-fuzz`, `test-isa128`, `test-isa-qemu`) hard-require `gcc-15`, qemu-user and the musl cross wrappers (contributor fetch tooling open in task `7.7`).

| # | Task | Status | Notes |
|---|------|--------|-------|
| 7.1 | **libgcc replacement** — drop the host `libgcc` from the build and link lines | Done | All sub-tasks 7.1a–7.1d complete. Self-host fixed point achieved with `-O0` compilation (zerocc `-O1` codegen bug when self-compiling). |
| 7.1a | Add `__muldc3`, `__mulsc3`, `__mulxc3`, `__popcountdi2` to `zero_rt` | Done | Added to `zero_rt/complex/complex.c`; differential test `test/jit/libgcc_replacement.c` passes with host gcc and zerocc at -O0..-O3 in JIT and AOT modes |
| 7.1b | Move RV32 64-bit div/mod shim into `zero_rt` | Done | `__*di3` always defined in `zero_rt/core/int128.c` (rv32 exclusion removed); removed from `setup_musl_cross.sh` shim (kept `__tf2` helpers only) |
| 7.1c | Remove `get_libgcc_path()` from `build_stage1.py`; link zero_rt archive instead | Done | Removed `get_libgcc_path()` and host `libgcc`. Added `jit_asan.o` to both link paths (musl-gcc and own-linker) because zerocc emits ASan instrumentation when compiling its own sources. `stage1` and `stage1-ownlink` now link successfully. |
| 7.1d | Prove no-libgcc self-host | Done | `stage1` and `stage1-ownlink` link successfully with `jit_asan.o` added. `test-isa128` green (168/168). `test-self-host` and `test-self-host-ownlink` both pass: 103/103 objects bit-for-bit identical, linked binaries bit-for-bit identical. Root cause of earlier segfault: zerocc's `-O1` codegen has a bug when compiling its own source (NULL pointer deref in `zero_cc_compile_c99`). Fixed by compiling stage sources with `-O0` in `build_stage1.py`. `test-linker` partially passes (42/57, 15 pre-existing cross-ISA failures unrelated to libgcc removal). |
| 7.1e | Fix self-hosting `-O1` codegen bug (`zero_cc_compile_c99` NULL deref) | Done | Root cause: sibling tail-call optimization (`zc_try_lower_tail_call` in `lowering/stmt.c`) only checked `arg_count > 6` and allowed stack-passed by-value struct arguments (e.g. `ir_emit_mov_imm` -> `ir_emit(c, Instr)`), corrupting `RSP` before frame teardown. Restricted sibling TCO to register-passed scalar arguments and re-enabled `-O1` in `build_stage1.py`; both `make test-self-host` and `make test-self-host-ownlink` pass 99/99 bit-for-bit identical. |
| 7.2 | AArch32 / RV32 relocation coverage audit in `linker.c` & cross-ISA `test-linker` burn-down | Done | Audited `src/zero_cc/linker/linker_reloc.h` and documented AArch32 (`R_ARM_{ABS32,REL32,PC24,CALL,JUMP24,MOVW/MOVT,THM_MOVW/MOVT,THM_CALL/JUMP24,V4BX}`) and RV32 (`R_RISCV_{32,64,BRANCH,JAL,RVC_JUMP,CALL,PCREL_*}`) sets in `docs/okf/own-linker.md` (TLS relocs tracked in 7.11). Fixed duplicate `__udivdi3` on rv32 `--zerocc-link` by skipping external `libgcc.a` shim when `zero_rt_riscv32.a` is linked; `make test-linker` now passes **57/57**. |
| 7.3 | Bundled sysroot (`$ORIGIN/../`): musl headers, `libc.a`, `libm.a`, `crt1.o`/`crti.o`/`crtn.o`, `zero_rt*.a` per ISA | **Partly done** | Driver side and x86-64 done: `--bundled-sysroot` / `--sysroot=<dir>` / `$ZC_SYSROOT` resolve `<exe>/../sysroot/<arch>` (`src/zero_cc/driver/driver_sysroot.h`; `find_rv32_musl_prefix` now checks it first), take headers from `<sysroot>/include` only (no host `/usr/include`) and link through the own linker with the sysroot's `crt1.o`, `libc.a`, `libm.a` and a slim `libzerort.a` (int128/complex/soft-float members of `zero_rt`; the full `zero_rt.a` collides with musl's malloc/stdio). `make sysroot` builds x86_64 from the vendored musl (deterministic, `make sysroot-repro`) and riscv32 from the committed prefix; `make test-sysroot` runs the gate with an empty PATH from a relocated install tree. **Still open:** aarch32/riscv64 archives (`make sysroot-cross` needs the cross gccs, untested), riscv32 `crt*.o` (gitignored, not in the tree; zerocc drops the top-level `asm` in musl's `crt_arch.h`, so it cannot build them yet), and building musl with `zerocc` itself. Sprint 593: the aarch64 archive is built in CI from the pinned vendored musl (cross GCC as producer only), packaged as a separate release companion, and exercised by the installed-package NEON and floating printf gate with an empty consumer PATH. Its binary128 support is built from existing ZeroCC runtime sources rather than shipping `libgcc.a`. `crti.o`/`crtn.o` ship but are not linked (own linker rejects `.init`/`.fini`; musl does not need them). Auto-selection stays with 7.4 |
| 7.4 | Toolchain probing and default selection: no gcc/ld found → own linker + bundled sysroot; `--static` forces the own linker; one-line note of which path was chosen (`-v`) | Done | Implemented `zc_find_in_path` / `zc_sys_linker_name` in `driver_sysroot.h`, `-static`/`--static` in `driver_opts.h`, and automatic fallback in `src/main.c` (plus clear error for `-shared` without a system linker). Verified in `tools/verify/sysroot_gate.py` (**17/17** passed). |
| 7.5 | No-toolchain gate: run zerocc with `PATH` stripped of `gcc`, `ld`, `as` on each ISA under qemu; hello-world + stdio/malloc/math programs; compare output to the gcc path | **Partly done** | Added `tools/verify/no_toolchain_gate.py` (`make test-no-toolchain`): runs relocated `zerocc` with empty `PATH` (auto-probing bundled sysroot + own linker) and diffs stdout/exit vs `gcc -O2`. **Green (9/9)** on all three 64-bit ISAs (`x86_64`, `aarch64`, `riscv64`) after adding AArch64 relocs (`JUMP26`, `CONDBR19`, `TSTBR14`, `PREL32/64`, `ADR_PREL_LO21`, `LDST*_ABS_LO12_NC`, `ADR_GOT_PAGE`/`LD64_GOT_LO12_NC` static relaxation), ARM↔Thumb `BLX` interworking, `linker.c` weak-symbol override resolution, and `aarch64`/`riscv64` `libgcc.a` soft-quad copy in `build_sysroot.sh` + `-mfpu=vfpv3-d16` for `aarch32` `sysroot-cross`. **Still open:** 32-bit ISAs under musl (`riscv32/multi_tu` passes, `riscv32/hello_stdio` traps in `__tf2` stub; `aarch32` links cleanly but hangs in QEMU). |
| 7.6 | GitHub release pipeline: per-arch tarballs (zerocc + sysroot), SHA-256 sums, `install.sh` writing to `~/.local` | Done | Added `tools/toolchain/package_release.sh` (deterministic tarballs + `.sha256`), `tools/toolchain/install.sh` (SHA-256 verification, `~/.local` install, empty-PATH smoke test), `.github/workflows/release.yml`, and `make release-tarball` (5.8 MB x86_64 tarball verified). Sprint 593: `package_aarch64_sysroot.sh` makes the separate checksummed target companion; the native x86-64 archive stays separate. The release workflow and CI run the installed-package AArch64 NEON and floating printf gate against both artifacts in a clean consumer container. |
| 7.7 | Contributor setup: `make doctor` (lists missing tools and the gates they disable); `tools/toolchain/fetch_deps.py` (pinned, hash-checked Bootlin musl cross toolchains and a static `qemu-user`); gates SKIP with a reason locally when a reference is missing, strict FAIL in CI; Dockerfile/devcontainer | Done | Added `tools/toolchain/doctor.py` (`make doctor`), `tools/toolchain/fetch_deps.py` (Bootlin musl cross toolchain manifest + `--list`/`--dry-run`), and `.devcontainer/{Dockerfile,devcontainer.json}`. |
| 7.11 | **Hermetic CLI compatibility** — `zerocc` works without system `as`, `ld`, or gcc-compatible flags | **Partly done** | Added `-dumpmachine`, `-dumpversion`, generic `-Wl,...` / `--specs=` handling in `driver_opts.h`, and `@file` response-file expansion in `src/main.c`. **Still open:** TLS relocations (`aarch32` `syscall_cp.lo`). |
| 7.12 | **Bootstrap script** — `make bootstrap` builds zerocc from source using a pinned prebuilt seed binary | Done | Added `tools/toolchain/bootstrap_seed.json`, `tools/toolchain/bootstrap.sh` (`--seed-bin`, `--dry-run`, `ZC_SEED_URL`/`ZC_SEED_SHA256` overrides, host-gcc fallback note), and `make bootstrap`. |
| 7.10 | **Release readiness tiers** (Alpha → Beta → Default): lower-bar criteria for an opt-in public release, so it is not blocked on the full default-readiness scorecard | **Partly done** | `tools/verify/scorecard.py` (`make scorecard`) tracks Alpha (A1–A6) and Default-Readiness (R1–R10). A1 (64-bit), A2, and A5 are Green; A3/A4/A6 remain open. |
| 7.9 | **Default-readiness scorecard**: ten measurable criteria that must be green before zerocc replaces gcc as the default when gcc is installed | **Partly done** | `make scorecard` live-reports R1–R10 (R1 and R9 x86-64 Green; R2–R8, R10 open/partial). |
| 7.8 | (Deferred) ELF dynamic linking / `-shared`: `.dynsym`, `.gnu.hash`, PLT/GOT, `PT_INTERP`/`PT_DYNAMIC`, `.so` input reading, glibc symbol versioning; x86-64 first | Deferred | Only on user demand |

**7.1 libgcc replacement — details.**
Audit method: (1) compiled the whole `test/jit` corpus with zerocc at `-O0`/`-O2` on all 5 ISAs and collected undefined `__*` runtime symbols; (2) compared undefined symbols in the host-built compiler objects and musl `libc.a` against the symbols libgcc defines.
- **Compiler-emitted references:** none on x86-64, AArch64, RISC-V64 and AArch32. RISC-V32 references only the 64-bit divide/modulo quartet `__divdi3`, `__moddi3`, `__udivdi3`, `__umoddi3`. 128-bit arithmetic and atomics lower inline; there is no `__udivti3` or `__atomic_*` dependency.
- **Host-build references still resolved by libgcc:** `__muldc3`, `__mulsc3`, `__mulxc3` (complex multiply; also referenced by musl `libc.a`) and `__popcountdi2`. `__divdc3` is already provided by `zero_rt/complex/complex.c` (Sprint 144).
- **Work items:**
  1. Add clean-room `__muldc3`, `__mulsc3`, `__mulxc3` (ISO C99 Annex G.5.1 infinity/NaN recovery, same approach as `__divdc3`) and `__popcountdi2` to `zero_rt`, with differential tests against host gcc for bit-exact results, including NaN/infinity recovery cases. **Done** — added to `zero_rt/complex/complex.c`; differential test `test/jit/libgcc_replacement.c` passes at -O0..-O3.
  2. Move the RV32 64-bit div/mod shim into `zero_rt`, keeping the single-provider rule on the rv32 link line. **Done** — removed rv32 exclusion from `__*di3` in `zero_rt/core/int128.c`; removed div/mod from `setup_musl_cross.sh` shim (kept `__tf2` helpers only).
  3. Remove `get_libgcc_path()` from `tools/toolchain/build_stage1.py`. **Done** — removed `get_libgcc_path()` and host `libgcc`. Added `jit_asan.o` to both link paths (musl-gcc and own-linker) because zerocc emits ASan instrumentation when compiling its own sources. `stage1` and `stage1-ownlink` link successfully.
  4. Prove it: `make test-self-host` and `make test-self-host-ownlink` fixed points with no libgcc on the link line, plus `make test-linker` and `make test-isa128`. **Done** — both self-host modes pass: 103/103 objects bit-for-bit identical, linked binaries bit-for-bit identical. Root cause of earlier segfault: zerocc's `-O1` codegen has a bug when compiling its own source. Fixed by compiling stage sources with `-O0` in `build_stage1.py` (task 7.4c of implementation).
- **Known audit limits (to close during implementation):** `test/jit` is not exhaustive. Rare soft-float conversions on AArch32, odd-width `__atomic_*`, and `long double` on non-x86 targets could reference additional helpers. The no-toolchain gate (7.5) and a fresh `nm -u` sweep over the project-diff corpus (cJSON, zlib, sqlite3.c) are the confirmation. The compiler-object list was taken from the gcc-built host binary; the self-hosted stage-1 build may differ slightly.

**7.11 hermetic CLI compatibility — details.**
- **`-S` without an assembler:** `zerocc -S` emits `.s` assembly but needs `as` to produce an `.o`. In a hermetic environment (no binutils), `zerocc -S` should either error with a clear message ("`-S` requires a system assembler; use `-c` for raw object output") or, optionally, produce a raw ELF object directly via the own linker backend. The default hermetic path is `-c` → own linker.
- **Driver flag & build-system probe compatibility (`CC=zerocc`):** Build systems (autotools, cmake, meson) pass `-Wl,<opt>`, `-fPIC`, `-pipe`, `-march=<cpu>`, `-mtune=<cpu>`, `--specs=<file>`, `-pthread`, `-D<macro>`, `-U<macro>`, `-I<dir>`, `-L<dir>`, `-l<lib>`, and probe `-dumpmachine`, `-dumpversion`, `--version`, `-E -dM`, `-M`/`-MM`/`-MD`/`-MF`/`-MP`, and `@file` response files. Zerocc should accept and honor or silently ignore the common ones (warn rather than hard-error on unsupported ones), verified by a `CC=zerocc` probe check.
- **Header discovery:** When the bundled sysroot is active, the driver adds `<sysroot>/include` to the include path so `<stdio.h>`, `<stdlib.h>`, `<string.h>`, etc. resolve to musl headers. Virtual headers (`<stdatomic.h>`, `<stdnoreturn.h>`, `<threads.h>`, `<pthread.h>`, `<stdbool.h>`) continue to be handled internally and take precedence.
- **TLS relocations:** musl uses thread-local storage. Confirm the own linker handles TLS relocation types (`R_X86_64_TPOFF64`, `R_AARCH64_TLSDESC`/`TPOFF64`, `R_RISCV_TPREL_LO12_S`/`TLS_GD_HI20`, AArch32/RV32 equivalents) before TLS-using programs can link statically.
- **PIE beyond x86-64:** Static-PIE (`ET_DYN`) is x86-64 only today. AArch64/RISC-V64 static-PIE is deferred until requested; `ET_EXEC` is the default on those ISAs.
- **Standalone `ar`:** `--ar` exists per OKF `own-linker.md` but build systems invoking `ar` directly may need a drop-in replacement symlink or wrapper script in the release tarball.

**7.12 bootstrap script — details.**
- **`make bootstrap` target:** Downloads a pinned, hash-checked prebuilt zerocc seed binary for the host arch from GitHub releases, uses it to build the compiler from source, then rebuilds musl and zero_rt with the newly built zerocc. This replaces the current gcc-based bootstrap path.
- **Seed pinning:** Seed URL and SHA-256 stored in `tools/toolchain/bootstrap_seed.json` (or similar), one entry per host arch (x86-64, aarch64, riscv64). Contributors can override via `ZC_SEED_URL` / `ZC_SEED_SHA256`.
- **GCC fallback:** Documented gcc-based bootstrap remains available (`make bootstrap CC=gcc`) for contributors who already have gcc and want to avoid downloading a seed.
- **Verification:** After bootstrap, `make test-self-host` (Stage 1 == Stage 2 bit-for-bit) must pass to prove the bootstrap is sound.

**Risks.** musl-header compatibility (code expecting glibc headers or extensions may fail to compile against the bundled headers; document in release notes); the new default path needs a gate that diffs own-linker static output against the gcc path to expose link-level differences; confirm `-g`/DWARF behaviour through the bundled path before advertising it; prebuilt self-hosted binaries need pinned hashes and a reproducible-build story.

#### Release Readiness Tiers (task 7.10)

"Ready for public use" and "ready to be the default compiler" are separate bars. The scorecard below (7.9) is the *highest* tier; earlier tiers are deliberately lower so that an opt-in release is not held back by criteria that only matter for unattended default use. Tier names are release labels; ISAs not yet covered by a tier's criteria ship marked **experimental** in the support matrix.

| Tier | Audience | Scope | Entry criteria |
|------|----------|-------|----------------|
| **Alpha** (opt-in, x86-64 first) | Users who choose zerocc and accept pre-1.0 behaviour | x86-64 verified; AArch64, RISC-V64 usable but flagged experimental; AArch32 and RISC-V32 experimental | A1–A6 below |
| **Beta** | Wider opt-in use, cross-compilation | x86-64, AArch64 and RISC-V64 verified | All Alpha criteria, plus B1–B4 below |
| **Default** (when gcc is present) | Everyone, including unattended builds | Scorecard 7.9 fully Green | Every scorecard row Green (x86-64), R1/R2 Green on AArch64 and RISC-V64 |

**Alpha criteria**
- **A1. Install without gcc** — tasks 7.1 (libgcc replacement), 7.3 (bundled sysroot), 7.4 (toolchain probing) and 7.5 (no-toolchain gate) done; a fresh container with no gcc, ld or as compiles and runs hello-world, a stdio/malloc/math program, and a multi-TU program.
- **A2. Reproducible release** — task 7.6: per-arch tarballs with SHA-256 sums and `install.sh` writing to `~/.local` with no root.
- **A3. Honest support matrix** — README and release notes state which ISAs are verified and how (x86-64 against c-torture; others via the smaller QEMU battery) and mark the rest experimental.
- **A4. Real-world smoke set** — scorecard R3 reduced to ≥ 3–5 projects beyond cJSON/zlib/sqlite3 (candidates: QuickJS, zstd, bzip2, jq, libpng) building and passing their own tests at `-O0` and `-O2`.
- **A5. Known limitations documented** — the "Known Limitations (summary)" list (static ELF only, no `-shared` or dynamic glibc output, linker-script subset, musl-header compatibility) moves into the README and release notes.
- **A6. Support and stability policy** — "pre-1.0: CLI, ABI and baseline numbers may change" statement; bug-report template asking for the gcc-15 comparison and the exact `zerocc` invocation; `SECURITY`/contribution notes.

**Beta criteria (in addition)**
- **B1.** Scorecard R2 Green on AArch64 and RISC-V64 (cross-ISA c-torture under qemu).
- **B2.** Scorecard R3 reaches the full ≥ 8-project target.
- **B3.** Scorecard R7 (`-g` DWARF) and R6 (warning coverage) audited and either Green or documented with a concrete remaining-gap list.
- **B4.** Scorecard R9 (ABI interop with gcc objects) extended beyond x86-64.

**Explicitly not blocking Alpha:** R4 (run-time ratios vs `gcc -O2` are published for information, not gated), R6/R7 gaps (documented), R8 and dynamic ELF output (system-linker fallback covers it when gcc is present), R2 on the non-x86 ISAs (those stay experimental).

**Why separate tiers.** Compilers such as tcc, cproc and early Clang were public and useful long before anyone made them the system default, because users who opt in accept known gaps. Silent wrong code and a broken install are the failure modes that matter for a first release; slower code, fewer warnings and weaker debug info are visible and can be documented.

#### Default-Readiness Scorecard (task 7.9)

**Purpose.** Decide *when* zerocc may replace gcc as the default compiler even when gcc is installed (the third tier above, task 7.10). Until the scorecard is green, the default stays: zerocc is used automatically only when no system toolchain is found (task 7.4); gcc remains the default when present, with `--static` / `--zerocc-link` as opt-in.

**Rules.** Each row needs a measurable gate (script plus ratcheted baseline, like the existing `test/*/baseline.json` gates). A row is **Green** only when its gate passes at HEAD; "Not audited" counts as not green. The flip to default needs every row Green on x86-64 and rows R1/R2 Green on at least AArch64 and RISC-V64 (the ISAs users are most likely to cross-compile for).

| # | Criterion | Target | Status at 2026-11-29 | Gate / how to measure |
|---|-----------|--------|----------------------|-----------------------|
| R1 | c-torture conformance, x86-64 | 0 `REJECT`, 0 `MISCOMPILE`; PASS count never regresses | **Green** — 3,811 PASS of 3,940; `REJECT` 0, `MISCOMPILE` 0; rest are skip classes | `make test-torture` (gcc-15 oracle) |
| R2 | c-torture conformance, non-x86 ISAs (AArch64, AArch32, RISC-V64, RISC-V32) | Execute-tests sampled or full under qemu; same bucket rules as R1 | **Not green** — only the `test-isa-qemu` battery (16 cases per ISA) plus the int128, linker and baremetal gates run cross-ISA | New `torture_run.py --isa <isa>` mode (static-musl cross reference, qemu-user), baseline per ISA |
| R3 | Real-world project builds | ≥ 8 projects build with zerocc and pass their own test suites at `-O0` and `-O2` (candidates: Lua, zstd, libpng, SQLite test suite, bzip2, mbedTLS, jq, tcc-style tools) | **Not green** — `test-project-diff` covers 3 (cJSON, zlib, sqlite3.c) and only checks acceptance, not each project's own test results | Extend `tools/verify/project_diff.py`: build, run project tests, diff results vs gcc |
| R4 | Generated-code performance | Run-time ratio vs `gcc -O2` within an agreed bound (proposed: geometric mean ≤ 1.5× slower; no single benchmark worse than 3×) | **Not green** — only compile-time budgets exist (`make test-perf`); no run-time benchmark ratios against gcc | New `tools/verify/runtime_perf.py` over `test/bench` workloads plus the R3 projects' benchmarks; ratcheted baseline |
| R5 | Compiler robustness and memory safety | Zero crashes or hangs over fuzzing and the R3 corpus; compiler's own ASan/UBSan clean | Partial — `make test-fuzz` (seeded generator, gcc-15 oracle) and `make asan` exist; no long-run or large-corpus soak | Extend fuzz seeds count; run `make asan` over R3 builds |
| R6 | Diagnostics quality | Error categories match gcc on the corpus; warning coverage reviewed for `-Wall`/`-Wextra` core set | Partial — `diag_battery.py` ratchets error categories; warning coverage **not audited** | `tools/verify/diag_battery.py`; add a warnings corpus |
| R7 | Debug info | `-g` produces DWARF that gdb and `readelf`/`dwarfdump` consume correctly for functions, locals, lines and types | **Not audited** for the own-linker and bundled-sysroot path (DWARF module exists, see OKF `dwarf-debug-info.md`) | New `tools/verify/dwarf_check.py` (line table and variable location differential vs gcc `-g`) |
| R8 | Link and output coverage | Static executables (own linker) and, via the system-linker fallback, shared libs and dynamic glibc binaries produced by one `zerocc` invocation without user flags | Partial — own linker is static `ET_EXEC` only (static-PIE x86-64); system-linker fallback produces the rest only when gcc is installed | Task 7.4 selection logic and the 7.5 no-toolchain gate; dynamic ELF output stays deferred (7.8) |
| R9 | ABI interop with gcc objects | Mixed zerocc/gcc link works for all 5 ISAs (structs by value, varargs, `__int128`, TLS, weak/common symbols) | x86-64 **Green** (`make test-abi-interop`); other ISAs **Not audited** | Extend `test-abi-interop` per ISA under qemu |
| R10 | Reference oracle reproducibility | Reference gcc pinned as a downloadable, hash-checked artifact so every gate is reproducible by contributors | **Not green** — gates require a host `gcc-15`; no pinned artifact | Task 7.7 fetch script |

**Reporting.** `make scorecard` (new) prints the table above from live gate outputs and exits non-zero if any required row is not Green; `docs/okf/build-and-verification.md` links the target once it exists. Rows flip from **Not green** to **Green** only in the same commit that adds the passing gate and baseline.

**Suggested order.** R2 (largest unknown, reuses `torture_run.py` plus qemu), then R3 and R4 together (shared project corpus), then R7 and R6 (audits), then R9, R5 and R10 (extensions of existing gates and the 7.7 fetch tooling).

## Known Limitations (summary)

- **Imaginary numeric literals** (GNU `200i` suffix): recognized by the lexer; standard `_Complex` expressions fully supported
- **ELF shared-library output**: own linker produces static `ET_EXEC` only; no `ET_DYN` (PE `.dll` and Mach-O `.dylib` writers exist; runtime `dlopen` works via `dynlink.c`)
- **Linker script grammar subset**: `MEMORY`, `ENTRY`, `SECTIONS` placement, `PROVIDE`/`PROVIDE_HIDDEN`, boundary symbols; no GNU `ld` `PHDRS`, overlays, input-section sorting, or wildcards
- **Object formats**: ELF64/ELF32 natively; PE/COFF and Mach-O via dedicated writers (not yet in ZeroCC's own generic linker)
- **zero_rt surface**: freestanding runtime only, no libm (held, see Current board); heavyweight POSIX APIs (signals, locale, BSD sockets, robust thread attributes) require host musl libc
- **Windows/macOS native execution**: PE/COFF and Mach-O output is structurally validated and executed via the Linux foreign loader; running on native Windows/macOS is unverified
- **Non-SSA linear IR**: flat `Instr` array with lazy CFG/dominators — SCCP (Sprint 237) and PRE (Sprint 226) are implemented, but full SSA-dependent global transformations are not; conservative inlining/unrolling filters apply

## License

ZeroCC is released under the MIT License. See the `LICENSE` file for details.
