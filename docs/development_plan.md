# ZeroCC Development Plan

ZeroCC is a C99/C11/C23 compiler with JIT and AOT paths for x86-64, AArch64, AArch32, RV64 and RV32. The C kernel stays the optimizer and code generator; the Python frontend produces textual IR.

[Changelog](./CHANGELOG.md) · [Architecture](./ARCHITECTURE.md) · [OKF](./okf/index.md) · [Support matrix](../README.md#support-matrix) · [Joint hardening plan](./joint_hardening_plan.md)

This plan describes priorities and the evidence needed to advance them. For active and parked claims and landing order, see the generated [IN-FLIGHT.md](../IN-FLIGHT.md) index of `in-flight/NNN.md` claim files; closed work is in git history (`git log --grep='Sprint NNN'`). For what changed, see the [changelog](./CHANGELOG.md).

## Roadmap: options, not commitments

Confirmed wrong-code or ABI defects come first. Overlapping claims block a slice; unrelated lanes do not. The maintainer selects and claims the next slice before implementation.

| Lane | Next bounded option | Evidence required before calling it complete |
| --- | --- | --- |
| Correctness | Fix confirmed wrong-code or ABI defects in separate patches, each with a regression named for the bug. | GCC comparison at `-O0` to `-O3` across JIT, raw AOT and GNU text where supported. Reopen an unreproduced report only when new evidence supports a reproducible case. |
| Joint hardening | Follow the [joint hardening plan](./joint_hardening_plan.md) for subsystem-boundary contracts. | Per-joint differential gate, as that plan sets out. |
| Vectorizer | Pick the next measured SVE, RVV, NEON or AVX-512 gap from the [refusal notes](./okf/optimization-passes.md). | Positive and refusal cases, raw/text parity, target execution and preserved scalar semantics. |
| Frontend / IR | Further typed-Python or `!drop` ownership work on top of `zir 1.0`, M2 and the landed M3 `!noalias` slice. `!drop` is still reserved and unconsumed. | C/IR or CPython parity and independent tests before a pass consumes a new fact. |
| Linux packaging / release | Finish the [Stream 7](./okf/hermetic-toolchain-roadmap.md) Alpha evidence. The scorecard is an evidence index, not a release decision. | Run against installed artifacts and project tests. |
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

See the README's [test results](../README.md#test-results) for named gate snapshots and the landing commits / [changelog](./CHANGELOG.md) for sprint-specific evidence. A named snapshot does not establish that every suite passed at the current HEAD.

Known constraints live in the [README](../README.md#known-limitations-summary) and the [toolchain roadmap](./okf/hermetic-toolchain-roadmap.md): the own ELF linker supports static executables and x86-64 static PIE, not ELF shared output; nested-function activation contexts are opt-in on Linux x86-64 SysV AOT; 32-bit coverage is narrower; Windows and macOS output is structurally checked, not natively executed beyond the 900 evidence. The [change-to-gate map](../AGENTS.md#6-change-class-to-gate) determines what to rerun.

[License](../LICENSE).
