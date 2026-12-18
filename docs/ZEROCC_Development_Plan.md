# ZeroCC Development Plan

Current through Sprint 692 and the subsequent Develop 680 landing (2026-12-17). ZeroCC is a C99/C11/C23 compiler with JIT and AOT paths for x86-64, AArch64, AArch32, RV64 and RV32. The C kernel stays the optimizer and code generator; the Python frontend produces textual IR.

[Live claims](../IN-FLIGHT.md) · [Changelog](./CHANGELOG.md) · [Architecture](./ARCHITECTURE.md) · [OKF](./okf/index.md) · [Support matrix](../README.md#support-matrix)

## Current board

| Status | Work |
| --- | --- |
| Active claim | **Develop 693:** RISC-V FP mixed-width vectorization behind explicit Zvfhmin opt-in. See [IN-FLIGHT.md](../IN-FLIGHT.md); not shipped on `main`. |
| Landed | **Develop 680:** unit-stride mixed-width integer loads/stores on SVE and RVV; shipped in `3deaaa2f`. Scalable FP mixtures are outside that change. |
| Landed | **685–687:** x86-64 scalar `copy_loop`, `fib_calls` and `str_scan`. These three kernels are complete, not a queue. The [measurement record](./okf/perf-measurements.md#recent-generated-code-benchmarks) separates native timings, guest instructions and functional results. |
| Landed | **679, 681–684:** LP64 struct cursor/field reuse; four-column SSE2 and alignment-safe NEON matmul; exact prior-spill reload removal; AArch64 struct `LDP` loads with stores unchanged. **676, 678** fixed raw AArch64 call alignment and AArch32 homogeneous local-aggregate arguments. |
| Landed | **688–689:** README/OKF refresh, legacy graph archived without moving the live SIMD baseline, and nine x86-64 `-O2` text ceilings ratcheted to 6,457 bytes total. The Sprint 467 recovery baseline remains frozen. |
| Landed | **M1/M2:** `zir 1.0` and the hosted registry are in place; the Python v0 frontend retargets through the generated builder. See the [format contract](./ir_text_format.md#11-m1-slice-status). |

## Roadmap: options, not commitments

Finish and validate the active claim before opening overlapping work. Confirmed wrong-code or ABI defects take priority. Otherwise these lanes remain unpicked; the maintainer selects and claims the next slice before implementation.

| Lane | Next bounded option | Evidence required before calling it complete |
| --- | --- | --- |
| Vectorizer | Close the 693 claim before overlapping work; select the next measured SVE/RVV/NEON or AVX-512 gap from the [refusal notes](./okf/optimization-passes.md), not from a benchmark headline. | Positive and refusal cases, raw/text parity, target execution and preserved scalar semantics. |
| Frontend / IR | Pick a small M3 ownership-metadata slice (`!noalias` / `!drop`) or typed Python lists. M3 extends M2; neither slice is implementation work yet. | Show C/IR or CPython parity and independent tests before a pass consumes a new fact. |
| Linux packaging / release | Finish the [Stream 7](./okf/hermetic-toolchain-roadmap.md) Alpha evidence: pick a real-world project smoke, close support-policy gaps, or refresh scorecard evidence. Keep 32-bit work opportunistic unless separately picked. | Run against installed artifacts and project tests; the scorecard is an evidence index, not a release decision. |
| Portability / ABI | Select native Windows/macOS execution proof or AArch64 long-double external ABI work. Linux foreign-loader success is not native-host proof; AArch64 bundled binary128 libm calls are excluded today. | Native runtime or independent GCC/musl cross-call oracle, including the unsupported cases. |
| Optimizer / code health | Choose the next measured residual (emitter parity, type-tag/representation audit, or generic optimization). Don't reopen the three landed scalar kernels without a fresh measured gap. | Narrow repro or before/after measurement, fixed reference, no collateral codegen change. |

The standalone GPU compiler stays a separate effort. See the [previous detailed plan](https://github.com/wxcdart/qnz_c_compiler/blob/4892d01d289d28009441fa06b8bb4006cc8f4d90/docs/ZEROCC_Development_Plan.md) for archived task history, not the live queue.

## Standing decisions

- **Main is the landing branch.** Use the shared claims, exact-tree validation and landing order in [AGENTS.md](../AGENTS.md#9-working-in-parallel). Preserve concurrent claims and report skipped or unfinished gates as such.
- **Stable IR names, not enum numbers.** Opcode names are append-only. A producer names values and types, not frame offsets or ABI registers; the loader owns frame and call layout. The [stability rules](./ir_text_format.md#12-stability-criteria) govern additions and compatibility.
- **No default compiler switch on partial evidence.** Preserve the no-toolchain fallback and system-linker path. Opt-in Alpha, Beta and replacing a present GCC have different criteria. See [Stream 7 release tiers](./okf/hermetic-toolchain-roadmap.md#release-readiness-tiers-task-710).
- **Keep runtime correctness, timing and size separate.** The x86 runperf CI ceiling checks text bytes and output checksums, not elapsed time. Read [verification](./okf/build-and-verification.md) for scope, and [benchmarks](./okf/perf-measurements.md#recent-generated-code-benchmarks) for measured workloads.

## Verification and limits

The Sprint 687 snapshot recorded 454/454 native, 324/324 driver, 1,131/1,131 strict AOT IR, and 529/529 raw five-ISA cases at each of `-O2` and `-O3`. Sprint 689 passed all nine tightened text ceilings with matching checksums. These are named snapshots, not an all-suite pass at today's HEAD.

Known constraints and install instructions live in the [README](../README.md#known-limitations-summary) and the [toolchain roadmap](./okf/hermetic-toolchain-roadmap.md): the own ELF linker supports static executables and x86-64 static PIE, not ELF shared output; 32-bit coverage is narrower; the bundled AArch64 long-double boundary remains excluded. The [change-to-gate map](../AGENTS.md#6-change-class-to-gate) determines what to rerun.

[License](../LICENSE).
