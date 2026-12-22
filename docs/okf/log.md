---
type: Log
title: ZeroCC OKF Knowledge Bundle Log
description: Newest-first changelog tracking how and when the ZeroCC OKF knowledge bundle evolves alongside compiler sprints. Capped at ~30 KB; older entries rotate to docs/okf-archive/.
resource: okf/log
tags: [zerocc, changelog, log, okf]
timestamp: 2026-12-22T13:58:00Z
generated: antigravity-agent
verified: engineering-lead
status: active
---

# ZeroCC OKF Bundle Log

- Sprint 1008: Joint 2 uses explicit AArch64 HFA eligibility modes for fixed binary32 struct pairs, variadic records and complex objects. Consumers share member offsets and packed object size; FP placement and complex conversion stay unchanged.

- Sprint 1017: Restore the five missing strict QEMU checks. Probe the ILP32 GCC reference for `__int128` support before choosing a fixture oracle; compare both stdout and success status and keep unexpected reference failures red. Link the RV32 GCC atomic fixture with static libatomic.

- Sprint 1011: AArch64 callee-saved FP/SIMD lanes are no longer used by normal register allocation or emitter scratch. Both emitters use reserved caller-saved v28/v29 for general FP scratch and v30 for vector narrowing/multiply-high; v16 remains reserved for existing helpers. GCC-caller sentinel checks and the stock complex split-TU matrix cover both emitters.

- Sprint 1007: Joint 2 shares the RV64 LP64D fixed two-float descriptor across outbound, named incoming and return lowering. Classification boundaries, register placement and GP/stack fallback are unchanged.

- Sprint 1006: AArch64 variadic long-double HFA records retain their binary128 object bytes in both incoming paths. Top-level complex conversion is unchanged.

- Sprint 1005: Joint 2 reuses the AArch64 fixed two-float HFA descriptor for return production and reception as well as arguments. Placement unchanged; fixture 147 and an isolated return-only probe checked direct and indirect calls.

- Sprint 1004: Joint 2 starts with AArch64 fixed two-float HFA argument classification shared by outgoing and incoming paths. Lane placement, fallback and return/variadic classification remain separate and unchanged. The existing fixture 147 split-TU check is the interop gate.

- Sprint 969: static and automatic aggregate initializers reset the positional leaf after a designation instead of keeping a monotonically increasing cursor. Pre-allocation bound inference uses the separate largest reached extent for designated unsized arrays; nested row shape comes from the target type. Regression: `test/jit/designated_init_continuation.c`.

Newest first. This file is capped at ~30 KB (roughly the current month);
older entries are archived in
[docs/okf-archive/log-2026.md](../okf-archive/log-2026.md) — see the cap
rule in AGENTS.md section 3. New entries are prepended by
`python3 tools/okf/okf.py update <page.md> --log "Summary"`.

## 2026-12-22 — Updated `isa-backends.md`
- Sprint 997: RISC-V32 placement rule rows in abi32

## 2026-12-22 — Updated `isa-backends.md`
- Sprint 996: AArch32 composite placement extraction to abi32

## 2026-12-22 — Updated `isa-backends.md`
- Sprint 995: ILP32 placement matrix gate + known-wrong ratchet

## 2026-12-22 — Updated `own-linker.md`
- Sprint 1003: hosted -T script no longer implies baremetal

## 2026-12-22 — Updated `frontend-and-types.md`
- Sprint 1002: ILP32 __int128 bit-fields >32 word-domain RMW

## 2026-12-22 — Updated `isa-backends.md`
- Sprint 1001: __int128 overflow builtins on all ISAs

## 2026-12-22 — Updated `isa-backends.md`
- Sprint 1000: ILP32 _Atomic long long local type + inc/dec pair path

## 2026-12-22 — Updated `isa-backends.md`
- Sprint 999: AArch32 large-offset store preserves offset scratch

## 2026-12-22 — Updated `frontend-and-types.md`
- Sprint 998: anonymous-union overlap excludes SROA

## 2026-12-22 — Updated `isa-backends.md`
- Sprint 994: Joint 1 ILP32 inventory, abi32 adoption gaps

