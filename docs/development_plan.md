# ZeroCC Development Plan

Current through `main` at `10461b4e` (Sprint 945 landing, 2026-12-21). ZeroCC is a C99/C11/C23 compiler with JIT and AOT paths for x86-64, AArch64, AArch32, RV64 and RV32. The C kernel stays the optimizer and code generator; the Python frontend produces textual IR.

[Live claims](../IN-FLIGHT.md) · [Changelog](./CHANGELOG.md) · [Architecture](./ARCHITECTURE.md) · [OKF](./okf/index.md) · [Support matrix](../README.md#support-matrix) · [Joint hardening plan](./joint_hardening_plan.md)

This page records board status. A claim is not a fix, and a landed sprint is only as verified as its own gate record in [IN-FLIGHT.md](../IN-FLIGHT.md) and the [changelog](./CHANGELOG.md).

## Current board

| Status | Work |
| --- | --- |
| Active claim | **905:** x86-64 `int64_t:64` bit-field brace initializer is zeroed. Reproduced against GCC on `c3e8088e`; no fix has landed. |
| Active claim | **906:** signed `__int128:33` bit-field comparison with `long long` disagrees with GCC. Reproduced on `c3e8088e`; no fix has landed. Sprint 933's precision-reduction fixture does not cover either 905 or 906. |
| Active claim, parked | **917:** MinGW-only native Win64 unwind test harness. Test tooling only; not being worked. |
| Active claim | **944:** this page renamed from `ZEROCC_Development_Plan.md` and refreshed. Markdown only. |
| Closed, not fixed | **907:** the reported `int64_t:33` by-value corruption did not reproduce in a 576-declaration sweep, and the original declaration and function bodies were never available. No compiler change. |
| Landed | **935–938, 940:** own-linker repairs: unknown script region is an error, explicit section addresses and `(NOLOAD)` extents are honored, layout freezes at VMA assignment, and the x86-64 static PIE reservation comes from the final layout. **920, 928, 934** fixed ARM GOT synthesis, external `SHN_COMMON` symbols and `.bss` alignment gaps. |
| Landed | **912–914:** bundled x86-64 Linux AddressSanitizer for stack/global, live heap bounds and quarantined use-after-free, with no host libasan. **919, 921, 925, 930** are the related host-ASan portability, leak and package-neon staging fixes. |
| Landed | **922, 923, 924, 926, 939:** AArch32 and RISC-V text and ABI repairs: word compare-exchange (ARM and Thumb), fixed integer-pair placement, RISC-V large-frame `s0` save, and ARM/Thumb function interworking. **901–903, 916** repaired RV32 and AArch32 placement and RV64 `va_list`. |
| Landed | **900:** single-TU Win64 PE `-fseh` frames and unwind data. Native Windows Server 2022 evidence is recorded in the board row; Server 2025 is not covered. |
| Landed | **931–933:** `__real__`/`__imag__` compound assignment, union member-switch reinitialization and precision-aware bit-field reduction (Develop). |
| Landed | **909–911, 889, 908, 910:** wide atomics through `zero_rt`, binary128 and decimal helpers in the slim x86-64 bundle, allocator size checks, and 128-bit atomics. |
| Landed | **693:** RISC-V FP mixed-width vectorization behind an explicit `Zvfhmin` opt-in (`050657ba`). Plain V, RV32 and scalable SVE FP mixtures stay refused. |
| Landed | **941–943, 945:** documentation only: joint hardening plan, README current-state audit and the GCC 14.4+ host ASan prerequisite. |

## Roadmap: options, not commitments

Confirmed wrong-code or ABI defects come first, so 905 and 906 sit ahead of everything below. Overlapping claims block a slice; unrelated lanes do not. The maintainer selects and claims the next slice before implementation.

| Lane | Next bounded option | Evidence required before calling it complete |
| --- | --- | --- |
| Correctness | Fix 905 and 906 as separate patches, each with a regression named for the bug. | GCC comparison at `-O0` to `-O3` across JIT, raw AOT and GNU text; 907 only if an original source appears. |
| Joint hardening | Follow the [joint hardening plan](./joint_hardening_plan.md) for subsystem-boundary contracts; the own-linker layout joint is closed with a freeze guard. | Per-joint differential gate, as that plan sets out. |
| Vectorizer | Pick the next measured SVE, RVV, NEON or AVX-512 gap from the [refusal notes](./okf/optimization-passes.md). | Positive and refusal cases, raw/text parity, target execution and preserved scalar semantics. |
| Frontend / IR | Further typed-Python or `!drop` ownership work on top of `zir 1.0`, M2 and the landed M3 `!noalias` slice. `!drop` is still reserved and unconsumed. | C/IR or CPython parity and independent tests before a pass consumes a new fact. |
| Linux packaging / release | Finish the [Stream 7](./okf/hermetic-toolchain-roadmap.md) Alpha evidence. No release is published. The QuickJS-NG, Lua, suckless and nginx smoke gates exist; the scorecard is an evidence index, not a release decision. | Run against installed artifacts and project tests. |
| Portability / ABI | Native Windows/macOS execution proof, and AArch64 long-double external ABI work. Linux foreign-loader success is not native-host proof; AArch64 long-double libm calls are an excluded case in the installed gates. | Native runtime or an independent GCC/musl cross-call oracle, including the unsupported cases. |
| Optimizer / code health | Choose the next measured residual (emitter parity, type-tag/representation audit, or generic optimization). Don't reopen the three landed scalar kernels without a fresh measured gap. | Narrow repro or before/after measurement, fixed reference, no collateral codegen change. |

The standalone GPU compiler stays a separate effort. See the [previous detailed plan](https://github.com/wxcdart/qnz_c_compiler/blob/4892d01d289d28009441fa06b8bb4006cc8f4d90/docs/ZEROCC_Development_Plan.md) for archived task history, not the live queue.

## Standing decisions

- **Main is the landing branch.** Use the shared claims, exact-tree validation and landing order in [AGENTS.md](../AGENTS.md#9-working-in-parallel). Preserve concurrent claims and report skipped or unfinished gates as such. Markdown-only changes need no rerun of earlier gate results when the compiler SHA-256 is unchanged, and main push CI skips them.
- **Stable IR names, not enum numbers.** Opcode names are append-only. A producer names values and types, not frame offsets or ABI registers; the loader owns frame and call layout. The [stability rules](./ir_text_format.md#12-stability-criteria) govern additions and compatibility.
- **No default compiler switch on partial evidence.** Preserve the no-toolchain fallback and system-linker path. Opt-in Alpha, Beta and replacing a present GCC have different criteria. See [Stream 7 release tiers](./okf/hermetic-toolchain-roadmap.md#release-readiness-tiers-task-710).
- **Keep runtime correctness, timing and size separate.** The x86 runperf CI ceiling checks text bytes and output checksums, not elapsed time. Read [verification](./okf/build-and-verification.md) for scope, and [benchmarks](./okf/perf-measurements.md#recent-generated-code-benchmarks) for measured workloads.
- **Reference compiler.** Differential gates use the pinned Bootlin GCC 15.3 (stable 2026.08-1) in CI; host development builds need GCC 14.4 or newer.

## Verification and limits

The README's [test results](../README.md#test-results) record board-recorded snapshots: 583/583 native and 566/566 driver on Sprint 940, strict own-linker 90/90 on Sprint 940, and strict five-ISA 725/725 on Sprint 939. Sprint 940's push CI passed all three hosted jobs. These are named snapshots, not an all-suite pass at today's HEAD, and Markdown-only sprints since then ran no hosted CI.

Known constraints live in the [README](../README.md#known-limitations-summary) and the [toolchain roadmap](./okf/hermetic-toolchain-roadmap.md): the own ELF linker supports static executables and x86-64 static PIE, not ELF shared output; nested-function activation contexts are opt-in on Linux x86-64 SysV AOT; 32-bit coverage is narrower; Windows and macOS output is structurally checked, not natively executed beyond the 900 evidence. The [change-to-gate map](../AGENTS.md#6-change-class-to-gate) determines what to rerun.

[License](../LICENSE).
