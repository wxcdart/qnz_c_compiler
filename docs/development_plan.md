# ZeroCC Development Plan

ZeroCC is a C99/C11/C23 compiler with JIT and AOT paths for x86-64, AArch64,
AArch32, RV64 and RV32. The C kernel stays the optimizer and code generator;
the Python frontend produces textual IR.

[Changelog](./CHANGELOG.md) · [Architecture](./ARCHITECTURE.md) ·
[OKF](./okf/index.md) · [Support matrix](../README.md#support-matrix) ·
[Joint hardening plan](./joint_hardening_plan.md)

This plan describes priorities, sequencing, and the evidence needed to advance
them. It is a reviewed snapshot, not the live queue: for active and parked
claims and landing order, see the generated [IN-FLIGHT.md](../IN-FLIGHT.md)
index of `in-flight/NNN.md` claim files. Closed work is in git history
(`git log --grep='Sprint NNN'`); what changed is in the
[changelog](./CHANGELOG.md).

## Current board

Reviewed 2026-12-25 after Sprint 1294. At review time the only active claim
was this plan refresh; the parked claims were 917 (MinGW native Win64 unwind
test) and the Joint 9 queue below. Streams land hourly, so recheck
`IN-FLIGHT.md` before claiming or reporting status.

The joint-hardening program is the main structural work. Joints 1 (ILP32
placement), 2 (complex/HFA/vector classification), 3 (initializer/address
evaluation), and 8 (own-linker layout) are closed for their claimed queues and
reopen only on a new instance of the same class. The open joints are:

| Joint | State | Next bounded step |
| --- | --- | --- |
| 11 — One ABI classification per target | Ordered ahead of the remaining bug queue. Slice A inventory landed in Sprint 1288; seed bugs from that inventory were fixed bugs-first in Sprints 1289–1292. | Slice B: generated type-by-boundary matrix against GCC with a known-wrong ratchet that only shrinks, then the placement interface (slice C) and per-target adoption (slices D–H). Done means adding an argument class is one row per target and no boundary re-derives placement. |
| 4 — Virtual headers / sysroot precedence | Active front. The coverage checker and unresolved-name ledger are live; cohorts land declaration-by-declaration against musl signatures and feature groups. | Continue cohorts to parity or explicit exclusion with a reason. Split `virtual_headers.h` per header family on touch and generate declaration tables where the cohort shape allows. |
| 9 — Declaration and type identity | Parked queue 1066–1073 plus adjacent 1075: 14 confirmed bugs, including two segfaults. Joint 3 is complete, so nothing architectural blocks it; claims expire 2026-12-30. | Maintainer unpark decision. On resume, rebase the preserved 1066 candidate, renew claims if needed, wire the declaration-shape differential corpus, and fix bugs-first ahead of extraction. |
| 5 — Driver / link-mode table | Unassigned. The silent-ignore class is the target: an unsupported feature in a mode must diagnose, never silently do nothing. | Inventory mode-specific archives, init/fini handling, and diagnostics as a declarative table. The PIC stage 0 diagnostic row lives here; PIC classification is Joint 10. |
| 6 — IR contracts | Unassigned beyond the landed ratchet (Sprints 746–748). Typed IR / temp `TypeRef` unification is the deepest remaining coupling. | Continue the ratchet one measured change at a time. The binding/visibility-in-IR slice gates Joint 10 stage 1. |
| 7 — Nested-function contexts | W^X precompiled-entry pool landed opt-in on x86-64 (Sprint 865); other ISAs, JIT/LTO/PIE edges, and default-on are undecided. | x86-64 activation-bound smoke (capacity, lifetime/reuse, threading, PIE edges) before widening to other ISAs. |
| 10 — PIC / address-materialization classification | PIC-lite design recorded (Sprint 1152, split out in Sprint 1187); no implementation claimed. Today `-fPIC` is effectively inert and ELF shared output is not produced. | Stage 0 diagnostic with Joint 5, then stage 1 (one classification function: RIP-relative vs GOT, no semantic interposition) once Joint 6 carries binding/visibility in IR. Stage 2 adds TLS initial-exec and a hidden-by-default `zero_rt` `.so`; stage 3 full PIC and stage 4 own-linker ET_DYN only if needed. |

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
| Portability / ABI | Native Windows/macOS execution proof. Linux foreign-loader success is not native-host proof. Windows sequencing (MinGW-w64 + UCRT, executable first, DLLs after import/export classification) is in the [Windows neighborhood plan](./windows.md). | Native runtime or an independent GCC/musl cross-call oracle, including the unsupported cases. |
| Optimizer / code health | Choose the next measured residual (emitter parity, type-tag/representation audit, or generic optimization). Don't reopen the three landed scalar kernels without a fresh measured gap. | Narrow repro or before/after measurement, fixed reference, no collateral codegen change. |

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

1. **Hardening first.** Joint 11 ahead of the remaining bug queue, Joint 4
   cohorts to parity-or-exclusion, the Joint 9 unpark decision, and the
   Joint 5/6/7/10 slices above. Header parity (Joint 4) is a prerequisite for
   arbitrary userland packages; PIC-lite (Joint 10 stages 1–2) is the
   prerequisite for dynamic ones.
2. **Aports ladder.** ZeroCC as the C compiler for Alpine `aports` recipes,
   count-based over the C subset (C++ packages are out of scope): a static
   base first (toybox, apk-tools, OpenSSL, zlib, xz), then a zerocc-built
   musl `libc.a` probe, then a dynamic base after PIC-lite stages 1–2, then
   widening C-subset coverage. Static userland needs no PIC; dynamic userland
   does.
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
- **Windows is a neighborhood, MinGW-w64 + UCRT, executable first**
  (Sprint 1324, [plan](./windows.md)). It is a target platform, not a
  joint; placement, classification, header, and emitter decisions inside
  it belong to their joints. DLL support follows the import/export
  classification work (the Joint 10 analogue, gated on Joint 6
  binding/visibility in IR), and native Windows CI execution — not
  structural PE checks or Linux foreign-loader runs — is the evidence
  bar for support language. MSVC compatibility and a native Windows
  host build are separate later decisions.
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
supports static executables and x86-64 static PIE, not ELF shared output
(Joint 10); nested-function activation contexts are opt-in on Linux x86-64
SysV AOT (Joint 7); 32-bit coverage is narrower; Windows and macOS output is
structurally checked, not natively executed beyond the Sprint 900 evidence.
The [change-to-gate map](../AGENTS.md#6-change-class-to-gate) determines what
to rerun.

[License](../LICENSE).