## 2026-12-22 — Updated `isa-backends.md`
- Sprint 993: 971 ll-count shift split-TU interop fixture gated CI ilp32 AArch32/RV32 56/56

## 2026-12-22 — Updated `build-and-verification.md`
- Sprint 991: atomic_complex_part_assign fixture host build uses $(CC) libatomic route like siblings; 978 musl-gcc DFP route left binary missing in CI

## 2026-12-22 — Updated `isa-backends.md`
- Sprint 990: use ordered ARM scalar FP less-than and less-or-equal predicates in raw and text.

## 2026-12-22 — Updated `isa-backends.md`
- Sprint 989: match RISC-V raw and GNU text scalar FP predicates, including unordered NaN.

## 2026-12-22 — Updated `frontend-and-types.md`
- Sprint 981: atomic bit-field/sizeof bit-field/cxpart non-lvalue rejects; walker shift/bitwise levels; TLS brace init

## 2026-12-22 — Updated `frontend-and-types.md`
- Sprint 980: virtual-header exclusion calls are compile errors, not implicit host-libc binding

## 2026-12-22 — Updated `build-and-verification.md`
- Sprint 979: missing zero_rt archive named on link failure; test-opt/test-fuzz/test-isa-qemu declare archive deps
- Sprint 988: provision all three GNU cross compilers in Heavy and nightly cross-emitter jobs.

## 2026-12-22 — Updated `isa-backends.md`
- Sprint 978: own-linker _start stubs forward argc/stack; wrapper derives argv/envp

## 2026-12-22 — Updated `frontend-and-types.md`
- Sprint 978: const-bitfield sibling match by name; _Atomic _Complex part store via lvalue address

## 2026-12-22 — Updated `own-linker.md`
- Sprint 977: linker-script expressions evaluate multi-pass, never silent 0; dot-advance diagnosed.

## 2026-12-22 — Updated `isa-backends.md`
- Sprint 987: heavy/nightly header coverage via make test-header-coverage (sysroot prerequisite).

## 2026-12-22 — Updated `isa-backends.md`
- Sprint 986: isa_qemu_diff parallel sharding (deterministic merge, serial fallback) and CI long-pole jobs sharded toward 10-minute wall; no suite leaves per-push CI.

## 2026-12-22 — Updated `isa-backends.md`
- Sprint 985: complex ABI representation fix — binary128 conversion only at ABI boundaries, internal double payloads; HFA stack slots, _Complex _Float16 h-lane params, nested RV64 va_arg stream.

## 2026-12-22 — Updated `build-and-verification.md`
- Sprint 984: nightly CI rebalance, heavy path-filtered workflow, weekly self-host.

## 2026-12-22 — Updated `frontend-and-types.md`
- Sprint 976: TLS initializer widths for _Complex float, _Float16, __bf16.

## 2026-12-22 — Updated `tls-static.md`
- Sprint 976: TLS complex/half/bf16 initializer encoding via shared complex encoder and half/bf16 bit converters.

## 2026-12-22 — Updated `multi-tu.md`
- Sprint 975: cross-TU extern _Thread_local aliases defining TU slot via TPOFF (was stale template copy).

## 2026-12-22 — Updated `tls-static.md`
- Sprint 975: extern _Thread_local registers is_tls/is_extern global, TPOFF32 vs undefined STT_TLS; defined TLS symbols STT_TLS on raw path.

## 2026-12-22 — Updated `frontend-and-types.md`
- Sprint 974: complex call-ABI classification per target; AArch64 quad part conversion and scalar-quad to complex conversions.

## 2026-12-22 — Updated `isa-backends.md`
- Sprint 974: AArch64 floating _Complex HFA lanes + binary128 parts; RV64 GP-stream variadic complex, whole-aggregate fa fallback, by-reference/sret _Complex long double; complex float packing x86-64 only.
## 2026-12-22 — Updated `build-and-verification.md`
- Sprint 983: gate-scope decision table and check-land auto-selection (gate_select.py).

## 2026-12-22 — Updated `build-and-verification.md`
- Sprint 983: gate-result cache (code-tree key, MD/claim hits) and parallel test/driver sharding.

