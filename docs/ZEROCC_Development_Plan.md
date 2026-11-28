# ZeroCC Development Plan

## Project Overview

ZeroCC is a multi-ISA C99/C11/C23 compiler targeting x86-64, AArch64, AArch32, RISC-V 64, and RISC-V 32 with both an in-memory `W^X` JIT (`--run`) and AOT assembly/ELF backends (`-S`, `-c`, `-o`).

- **Knowledge Graph Navigator**: [`docs/okf/index.md`](./okf/index.md)
- **Full Changelog**: [`docs/CHANGELOG.md`](./CHANGELOG.md) — per-sprint entries through Sprint 283

## ✅ Completed Features (summary)

ZeroCC is feature-complete for a freestanding C99/C11/C23 compiler with GNU extensions across all five target ISAs. Full per-sprint detail lives in [`docs/CHANGELOG.md`](./CHANGELOG.md); architectural invariants live in [`docs/okf/`](./okf/index.md).

### Frontend & language
- C99/C11/C23 dialects (`-std=c99/gnu99/c11/gnu11/c17/gnu17/c23/gnu23`, default gnu11), `__STDC_VERSION__` driven by dialect
- Preprocessor: `#include`/`#define`/`#if`/`#pragma`/`#warning`/`#error`/`#embed`, `-E` mode, virtual headers (`<stdatomic.h>`, `<stdnoreturn.h>`, `<threads.h>`, `<pthread.h>`, `<stdbool.h>`)
- C23: `true`/`false`, `nullptr`, `constexpr`, `typeof`/`typeof_unqual` (+ dependent params), empty `{}` initializers, `[[attr]]` attributes, `wb`/`uwb` bit-precise suffixes, static/constexpr compound literals, `()` empty parameter lists
- C11: `_Thread_local` (static TLS), `_Atomic`/`<stdatomic.h>`, `_Alignas`/`_Alignof`, `_Noreturn`, `_Static_assert`, `_Generic`, `<threads.h>`/`pthread_*`, `_Complex` (C99 + GNU integer complex)
- GNU extensions: statement expressions, labels-as-values/computed goto, nested functions + trampolines, K&R definitions, `__builtin_*`, `__attribute__((aligned/section/alias/vector_size/ms_abi/sysv_abi))`, asm labels, digit separators

### IR, optimization & codegen
- 385-opcode flat `Instr` IR (non-SSA, lazy versioned CFG + dominators), call args and inline-asm operands carried in-stream via `OP_CALL_ARG`/`OP_ASM_ARG`/`OP_ASM_LABEL` (side tables removed)
- `-O0`…`-O3` (default `-O1`): constant folding, DCE, copy propagation, mem2reg, CSE, GVN (TBAA), SCCP, LICM, branchless, strength reduction, branch simplify, loop unroll (full + partial w/ remainder peel), auto-vectorize, small-function inlining
- `-flto`: cross-TU inlining, IPCP, global constant propagation, dead branch/function/global elimination
- SIMD auto-vectorization: SSE2/SSE4.1, AVX2, AVX-512 (EVEX, opmasks), NEON, SVE/SVE2, RVV 1.0; vendor intrinsics `<immintrin.h>`, `<arm_neon.h>`
- `__int128`/`__uint128_t`/`__float128`, two-unit ABI, `__builtin_{add,sub,mul}_overflow`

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
- Full self-hosting: all 76 TUs compile with `zerocc -c`; 3-stage bootstrap Stage 1 == Stage 2 bit-for-bit identical (`53,553,224 bytes`); own-linker self-hosting fixed point identical

## 📊 Test & Verification Coverage

Exact per-case counts ratchet in baseline files (`test/*/baseline.json`); status here is the current HEAD state.

