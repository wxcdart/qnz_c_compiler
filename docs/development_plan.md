# ZeroCC Development Plan

ZeroCC is a C99/C11/C23 compiler with JIT and AOT paths for x86-64, AArch64,
AArch32, RV64 and RV32. The C kernel stays the optimizer and code generator;
the Python frontend produces textual IR.

[Changelog](./CHANGELOG.md) · [Architecture](./ARCHITECTURE.md) ·
[OKF](./okf/index.md) · [Support matrix](../README.md#support-matrix) ·
[Joint hardening plan](./joint_hardening_plan.md) ·
[Windows neighborhood](./windows.md) ·
[Darwin neighborhood](./darwin.md) ·
[zero_rt plan](./zero-rt-plan.md)

This plan describes priorities, sequencing, and the evidence needed to advance
them. It is a reviewed snapshot, not the live queue: for active and parked
claims and landing order, see the generated [IN-FLIGHT.md](../IN-FLIGHT.md)
index of `in-flight/NNN.md` claim files. Closed work is in git history
(`git log --grep='Sprint NNN'`); what changed is in the
[changelog](./CHANGELOG.md).

## Current board

Reviewed 2027-01-02 after Sprint 1657 (`09031c7c`). Since the Sprint 1440
review, the joint-hardening program has closed **Joints 5, 6, 10, 12, 13,
and 14** alongside **Joints 1, 2, 3, and 8**:
- **Joint 5 (Driver / link-mode table, 1474–1618)**: prioritized ctors/dtors,
  declarative mode table, `zc_driver_mode_validate()`, 14 mode-conflict checks,
  `--levels 0 1 2 3` `make test-driver-matrix` (`0` silent cells), and per-push
  CI wiring.
- **Joint 6 (IR contracts, 1505–1541)**: IR symbol binding/visibility, `ZcTypeRef`
  + unbounded temp-tag table, and full 5-bit `ZcOpSig` payload-mask containment
  across all 545 opcodes (`ir_contract_check.py` 25 contracts).
- **Joint 10 (PIC & own-linker `ET_DYN`, 1509–1522, 1621, 1626–1630, 1657)**:
  `ZcAddrMatClass` classifier, x86-64 full PIC + IE/GD TLS + `zero_rt_pic.a`,
  AArch64 & RV64 PIC-lite, hermetic own-linker `ET_DYN` (`-shared --zerocc-link`
  and empty-`PATH` fallback) on x86-64, AArch64, and RV64, plus AArch32 PIC
  (ARM + Thumb-2 literal-pool `R_ARM_REL32`/`R_ARM_GOT_PREL`).
- **Joint 12 (`record_repr.h`, 1523–1567)**, **Joint 13 (emitter decision
  parity Slices 13.1–13.3 + CI, 1617–1622, 1657)**, and **Joint 14 (optimizer
  memory/trap/alias/strict-FP contracts + CI, 1488–1501)**.
- **Platforms & target milestones**: Windows LLP64 + UCRT routing (1583–1586);
  Darwin Mach-O rebase/bind, `__DATA_CONST`, arm64 stack varargs, x86-64 native
  CI smoke + `___stdoutp`/`__mod_term_func` fixes (1593–1612, 1620, green on
  GitHub CI); Joint 15 target float model & Cortex-M0 ARMv6-M (1546–1655); ELF
  32-bit symbol indices >65535 (1633); AArch32 `pcs` attribute mixed signatures
  (1635); reloc-table fail-closed cap (1619); README/ARCHITECTURE.md refresh
  (1651, 1653–1654); and formal V&V assurance layer recorded (1501).

Live claim status and expiry live only in the `in-flight/NNN.md` claim files
and the generated `IN-FLIGHT.md` index — prose here does not restate them, so
it cannot drift from the board. Streams land hourly, so recheck `IN-FLIGHT.md`
before claiming or reporting status.

The remaining open joints are:

| Joint | State | Next bounded step |
| --- | --- | --- |
| 15 — One float model per target & environment | 15a–15g landed through Sprint 1652 (RV32 soft float + no-M + soft complex, bare-metal `sqrt`/`fma`, Cortex-M0 ARMv6-M bare-metal/soft-float/packed/DWARF/QEMU boot); 15h environment review/probe landed Sprint 1655. | Execute 15h-1..15h-5 (single environment value, `-eabi` bare-metal, AArch64/RV64 bare-metal startup/runtime, Cortex-M0 `-S`/link/`.debug_frame`, sNaN call-path bits). |
| 11 — One ABI classification per target | Slices A–G landed; all 5 Linux ISAs at **0** known-wrong rows in `abi_matrix_known_wrong.txt` (only `win64`: `182` `compile-nest` rows remain, parked on Joint 7.2). | Slice H (delete remaining old copies, file-header contracts) + Win64 `compile-nest` after Joint 7.2. |
| 7 — Nested-function contexts | Slice 7.1 landed (Sprint 1614, CI-wired Sprint 1618: `STB_LOCAL` linkage, `-shared` W^X pool, static/PIE/shared/multi-TU/`--zerocc-link`/edge/8-rejection checks via `make test-nested-pool`). | Slice 7.2 (`ms_abi` `r10` static chain per `docs/ms_abi_nested_functions.md`, unlocking the 182 Win64 rows) and Slice 7.3 (cross-ISA W^X pools + default-on evaluation). |
| 4 — Virtual headers / sysroot precedence | Active front. Cohorts through `unistd.h`/`time.h` (1433–1434), `float.h`/`statx`/`ucontext.h` (1609–1611), and Darwin `__stdinp`/`__stdoutp`/`__stderrp` (1620) landed. | Continue remaining cohorts to parity or explicit exclusion with a reason; split `virtual_headers.h` per family on touch. |
| 9 — Declaration and type identity | Bug queue landed (1066–1073, 1075). | Extraction/corpus follow-through only (one declarator loop, flat typedef/enum tables); reopen on a new instance. |

Confirmed wrong-code or ABI defects still come first, in their own sprints,
ahead of the extraction or inventory that found them. A rule counts as
migrated only when both consumers use the shared decision, the old copies are
gone, and the interop checks still pass — a green run alone is not done.

## Roadmap lanes

| Lane | Next bounded option | Evidence required before calling it complete |
| --- | --- | --- |
| Correctness | Fix confirmed wrong-code or ABI defects in separate patches, each with a regression named for the bug. | GCC comparison at `-O0` to `-O3` across JIT, raw AOT and GNU text where supported. Reopen an unreproduced report only when new evidence supports a reproducible case. |
| Vectorizer | Pick the next measured SVE, RVV, NEON or AVX-512 gap from the [refusal notes](./okf/optimization-passes.md). | Positive and refusal cases, raw/text parity, target execution and preserved scalar semantics. |
| Frontend / IR | Further typed-Python or `!drop` ownership work on top of `zir 1.0`, M2 and the landed M3 `!noalias` slice. `!drop` is still reserved and unconsumed. | C/IR or CPython parity and independent tests before a pass consumes a new fact. |
| Linux packaging / release | Finish the [Stream 7](./okf/hermetic-toolchain-roadmap.md) Alpha evidence. The scorecard is an evidence index, not a release decision. | Run against installed artifacts and project tests. |
| Portability / ABI | [Windows neighborhood](./windows.md) (LLP64/UCRT landed 1583–1586; wider native execution beyond Sprint 917 unwind harness) and [Darwin neighborhood](./darwin.md) (x86-64 native CI green post-Sprint 1620; arm64 ad-hoc `LC_CODE_SIGNATURE` needed for Apple Silicon native execution). | Native Windows CI execution beyond Sprint 917 + DLLs; native Apple Silicon execution with `LC_CODE_SIGNATURE`. |
| Optimizer / code health | Joint 14 contracts closed (1501); formal V&V (SMT translation validation on ZIR, executable ZIR semantics) attaches as the cross-cutting assurance layer. | Narrow repro or before/after measurement, fixed reference, no collateral codegen change. |

The standalone GPU compiler stays a separate effort. See the
[previous detailed plan](https://github.com/wxcdart/qnz_c_compiler/blob/4892d01d289d28009441fa06b8bb4006cc8f4d90/docs/ZEROCC_Development_Plan.md)
for archived task history, not the live queue.

## Sequencing: hardening, then aports, then kernel

The agreed order is to finish the hardening plan before starting an aports
plan. The smoke ladder (Lua, suckless, nginx, OpenSSL, the OpenSSH probe, and
the pinned project smokes) already exercises real C code standalone; the
aports ladder is that program grown up into Alpine recipes with dependency
order, and it will mostly rediscover joint bugs at higher cost until the
funnels are done. Neither ladder is queued by this plan — each tier needs a
maintainer pick and its own claims.

1. **Hardening first.** Joints 5, 6, 10 (full PIC + own-linker `ET_DYN` +
   AArch32 PIC), 12, 13, and 14 are done; remaining hardening is Joint 15h,
   Joint 7.2/7.3, Joint 11 Slice H, and Joint 4 cohorts/exclusions. Windows
   ([windows.md](./windows.md)) and Darwin ([darwin.md](./darwin.md)) are
   target neighborhoods sequenced executable-first without gating the
   hardening program. Header parity (Joint 4) is a prerequisite for arbitrary
   userland packages; Joint 10's PIC/shared support now satisfies the dynamic
   userland prerequisite.
2. **Aports ladder.** ZeroCC as the C compiler for Alpine `aports` recipes,
   count-based over the C subset (C++ packages are out of scope): a static
   base first (toybox, apk-tools, OpenSSL, zlib, xz), then a zerocc-built
   musl `libc.a` probe, then a dynamic base (Joint 10 PIC/shared prerequisite
   satisfied), then widening C-subset coverage.
3. **Kernel probe last.** A kernel translation-unit probe, then a Kbuild
   smoke only if the probe is close. The kernel is GNU C with heavy inline
   asm, section attributes, and its own flag surface — a different blocker
   set from userland (asm constraints and `asm goto`, attributes, Kbuild flag
   acceptance without silent-ignore), and it is not gated on Joint 10. It is a
   separate boss after the Alpine userland ladder, not part of it.

## Standing decisions

- **Main is the landing branch; landings serialize through the lease.**
  Claims are per-sprint files on `main` with exact-file `touch` globs;
  speculative local work and gates proceed in parallel, and the FIFO landing
  lease (`tools/verify/landing_lease.py`, Sprints 1020/1026) serializes only
  the final rebase → regate → push window. Landing order is not work order:
  do claimed work locally now, rebase and regate before landing, and never
  idle a lane behind another lane's landings. There is no direct-push
  fallback when the atomic lease update is rejected. See
  [AGENTS.md](../AGENTS.md#9-working-in-parallel) for claims, the gate-scope
  decision table, and exact-tree validation; report skipped or unfinished
  gates as such.
- **Windows is a neighborhood, MinGW-w64 + UCRT first** (Sprint 1324):
  executable-first, native Windows CI execution as the evidence bar, DLLs
  after Joint 10 classification. MSVC tooling compatibility is
  a later layer, not the entry point. See [windows.md](./windows.md).
- **Darwin is a neighborhood, `libSystem` dynamic-only** (Sprint 1593):
  x86-64 native CI (`darwin-native`) is green post-Sprint 1620; arm64 native
  execution on Apple Silicon is gated on ad-hoc `LC_CODE_SIGNATURE`. See
  [darwin.md](./darwin.md).
- **Formal V&V is a cross-cutting assurance layer** (Sprint 1501):
  SMT translation validation on ZIR, executable ZIR semantics, and
  solver-checked placement/encoding tables attach to existing joints rather
  than forming a separate joint or CompCert-style rewrite.
- **One canonical type view for classification** (Sprint 1299):
  `abi_view.h` adapts both `ZeroCCType` and `TypeInfo` to leaf windows;
  placement rules read the view, never a second member walker. Joint 9
  identity comparisons and the Joint 12 representation contract read the
  same view. Interning/hash-consing and twin-walker deletion outside SysV
  are not yet named slices.
- **Readability is folded into the joints** (Sprint 1221), not a separate
  joint: split-on-touch under the file-size ceiling, file-header contracts
  stating what decision a file owns, and generated tables over hand-written
  repetition.
- **Vendored dependencies are deliberate-update.** Every vendored tree
  (musl, musl-cross, BearSSL, QuickJS, c-torture, gcc.dg, Ryu) carries a
  provenance/version/license README and a checksum-verified update script
  (Sprints 1227/1229/1271/1293). Smoke and test corpora are pinned tests:
  upgrading one changes the test and requires its own sprint with smoke or
  baseline re-verification. Ryu is a real `zero_rt` runtime dependency.
- **Stable IR names, not enum numbers.** Opcode names are append-only. A
  producer names values and types, not frame offsets or ABI registers; the
  loader owns frame and call layout. The
  [stability rules](./ir_text_format.md#12-stability-criteria) govern
  additions and compatibility. No C builder API until a C producer appears;
  the verifier is a real trust boundary.
- **No default compiler switch on partial evidence.** Preserve the
  no-toolchain fallback and system-linker path. Opt-in Alpha, Beta and
  replacing a present GCC have different criteria. See
  [Stream 7 release tiers](./okf/hermetic-toolchain-roadmap.md#release-readiness-tiers-task-710).
- **Keep runtime correctness, timing and size separate.** The x86 runperf CI
  ceiling checks text bytes and output checksums, not elapsed time. Read
  [verification](./okf/build-and-verification.md) for scope, and
  [benchmarks](./okf/perf-measurements.md#recent-generated-code-benchmarks)
  for measured workloads.
- **Outside contributions come through PRs** (Sprint 1391,
  [CONTRIBUTING.md](../CONTRIBUTING.md)): MIT confirmation in the PR, no
  CLA, sprint number assigned at merge, maintainer sign-off for IR/ABI
  changes. First instance: PR #2 landed as Sprint 1394 with contributor
  authorship preserved. Own agents still trunk-land through the lease.
- **Gate selection fails closed** (Sprints 1403–1405): no tested-base
  evidence after a rebase means the full gate; the gate cache key binds
  build flags and compiler bytes and excludes gate-control metadata; one
  claim parser serves checker and selector. Plan prose must not restate
  claim status or expiry (Sprint 1390 lint in `check_claims.py`).
- **Reference compiler.** Differential gates use the pinned Bootlin GCC 15.3
  (stable 2026.08-1) in CI; host development builds need GCC 14.4 or newer.

## Verification and limits

See the README's [test results](../README.md#test-results) for named gate
snapshots and the landing commits / [changelog](./CHANGELOG.md) for
sprint-specific evidence. A named snapshot does not establish that every suite
passed at the current HEAD, and CI green is claimed only when observed.

Nightly provisioning is proven: the 2026-12-25 scheduled Nightly's sanitizer
sweep ran 870 ok / 0 FAIL (against 726 ok / 144 FAIL, all provisioning, on
2026-12-24), closing Sprints 1104/1199. That run still finished 5/7 jobs —
one infrastructure failure fetching a GCC tarball and one own-linker
`.note.gnu.property` rejection, fixed in Sprint 1279 — so "nightly green"
still requires observing a full green run.

Known constraints live in the
[README](../README.md#known-limitations-summary) and the
[toolchain roadmap](./okf/hermetic-toolchain-roadmap.md): the own ELF linker
supports static executables, x86-64 static PIE, and ELF64 `ET_DYN` shared
libraries (`-shared --zerocc-link` and empty-`PATH` fallback) on x86-64,
AArch64, and RISC-V 64 (AArch32/RV32 `-shared` use the system linker);
nested-function activation contexts are opt-in on Linux x86-64 SysV AOT
(Joint 7); 32-bit coverage is narrower; Windows output has native CI execution
evidence for the Sprint 917 unwind harness shapes; x86-64 macOS native CI
smoke (`darwin-native`) is green post-Sprint 1620 while arm64 macOS native
execution awaits `LC_CODE_SIGNATURE` ad-hoc signing. The
[change-to-gate map](../AGENTS.md#6-change-class-to-gate) determines what
to rerun.

[License](../LICENSE).