## 2026-12-22 — Updated `build-and-verification.md`
- Gate-result cache + parallel test/driver (Sprint 983)
## 2026-12-21 — Updated `isa-backends.md`
- Sprint 971: truncate scalar shift counts without leaking pair metadata into widening or variadic consumers.

## 2026-12-21 — Updated `frontend-and-types.md`
- Sprint 971: retain the promoted left operand type when an ILP32 shift has a 64-bit count.

## 2026-12-21 — Updated `frontend-and-types.md`
- Sprint 973: _Complex compound literal is address-form (was real-half bits: 0+0i / part-access segfault); decl init copies from a distinct literal (aux.step identity); const folder folds (T){init} for global/static/const complex; static FP literal IEEE patch/load.

## 2026-12-21 — Updated `frontend-and-types.md`
- Sprint 972: _Bool conversion funnel on deref/bit-field/static-init paths (value != 0 before store/mask; aux.step bit 22 stamps declared _Bool bit-fields; const folder folds __builtin_nan/inf).

## 2026-12-21 — Updated `build-and-verification.md`
- Sprint 970: in-flight claim migration — per-sprint in-flight/NNN.md claims, generated IN-FLIGHT.md index, check_claims.py gate (7-day expiry, overlap-without-order fails, okf_impact enforced on landing range), check-fast/check-land bundles, claims CI workflow. 917 active and 969 parked converted; closed history dropped to git log/CHANGELOG/OKF log.

## 2026-12-21 — Updated `isa-backends.md`
- Sprint 968: shared the AArch32/RV32 integer-doubleword return classifier without changing placement or lowering.

## 2026-12-21 — Updated `isa-backends.md`
- Sprint 967: fixed AArch32 8-byte union returns with an integer member use the hidden result pointer and caller-owned buffer; GCC split-TU controls cover register returns and stack args.

## 2026-12-21 — Updated `isa-backends.md`
- Sprint 966: named AArch32 variadic _Complex double uses base-PCS core/stack pairs in call lowering, parameter saves and va_start; GCC split-TU raw/text verification.

## 2026-12-21 — Updated `isa-backends.md`
- Sprint 965: compress isa-backends.md 193,410 to ~72 KB; SIMD/ABI chronicle to rule sections + milestone tables, generated backend-matrix block unchanged, stale counts flagged in page. Docs only.

## 2026-12-21 — Updated `isa-backends.md`
- Sprint 964: shift pair-lowering requires 64-bit value operand (759 residual); isa_qemu 157.

## 2026-12-21 — Updated `tls-static.md`
- Sprint 963: pack TLS float initializer bits for JIT and AOT.

## 2026-12-21 — Updated `tls-static.md`
- Sprint 962 corrects x86-64 local-exec TLS, JIT single-slot storage, source locations, and fixture coverage. No compiler behavior changed.

## 2026-12-21 — Updated `isa-backends.md`
- Sprint 952 shares fixed AArch32 scalar 64-bit pair placement with outgoing call lowering. Call marshalling and the ABI stay unchanged.

## 2026-12-21 — Updated `build-and-verification.md`
- Sprint 961: document host-compatible native AOT test linking via PATH, separate from the pinned GCC reference; treat loader version failures as setup errors.

## 2026-12-21 — Updated `abi-sysv-x86_64.md`
- Sprint 960: compress small OKF pages (abi-sysv, architecture-pipeline, rv32-i64, dwarf, perf, hermetic; ~117 KB to ~58 KB), stale timestamps bumped. Docs only.

## 2026-12-21 — Updated `sanitizer-roadmap.md`
- Sprint 959: compress/reorder `docs/okf/sanitizer-roadmap.md` (55,496 to 22,411 bytes), shipped ASan/zero_san first, phase chronicle to table; riscv32 ASan qemu gate gap flagged in page. Docs only.

## 2026-12-21 — Updated `frontend-and-types.md`
- Sprint 958: compress `docs/okf/frontend-and-types.md` (216,453 to 73,444 bytes), chronicle to 14 rule sections plus milestone table, numeric claims re-verified against source. Docs only.

