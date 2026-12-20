---
type: Index
title: ZeroCC Knowledge Graph (OKF Bundle)
description: Root navigator and knowledge graph entry point for AI coding agents working on ZeroCC, a multi-ISA C99/C11 compiler targeting x86-64, AArch64, and RISC-V.
resource: okf/index
tags: [zerocc, compiler, index, navigation, okf]
timestamp: 2026-12-18T00:10:12Z
generated: antigravity-agent
verified: engineering-lead
status: active
---

# ZeroCC Open Knowledge Format (OKF) Bundle

Welcome to the **ZeroCC Knowledge Graph**. Start here to navigate architectural rules, ABI invariants, IR design, optimization passes, and verification workflows without scanning the entire 80+ file `docs/` archive.

- **Changelog / Evolution**: [Bundle Log](./log.md) | [Full Project Changelog](../CHANGELOG.md)
- **Project Roadmap**: [Development Plan](../ZEROCC_Development_Plan.md)
- **Recent results**: [Landed kernel measurements](./perf-measurements.md#recent-generated-code-benchmarks) | [Live sprint claims](../../IN-FLIGHT.md)

---

## 1. Core Architecture & Compilation Pipeline

- **[Pipeline & Two-Pass Architecture](./architecture-pipeline.md)**
  - Lexer → Arena AST Parser → Semantic Analysis → AST-to-IR Lowering → IR Optimizations → Linear Scan Register Allocation → JIT / AOT Emission.
- **[Frontend, Type System & Semantic Analysis](./frontend-and-types.md)**
  - `ZeroCCType` vs semantic `TypeInfo`, struct/union layout, function pointers (`is_func_ptr`), C99/C11 features (`_Generic`, `_Atomic`, `_Thread_local`, VLA, designated initializers).
- **[Multi-Translation-Unit Driver (T1) & JIT Image Merge](./multi-tu.md)**
  - Multi-input driver modes, the multi-TU JIT image merge (`zero_cc_tu_merge`), global-registry snapshot discipline, extern-object load/store paths, and unnamed prototype parameters.
- **[ZeroCC Own Linker (T2)](./own-linker.md)**
  - ELF64-LE object reader, classic `ar` archive reader with greedy member extraction, symbol resolution, the x86-64 static relocation set, the generated `_start` stub, and the `make test-linker` differential gate.
- **[Zero_RT — ZeroCC's Own Freestanding Runtime (Linux x86-64 + AArch64/RISC-V64 cross archives)](./zero-rt.md)**
  - The `zero_rt/` runtime (brk heap, strings, atexit/exit, unbuffered stdio with vendored Ryū float formatting) compiled by zerocc itself, auto-linked by `--zerocc-link` (`--no-zerocc-rt` to opt out), and the `zeroc_main_wrapper` `_start` routing that runs atexit on a plain `return` from `main`.
- **[Host Runtime, In-Process Dynamic Loading & Portability Architecture](./host-runtime-and-portability.md)**
  - Architecture of ZeroCC's hermetic static-musl host toolchain, self-hosting `dlfcn`, and the in-process ELF64 dynamic loader (`dynlink.c` — a core differentiator enabling static JIT executables to `dlopen()` external/vendor DSOs with recursive `DT_NEEDED`, `$ORIGIN` expansion, and GNU `dlvsym()`), plus freestanding/baremetal execution and cross-platform portability.
- **[DWARF 4 Debug Information Architecture (-g)](./dwarf-debug-info.md)**
  - Source-level debugging in GDB and LLDB across x86-64, AArch64, and RISC-V: `.debug_line` line number program with prologue end markers, `.debug_info`/`.debug_abbrev` DIE hierarchies for functions, variables, and types, and frame-pointer preservation under `-g`.

---

## 2. IR, Register Allocation & Optimization Passes

- **[Two-Pass IR & Register Allocation](./ir-and-regalloc.md)**
  - `Instr` 528-opcode representation (call args / inline-asm operands carried in-stream via `OP_CALL_ARG`/`OP_ASM_ARG`/`OP_ASM_LABEL`; `IRCallArgs`/`IRAsmArgs` side tables removed), virtual-to-physical register mapping, reserved registers (`%rsp`/`%rbp` (stack), `%rdx` (struct returns), `%rcx` (shift count/`cl`); `%r10`/`%r11` are allocatable), and loop live-range extensions.
- **[Textual IR Format (zir) & Hosted Registry](./ir-text-format.md)**
  - M1 producer-facing IR: `zir 1.0` spec in `docs/ir_text_format.md`, 68-op hosted registry (59 producer / 9 loader-internal), loader-synthesized frame model, reserved noalias/drop metadata.
- **[Optimization Passes & Safety Invariants](./optimization-passes.md)**
  - Active passes (`constant_fold`, `peephole`, `flag_dce`, `dce`, `copy_prop`, `dse`, `escape`, `cse`, `sccp`, `gvn`, `adce`, `licm`, `loop_unswitch`, `loop_idiom`, `loop_delete`, `branchless`, `strength_reduction`, `branch_simplify`, `loop_peel`, `loop_fusion`, `loop_collapse`, `auto_vectorize`, `slp_vectorize`, `loop_unroll`), the `OP_ASM` inline-asm barrier contract (CSE/copy-prop reset, GVN `mf_reset`, clobber spill + operand `forbidden_mask`), sub-8-byte stack store invalidation in `mem2reg`, and two-pass `IRArena` rebuild in `licm`.

---

## 3. ABI & Multi-ISA Backends

- **[System V AMD64 ABI & Struct Calling Conventions](./abi-sysv-x86_64.md)**
  - Integer (`%rdi`..`%r9`) and FP (`%xmm0`..`%xmm7`) register passing, stack arguments, variadic `va_start` spilling, struct by-value (`<=8B`, `9-16B`, `>16B`), and hidden pointer (`sret`) returns for `>16B` structs (direct & indirect calls).
- **[Multi-ISA Backends (x86-64, AArch64, RISC-V)](./isa-backends.md)**
  - `ZeroCCISABackend` vtable dispatch, JIT machine code emission vs AOT `.s` assembly emission, target architecture refactoring roadmap (native CPU & baremetal), standalone `zero_gpu` repository boundary, parallel call argument setup (`push`/`pop` & `%r11` indirect call scratch), and ELF/JIT relocation resolution.
- **[Global Variables, Data Section & Pointer Relocations](./global-data-relocs.md)**
  - File-scope initializers (scalars, IEEE-754 floats, aggregate/designated init, char arrays from strings), `ZeroCCDataReloc`, JIT data-page patching, and AOT `.rela.<sec>` emission.
- **[Static TLS (`_Thread_local`) Support](./tls-static.md)**
  - `ZeroCCTLSBackend` declare/finalize, `OP_TLS_LEA` lowering via `ir_emit_global_addr`, the x86-64 initial-exec idiom (`mov %fs:0` + `lea $var@tpoff` with `R_X86_64_TPOFF32`), `.tdata`/`.tbss` sections & symbols, and the JIT data-section fallback.
- **[Scalar Float Pipeline (x86-64) & WSL2 RX-Page 128-Byte Read Limitation](./scalar-float-x86.md)** (including SysV x87 extended precision)
  - Double-width scalar FP model, `VLOADSS/SD`/`VSTORESS/SD` emitters (movss/movsd + widen/narrow), XMM-vs-VEC classing of scalar V-loads, and the WSL2 GPF on 16-byte reads from RX pages (why float negation is `0.0 - x`).
- **[Integrated Inline Assembly Roadmap](./inline-assembly-roadmap.md)**
  - Phased architecture for Clang-style integrated inline assembly: Phase 1 AOT constraint solving and passthrough, Phase 2 lightweight JIT integrated assembler leveraging existing ISA emitters, and Phase 3 `asm goto` / advanced extensions.
- **[RV32 64-bit Integer (long long) Support Roadmap](./rv32-i64-roadmap.md)**
  - Four-phase plan for 64-bit (lo,hi) GPR pair arithmetic, psABI calling conventions, libgcc `__*di3` division/modulo helpers, and `zero_san` width-8 checks.
- **[Multi-ISA Target Architecture & Modular Backend Roadmap](./target-abstraction-roadmap.md)**
  - Architectural roadmap for decoupling ZeroCC's multi-ISA backends via TargetTraits, table-driven regalloc, modular linker ops, baremetal CPU support, and independent `zero_gpu` repository boundary.

---

## 4. Build, Testing & Verification Workflows

- **[Build, Test & Verification Guide](./build-and-verification.md)**
  - Makefile targets (`make all`, `make test`, `make rebuild`), running single tests, verifying AOT (`-o`) vs JIT (`--run`), and automated C99/C11 & ABI verifiers (`tools/c11/test_c11.py`, `tools/vla/test_vla.py`, `tools/sret_verifier.py`, `tools/struct_abi_verifier.py`).
- **[GCC c-torture Conformance Gate](./c-torture-gate.md)**
  - Differential conformance gate against the vendored 3,940-test `gcc.c-torture` corpus (`tools/torture_run.py`, `make test-torture`), scope/skip rules, `-std=c99/-c11 -pedantic-errors` `REJECT` triage, and the ratcheting [`test/torture/baseline.json`](../../test/torture/baseline.json) (Sprint 247: `PASS: 3,811` of 3,940; non-PASS buckets `EXPECTED-REJECT: 4`, `SKIP-TARGET: 14`, `SKIP-SUPPORT: 87`, `SKIP-REFSEM: 9`, `REF-BUG: 11`, `SKIP-BOGUS: 1`, `SKIP-UB: 1`, `NO-REF: 1`, `SKIP-PTR: 1`).
- **[Performance Measurements & the JIT-vs-GCC Claim](./perf-measurements.md)**
  - Measured per-pass optimizer costs (`--profile-opts`) before/after the Sprint 35 CFG migration, the retracted "~78× faster than GCC" claim with the re-measured JIT-vs-GCC matrix, the mem2reg cost analysis, the 16-bit temp-id OOB bugs, and recent generated-code measurements with separate native and guest-instruction readouts.

---

## 5. Design Notes & Planned Work

- **[Hermetic Toolchain & Release Roadmap](./hermetic-toolchain-roadmap.md)**
  - Stream 7 task map, opt-in Alpha/Beta criteria, and the separate scorecard for replacing installed GCC.

- **[Target-Side Sanitizer (`zero_san`) — Design & Roadmap](./sanitizer-roadmap.md)**
  - Analysis & phased roadmap for an *optional, parked* target-side safety feature: codegen-first UBSan-lite **signed-integer-overflow** checks (`OP_OVF_TRAP`, both x86-64 emitters), the traced clean-value / REX.W soundness invariants, the `zero_san/` + `src/zero_cc/san/` layout, runtime-follows-link-mode trap targets, and why bounds / leaks / ASan / LSan are scoped out.