| Suite | Command | Status |
|-------|---------|--------|
| Main regression (unit, semantic, ABI, JIT, AOT, asm) | `make test` | ✅ Pass |
| Optimizer sweep (`-O0..-O3` × JIT + AOT) | `make test-opt` | ✅ Pass |
| zero_san soundness + cross-ISA qemu | `make test-san` | ✅ Pass |
| Baremetal CPU (linker scripts, LMA/VMA) | `make test-baremetal` | ✅ Pass |
| Own linker & archiver (`--zerocc-link`/`--ar`) | `make test-linker` | ✅ Pass |
| Multi-TU driver | `make test-driver` | ✅ Pass |
| GCC c-torture conformance (gcc-15 ref) | `make test-torture` | ✅ Pass |
| C23 differential vs gcc-15 | `make test-c23` | ✅ Pass |
| Preprocessor (-E) differential vs gcc | `make test-preproc` | ✅ Pass |
| Differential fuzzing vs gcc | `make test-fuzz` | ✅ Pass |
| Compile-performance budget | `make test-perf` | ✅ Pass |
| Inline assembly (`-S`/JIT/raw AOT) | `make test-asm` | ✅ Pass |
| Project diff (cJSON/zlib/sqlite3.c) | `make test-project-diff` | ✅ Pass |
| Cross-ISA raw-emitter QEMU (5 ISAs) | `make test-isa-qemu` | ✅ Pass |
| Cross-ISA `__int128` QEMU | `make test-isa128` | ✅ Pass |
| Cross-ISA dynamic loading (`dlopen`) | `make test-dlfcn-isa` | ✅ Pass |
| Self-hosting bootstrap (Stage 1 == Stage 2) | `make test-self-host*` | ✅ Pass |
| Self-hosting audit (76 TUs) | `make audit-self-host` | ✅ Pass |
| PE/COFF battery | `make test-pe` | ✅ Pass |
| Mach-O battery | `make test-macho` | ✅ Pass |
| AVX-512 encoding differential | `make test-avx512` | ✅ Pass |
| ABI interop (zerocc.o ↔ gcc.o) | `make test-abi-interop` | ✅ Pass |
| Loop unroll verifier | `make test-loop-unroll` | ✅ Pass |
| Type-tag verifier (I1–I10) | `tools/verify/type_tag_verifier.py --verify-all` | ✅ Pass |
| C style checker | `tools/verify/style_check.py` | ✅ Pass |
| OKF graph lint | `tools/okf/okf.py lint` | ✅ Pass |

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

Remaining active work streams (architectural detail in `docs/okf/`):

1. **Advanced optimizer**: tail-call optimization, ADCE, SROA/DSE, loop unswitching/peeling/fusion refinements
2. **SIMD vendor intrinsics & wider vectors**: `<immintrin.h>`/`<arm_neon.h>` parity, AVX2/AVX-512, SVE, RVV coverage expansion
3. **Cross-platform portability**: Windows PE/COFF & macOS Mach-O backends are complete; continued hardening of the Linux-host verification harness
4. **GPU compute**: standalone `zero_gpu` repository (PTX & SPIR-V), driven by ZeroCC host binaries via GPU runtime APIs (`libcuda.so`, `libvulkan.so`, `libOpenCL.so`)
5. **Toolchain independence burn-down**: flip x86-64 default to `--zerocc-link`, pin the reference gcc oracle as a build artifact, complete the remaining `zero_san` phases only if the goal shifts to a production toolchain
6. **Type system hardening**: prototype unification, type tags on the IR `Instr` stream (see OKF `frontend-and-types.md`)

## Known Limitations (summary)

- **Imaginary numeric literals** (GNU `200i` suffix): recognized by the lexer; standard `_Complex` expressions fully supported
- **ELF shared-library output**: own linker produces static `ET_EXEC` only; no `ET_DYN` (PE `.dll` and Mach-O `.dylib` writers exist; runtime `dlopen` works via `dynlink.c`)
- **Linker script grammar subset**: `MEMORY`, `ENTRY`, `SECTIONS` placement, `PROVIDE`/`PROVIDE_HIDDEN`, boundary symbols; no GNU `ld` `PHDRS`, overlays, input-section sorting, or wildcards
- **Object formats**: ELF64/ELF32 natively; PE/COFF and Mach-O via dedicated writers (not yet in ZeroCC's own generic linker)
- **zero_rt surface**: freestanding runtime only; heavyweight POSIX APIs (signals, locale, BSD sockets, robust thread attributes) require host musl libc
- **Non-SSA linear IR**: flat `Instr` array with lazy CFG/dominators — SCCP (Sprint 237) and PRE (Sprint 226) are implemented, but full SSA-dependent global transformations are not; conservative inlining/unrolling filters apply

## License

ZeroCC is released under the MIT License. See the `LICENSE` file for details.