## 2026-12-21 — Updated `ir-and-regalloc.md`
- Sprint 957: compress `docs/okf/ir-and-regalloc.md` (131,991 to 56,093 bytes), narratives to invariants (545 opcodes, 39-byte Instr, verifier, call-arg stream, regalloc), chronicle to milestone table; stale reserved-register claims flagged in page. Docs only.

## 2026-12-21 — Updated `optimization-passes.md`
- Sprint 956: compress `docs/okf/optimization-passes.md` (154,179 to 63,976 bytes), authoritative 28-pass registry table, closed-kernel chronicle to milestone tables, invariants preserved; stale pass counts/levels flagged in page. Docs only.

## 2026-12-21 — Updated `build-and-verification.md`
- Sprint 955: compress `docs/okf/build-and-verification.md` (89,158 to 43,939 bytes), gate catalogue as grouped tables, chronology to milestone table; fix 165/186-test counts to 585 and C23 description. Docs only.

## 2026-12-21: Sprint 954 OKF log rotation and okf.py timestamp fix

Log rotated: newest entries stay here (newest first, ~30 KB cap per AGENTS.md section 3), older entries moved verbatim to [docs/okf-archive/log-2026.md](../okf-archive/log-2026.md). `tools/okf/okf.py update` now collapses duplicate frontmatter `timestamp:` lines to one and prepends log entries (newest first); `lint` fails on any duplicate frontmatter key. Fixture test: `tools/okf/test_okf.py`.

## 2026-12-21: Sprint 946 development plan uses the shared board

[The development plan](../development_plan.md) keeps the strategic roadmap and
verification requirements. [IN-FLIGHT.md](../../IN-FLIGHT.md) is the single
source for claims, landing order and closed work. The plan links to existing
verification evidence rather than copying gate totals. Markdown only.

## 2026-12-21: Sprint 944 development plan rename and refresh

The project plan is now [docs/development_plan.md](../development_plan.md)
(was `ZEROCC_Development_Plan.md`) and records current board status: active
claims 905, 906 and parked 917, 907 closed as cannot reproduce, and the landed
work since Sprint 692. A claim is not described as a fix. Inbound links in the
README and OKF pages follow the rename. No compiler or gate changes.

## 2026-12-21: Sprint 942 joint hardening plan sequencing

The [joint hardening plan](../joint_hardening_plan.md) now distinguishes
active work from historical notes, clears only overlapping claims, and
records what each track needs next. Sprint 941's linker joint stays intact.
The rebase rule follows AGENTS.md §9. No compiler or gate changes.

## 2026-12-21 — Updated `isa-backends.md`
- Sprint 923 shares only fixed AArch32 64-bit integer pair placement between parameter save and the trampoline word planner; outgoing calls remain an independent control.

## 2026-12-21 — Updated `zero-rt.md`
- Sprint 925 routes native package-neon CI staging through sysroot-x86_64 so its ASan support object is built first.

## 2026-12-21 — Updated `isa-backends.md`
- Sprint 926 gives ARM-mode GNU-text definitions the ELF function type needed for Thumb callers to interwork.

## 2026-12-21 — Updated `zero-rt.md`
- Sprint 914 detects instrumented use-after-free while tracked native bundled heap blocks remain quarantined.

## 2026-12-21 — Updated `isa-backends.md`
- Sprint 922 preserves live operands and result aliases in the ARM-mode word compare-exchange sequence in both twins.

## 2026-12-21 — Updated `own-linker.md`
- Sprint 920: ARM synthesized GOT reserved before VMA/LMA allocation with zero-extended .data content; fixes Cortex-M no-.data linker SIGSEGV and _sbss below _edata. See Own Linker.

## 2026-12-21 — Updated `optimization-passes.md`
- Sprint 927 keeps LICM store promotion from crossing atomic RMW operations and fences.

## 2026-12-21 — Updated `own-linker.md`
- Sprint 928: external SHN_COMMON symbols link and allocate before VMA/LMA layout; fixes undefined-symbol failure for gcc -fcommon objects and _sbss below _edata overlap. See Own Linker.

## 2026-12-21 — Updated `frontend-and-types.md`
- Sprint 931: complex part-extractor compound assignment and ++/-- lowering

## 2026-12-21 — Updated `frontend-and-types.md`
- Sprint 932: union designated-initializer member switch reinitializes the union (C11 6.7.9p19) in both brace-init walkers

## 2026-12-21 — Updated `global-data-relocs.md`
- Sprint 929: keep grouped static aggregate array decay symbolic and retain cast-dependent relocation addends.

## 2026-12-21 — Updated `own-linker.md`
- Sprint 930 stages the installed-package NEON fixtures from the gate inventory, including native numeric helpers, wide atomics, and bundled ASan.

## 2026-12-21 — Updated `frontend-and-types.md`
- Sprint 933: precision-aware bit-field result reduction (plain-operand precision, unary -/~, __int128 fields)

## 2026-12-21 — Updated `own-linker.md`
- Sprint 934: .bss memsz includes alignment gaps; content gaps zero-filled

## 2026-12-21 — Updated `build-and-verification.md`
- Sprint 919: Release the compiler-owned wide-literal interner at teardown, with native and LeakSanitizer regression coverage.

## 2026-12-21 — Updated `build-and-verification.md`
- Sprint 919: Make both FP16 fixtures, the signed-zero builtin regression, and the C11 thread fixture portable under host ASan without changing sanitizer flags or exclusions.

## 2026-12-21 — Updated `build-and-verification.md`
- Sprint 921: Run the unchanged ext80 nested-callback fixture in the ASan-instrumented ZeroCC JIT, not in a host GCC stack trampoline.

## 2026-12-21 — Updated `own-linker.md`
- Sprint 935: unknown script memory region is a link error, not silent VMA 0

## 2026-12-21 — Updated `own-linker.md`
- Sprint 936: explicit script section VMA parsed/honored, region cursor advances

## 2026-12-21 — Updated `own-linker.md`
- Sprint 937: NOLOAD canonical section extent accounted as memsz

## 2026-12-21 — Updated `own-linker.md`
- Sprint 938: layout-freeze invariant, size/memsz derived once before VMA

## 2026-12-21 — Updated `isa-backends.md`
- Sprint 939 extends word compare-exchange saved-register staging to Thumb GNU text and adds a Thumb CI check.

## 2026-12-21 — Updated `own-linker.md`
- Sprint 940: derive the static PIE relocation reservation from the final ELF layout and check frozen output extents before emission.

## 2026-12-21 — Updated `joint_hardening_plan.md`
- Sprint 941: plan synced to `832a14af`; own-linker layout added as Joint 8, closed with contract (layout-freeze guard, 938).

## 2026-12-21 — Updated `own-linker.md`
- Sprint 943: README current-state audit (linker layout-freeze/commons/script diagnostics, .zir/Python builder, bundled ASan scope, nested-context opt-in limits, smoke/LTO/PGO/target-ASan gates, refreshed result snapshots); docs only.

## 2026-12-21 — Updated `README.md` prerequisites
- Sprint 945: GCC 14.4+ host ASan/UBSan prerequisite row added to the README prerequisites table (`make asan`, `HOST_GCC` override); docs only.

## 2026-12-21 — Updated `frontend-and-types.md`
- Sprint 905: Preserve widths 1 through 64 in the automatic bit-field initializer stamp.

## 2026-12-21 — Updated `frontend-and-types.md`
- Sprint 906: Widen low-word __int128 bit-field reads after scalar extraction.

## 2026-12-21 — Updated `joint_hardening_plan.md`
- Sprint 947: reconcile the 905 landing, 907 closure and separate 906 work with the existing ABI-first handoff; no priority or queue change.

## 2026-12-21 — Updated `index.md`
- Sprint 949: OKF bundle refresh — index summaries/opcode counts (545), C23, DWARF 4/5, sanitizer shipped, c-torture PASS 3,813, host-runtime Windows/macOS structural-only, own-linker 940 item, timestamps bumped. Docs only.

## 2026-12-21 — Updated `own-linker.md`
- Sprint 948: OVERLAY linker-script diagnostic, parser hang fixed

## 2026-12-21 — Updated `host-runtime-and-portability.md`
- Sprint 951 adds the generated virtual and bundled header coverage CI gate.

## 2026-12-21 — Updated `c-torture-gate.md`
- Sprint 953: compress c-torture gate page, preserving baseline/mechanics/ratchet/skips; burn-down chronology collapsed to milestone table. Docs only.

## 2026-12-21 — Updated `own-linker.md`
- Sprint 950: unsupported linker-script constructs diagnosed

## 2026-12-20: Sprint 918 joint-hardening plan published

The shareable joint-hardening plan is now in the repo at
[docs/joint_hardening_plan.md](../joint_hardening_plan.md): inventory-first
extraction of one declarative table/evaluator per joint (ILP32 placement,
complex/HFA/vector classification, initializer evaluation, virtual headers,
driver/link modes, IR ratchet, nested contexts), each with a differential
gate. Sequencing assumes active claims 901-903, 905-914, 916-917 land first.

## 2026-12-20: Sprint 874 virtual math classification macros

Both virtual-header routes now expose the math classification macros
and the same `FP_*` codes as bundled musl. See [Frontend and Types](./frontend-and-types.md).

## 2026-12-20: Sprint 875 runtime floating-point classification

`__builtin_fpclassify` selects among the five integer results without
evaluating the floating operand twice. See [ISA Backends](./isa-backends.md).

## 2026-12-20: Sprint 873 ILP32 long-long bit builtins

Runtime bit counts operate on both GPR64 words; `bswap64` reverses and
exchanges them. See [RV32 64-bit Integer](./rv32-i64-roadmap.md).

## 2026-12-20: Sprint 872 ILP32 runtime sign bits

`signbit` and `copysign` no longer shift native 32-bit temporaries as if
they held an entire double. See [ISA Backends](./isa-backends.md).

## 2026-12-20: Sprint 871 normal floating-point classification

`__builtin_isnormal` uses the exponent and retains the source format
boundary for widened `float`. See [ISA Backends](./isa-backends.md).

## 2026-12-20: Sprint 870 x86-64 integer-to-float emitter parity

Raw x86-64 integer-to-single conversion now uses the full register, like
the text emitter. See [Scalar Float on x86-64](./scalar-float-x86.md).

## 2026-12-20: Sprint 866 AArch64 short vector ABI

16-byte vector args/results follow fixed-signature AAPCS64 SIMD placement
and stack alignment. See [ISA Backends](./isa-backends.md).

## 2026-12-20: Sprint 864 AArch64 variadic HFA placement

Caller placement, the named-parameter prologue, `va_start`, and `va_arg`
share the same AAPCS64 HFA shape. See [ISA Backends](./isa-backends.md).

## 2026-12-20: Sprint 867 128-bit vector initializer lanes

Local GNU vector brace initialization now stores all 16 bytes of an
integer lane. See [Frontend and Types](./frontend-and-types.md).

## 2026-12-20: Sprint 869 virtual ctype declarations

The virtual ctype header declares `isblank` and `isascii` in both copies.
See [Build and Verification](./build-and-verification.md).

## 2026-12-20: Sprint 862 AArch32 narrowing stores preserve d15

Raw and text emission save and restore d15 around the s30 conversion. See
[ISA Backends](./isa-backends.md).

## 2026-12-20: Sprint 863 static aggregate null-base member offsets

The brace walker sends null-base member offsets in integer slots to the
constant evaluator instead of treating them as symbol addresses. See
[Frontend and Types](./frontend-and-types.md).

## 2026-12-20: Sprint 860 grouped static initializer delimiters

Callback-table null entries and scalar pointer differences now consume
their grouped delimiters before returning to the declaration parser.
See [Frontend and Types](./frontend-and-types.md).

## 2026-12-20 — Updated `frontend-and-types.md`
- Sprint 841: carry an eligible terminal macro name across a replacement-rescan boundary.

## 2026-12-20 — Updated `inline-assembly-roadmap.md`
- Sprint 842: delimit symbolic inline-asm slots through slot 15.

## 2026-12-20 — Updated `own-linker.md`
- Sprint 843: add bounded x86-64 ELF64 relocatable partial linking.

## 2026-12-20 — Updated `frontend-and-types.md`
- Sprint 844: honor phase-2 splices in line comments during replacement rescans and argument scans.

## 2026-12-20 — Updated `frontend-and-types.md`
- Sprint 845: preserve each star qualifier in a single parenthesized record-member function-pointer group.

## 2026-12-20 — Updated `frontend-and-types.md`
- Sprint 846: preserve signed integer constant-expression semantics when initializing static floating objects.

## 2026-12-20 — Updated `own-linker.md`
- Sprint 847: publish each extracted ELF archive member to the symbol table before testing the next member.

## 2026-12-20 — Updated `frontend-and-types.md`
- Sprint 848: retain and size the final flexible-array initializer before trailing commas.

## 2026-12-20 — Updated `frontend-and-types.md`
- Sprint 849: omit untargetable dead if arms without leaving references from disabled dispatch.

## 2026-12-20 — Updated `ir-and-regalloc.md`
- Sprint 851: packed x86 SSE2 compare, low-byte interleave, signed minimum and unsigned saturating pack.

## 2026-12-20 — Updated `own-linker.md`
- Sprint 850: preserve .bss in the writable load segment after strip

## 2026-12-20 — Updated `own-linker.md`
- Sprint 852: report own-linker tests skipped for missing tools and make strict coverage enforceable.

## 2026-12-20 — Updated `build-and-verification.md`
- Sprint 855: document musl archive suffix handling and linker gate runtime prerequisites.

## 2026-12-20 — Updated `own-linker.md`
- Sprint 855: document the zero_rt prerequisite for stack-protector linker cases.

## 2026-12-20 — Updated `frontend-and-types.md`
- Sprint 854: static-local pointer chain liveness, mirror, and scalar initializer forms

## 2026-12-20 — Updated `frontend-and-types.md`
- Sprint 856: share ILP32 wide-bitfield pair and packed-byte RMW between compound assignment and pre/post increment/decrement.

## 2026-12-20 — Updated `isa-backends.md`
- Sprint 859: use typed scalar-to-complex return objects and separate AArch64/RV64 float return registers; keep argument ABI unchanged.

## 2026-12-20 — Updated `frontend-and-types.md`
- Sprint 861: perform wide-bitfield compound division and remainder in the common integer domain, including packed byte-window access.

## 2026-12-20 — Updated `abi-sysv-x86_64.md`
- Sprint 865: prototype the static x86-64 SysV W^X nested callback entry pool

## 2026-12-20 — Updated `isa-backends.md`
- Sprint 876: preserve the fixed float ABI of direct AArch64 compiler builtins

## 2026-12-20 — Updated `abi-sysv-x86_64.md`
- Sprint 868: record the SysV extended-precision argument and return ABI.

## 2026-12-20 — Updated `scalar-float-x86.md`
- Sprint 868: document x87 storage and single-rounding narrowing.

## 2026-12-20 — Updated `c-torture-gate.md`
- Sprint 882: stage the companion runtime before nightly c-torture

## 2026-12-20 — Updated `isa-backends.md`
- Sprint 877: record sign-preserving RISC-V scalar binary32 widening.

## 2026-12-20 — Updated `build-and-verification.md`
- Sprint 880: document strict x86-64 QEMU F16C support and the tested emulator versions.

## 2026-12-20 — Updated `scalar-float-x86.md`
- Sprint 883: classify ext80 values at plain isnan and isinf aliases

## 2026-12-20 — Updated `frontend-and-types.md`
- Sprint 878: keep the declared binary128 initializer target distinct from overlapping union words.

## 2026-12-20 — Updated `isa-backends.md`
- Sprint 879: use the scalar address-form div/mod helper for each ILP32 128-bit vector lane.

## 2026-12-20 — Updated `isa-backends.md`
- Sprint 884: retain full precision in x86-64 checked-overflow builtins involving 128-bit integers.

## 2026-12-20 — Updated `isa-backends.md`
- Sprint 885: match the fixed-signature AArch64 two-float record calling convention.

## 2026-12-20 — Updated `isa-backends.md`
- Sprint 886: match the fixed-signature RV64 LP64D two-float record calling convention.

## 2026-12-20 — Updated `isa-backends.md`
- Sprint 898: preserve the local context object named by emitted trampoline assembly.

## 2026-12-20 — Updated `isa-backends.md`
- Sprint 887: return fixed AArch32 16-byte vectors in two VFP lanes.

## 2026-12-20 — Updated `isa-backends.md`
- Sprint 888: match fixed AArch64 eight-byte GNU vector ABI and preserve the text narrowing scratch.

## 2026-12-20 — Updated `frontend-and-types.md`
- Sprint 893: UTF-16 literal code-unit width and initializer storage

## 2026-12-20 — Updated `build-and-verification.md`
- Sprint 915: emit representable signed 128-bit nightly fuzz checkpoints

## 2026-12-20 — Updated `isa-backends.md`
- Sprint 894: provider-independent signed-zero fold for explicit double fmin builtin

## 2026-12-20 — Updated `ir-and-regalloc.md`
- Sprint 895: preserve call-live register pairs when stealing under pressure.

## 2026-12-20 — Updated `frontend-and-types.md`
- Sprint 896: evaluate size-determining explicit VLA bounds in `sizeof(type-name)`.

## 2026-12-20 — Updated `frontend-and-types.md`
- Sprint 897: write the full address-form ILP32 four-word initializer for wide aggregate leaves.

## 2026-12-20 — Updated `own-linker.md`
- Sprint 900: machine-grounded Win64 SEH with true RBP chains and probed body allocation

## 2026-12-20 — Updated `isa-backends.md`
- Sprint 908: reject unsupported wide generic atomics and report them not lock-free

## 2026-12-20 — Updated `frontend-and-types.md`
- Sprint 916: allocate the builtin va_list record from the target pointer width

## 2026-12-20 — Updated `frontend-and-types.md`
- Sprint 901: preserve scalar-base function-pointer typedef prototypes for fixed RV32 indirect call placement

## 2026-12-20 — Updated `isa-backends.md`
- Sprint 902: advance each named RV32 long long trampoline entry word

## 2026-12-20 — Updated `isa-backends.md`
- Sprint 903: preserve AArch32 scalar capturing callback stack tails with the existing word planner

## 2026-12-20 — Updated `zero-rt.md`
- Sprint 910: bound freestanding heap request, alignment and arena arithmetic

## 2026-12-20 — Updated `zero-rt.md`
- Sprint 911: ship existing x86-64 binary128 and decimal helpers in the slim bundle

## 2026-12-20 — Updated `isa-backends.md`
- Sprint 924: save incoming RISC-V s0 before installing the large-frame text prologue base

## 2026-12-20 — Updated `isa-backends.md` and `zero-rt.md`
- Sprint 909: shared zero_rt locked whole-object 32/64-byte atomics and raw AArch64 fence parity

## 2026-12-20 — Updated `zero-rt.md`
- Sprint 912: ship libc-backed stack/global ASan in the native x86-64 musl bundle

## 2026-12-20 — Updated `zero-rt.md`
- Sprint 913: enable live musl heap redzones and whole-access shadow checks in native bundled ASan

## 2026-12-19: Sprint 857 nested-function context design

Design only: activation-bound nested-function contexts via a frame-resident
ctx object and a per-activation patched trampoline template, replacing the
single static ctx global shared by all activations. See
`docs/nested_function_contexts.md` and [ISA Backends](./isa-backends.md).

## 2026-12-19: Sprint 840 nested-cast/grouped address initializer scaling

Trailing +/- in static address initializers scales by the left operand's
type under nested casts and grouping, in brace and scalar paths, including
array members; grouped function-pointer slots relocate at pointer width;
ILP32 text data relocs are pointer-width and R_ARM_ABS32 embeds its addend
for the system linker. See [Frontend and Types](./frontend-and-types.md).

## 2026-12-19: Sprint 834 AArch32 _Complex float return lanes

_Complex float returns in s0/s1; variadic floating _Complex return is sret. See
[ISA Backends](./isa-backends.md).

## 2026-12-19: Sprint 831 brace-initializer parenthesized addresses

Cast/grouping parentheses around a brace-initializer address leaf now
emit a data reloc (PCRE2 `pcre2posix_test` fix). See
[Frontend and Types](./frontend-and-types.md).

## 2026-12-19: Sprint 793 x86-64 inline register cmova

Encode the register-only unsigned-above conditional move used by zstd, preserving existing text-assembler behavior. See [ISA Backends](./isa-backends.md).
