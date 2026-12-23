---
type: Log
title: ZeroCC OKF Knowledge Bundle Log
description: Newest-first changelog tracking how and when the ZeroCC OKF knowledge bundle evolves alongside compiler sprints. Capped at ~30 KB; older entries rotate to docs/okf-archive/.
resource: okf/log
tags: [zerocc, changelog, log, okf]
timestamp: 2026-12-23T23:39:09Z
generated: antigravity-agent
verified: engineering-lead
status: active
---

# ZeroCC OKF Bundle Log

Older entries are in the [2026 archive](../okf-archive/log-2026.md).

## 2026-12-23 — Updated `frontend-and-types.md`
- Sprint 1143: Restore virtual MAP_FIXED.

## 2026-12-23 — Updated `zero-rt.md`
- Sprint 1142: Supply the ARM unsigned divmod RTABI entry in the musl producer and check full no-libgcc stdio.

## 2026-12-23 — Updated `zero-rt.md`
- Sprint 1141: Build and stage RV64 binary128 in zero_rt with LP64D ABI and verify musl output without libgcc.

## 2026-12-23: Updated `zero-rt.md`
- Sprint 1140: Supply the ARM base-PCS float-to-int64 helper from zero_rt. Keep musl math and the development fallback unchanged.

## 2026-12-23: Updated `frontend-and-types.md`
- Sprint 1139: Check two shared mapping flags in both virtual headers without changing mapping functions or include selection.

## 2026-12-23 — Updated `frontend-and-types.md`
- Sprint 1138: Add four float math declarations and assert their signatures without changing libm or header precedence.

## 2026-12-23 — Updated `zero-rt.md`
- Sprint 1074: Restore the generic Linux errno constants and value coverage; keep the accessor and sysroot routing unchanged.

## 2026-12-23: Updated `frontend-and-types.md`
- Sprint 1137: Record baseline header declarations and use one configured-first precedence policy in the resolver and driver checker.

## 2026-12-23: Updated `global-data-relocs.md`
- Sprint 1136: Diagnose a reversed pointer subtraction before the file scalar initializer compatibility route.
- Sprint 1135: Stage checked trailing offsets of explicit external array elements in the existing symbol relocation.
- Sprint 1134: Stage leading offsets of external arrays as symbol-plus-addend relocations.
- Sprint 1133: Keep the visible block static selected across early and compatibility brace pointer routes.
- Sprint 1132: Share the static named-address prefix and storage lookup for lvalues and array decay.
- Sprint 1131: Diagnose checked division offsets that read mutable local values without evaluating them.
- Sprint 1130: Route grouped integer and enum divisors through checked offset evaluation.
- Sprint 1129: Check bounded minus-one quotients in the existing constant evaluator.
- Sprint 1128: Recognize fixed row sizes beneath a variable outer array bound.
- Sprint 1127: Diagnose runtime sizes in checked static array offsets before fallback.
- Sprint 1126: Reuse the checked divisor scan for bounded negative values.
- Sprint 1125: Admit checked unevaluated postfix sizes without changing their named integer operands.
- Sprint 1124: Stage the inner leading sum before using its whole-expression cast stride.
- Sprint 1123: Apply the right-hand integer pointer cast stride after array element selection.
- Sprint 1122: Reuse checked fixed named sizes as static offset divisors.
- Sprint 1121: Stage positive grouped literal divisors and reject grouped computed zero offsets.
- Sprint 1120: Extend leading offset staging to explicit literal-indexed static array elements.
- Sprint 1119: Reject checked static array offsets with a syntactically zero divisor.
- Sprint 1118: Stage leading integer addition with named static array decay.
- Sprint 1117: Stage fixed named sizeof operands in checked trailing pointer offsets.
- Sprint 1116: Admit known positive divisors in checked trailing named static pointer offsets.
- Sprint 1115: Preserve builtin integer cast conversions in checked named static pointer offsets.

## 2026-12-23: Updated `global-data-relocs.md`
- Sprint 1114: Accept explicit builtin scalar type sizes in checked named static pointer offsets.

## 2026-12-23: Updated `global-data-relocs.md`
- Sprint 1113: Stage checked offsets after wrapped lvalue addresses in static braces.

## 2026-12-23: Updated `frontend-and-types.md`
- Sprint 1112: Sprint 780 abbreviated-gate instance ratified, abbreviated-on-overlap precedent rejected in the joint-hardening plan.

## 2026-12-23: Updated `frontend-and-types.md`
- Sprint 1111: Joint-hardening plan review refreshed to `577512c9`; Joint 3 active through 1109/1110, Joint 9 queue parked expiring 2026-12-30.

## 2026-12-23: Updated `global-data-relocs.md`
- Sprint 1110: Stage complete checked offset groups after wrapped file-scope array decay.

## 2026-12-23: Updated `global-data-relocs.md`
- Sprint 1109: Route grouped checked offsets on file-scope named lvalue addresses through the shared evaluator.

## 2026-12-23: Updated `global-data-relocs.md`
- Sprint 1108: Preserve a constant-initializer diagnostic for runtime local offsets after wrapped array decay.

## 2026-12-23: Updated `global-data-relocs.md`
- Sprint 1107: Stage checked trailing offsets after named array decay.

## 2026-12-23: Updated `global-data-relocs.md`
- Sprint 1106: Evaluate supported trailing integer groups on named lvalue addresses before static pointer fallbacks.

## 2026-12-23: Updated `global-data-relocs.md`
- Sprint 1105: Stage complete named array decay and literal offsets before static pointer compatibility paths.

## 2026-12-23: Updated `build-and-verification.md`
- Sprint 1104: Nightly provisioning for sanitizer cross sweep and five-ISA musl references.

## 2026-12-23: Updated `global-data-relocs.md`
- Sprint 1103: Share checked enum offsets for named static pointer initializer addresses.

## 2026-12-23: Updated `optimization-passes.md`
- Sprint 1102: Require a read-only type for LTO aggregate byte folding after static initializer alias writes.

## 2026-12-23: Updated `global-data-relocs.md`
- Sprint 1101: Route grouped and cast static-local named pointer arithmetic through the typed offset walk.

## 2026-12-23: Updated `global-data-relocs.md`
- Sprint 1100: Share compound backing allocation and address recording across static initializer routes.

## 2026-12-23: Updated `global-data-relocs.md`
- Sprint 1099: Stage complete named address-of operands in the shared initializer evaluator.

## 2026-12-23: Updated `global-data-relocs.md`
- Sprint 1098: Record token-backed static string addresses through one writer.

## 2026-12-23: Updated `global-data-relocs.md`
- Sprint 1097: Stage shared symbolic initializer results before recording relocations.

## 2026-12-23: Updated `global-data-relocs.md`
- Sprint 1096: Verify split-source address offsets and transitive initializer liveness.

## 2026-12-23 — Updated `global-data-relocs.md`
- Sprint 1095: Preserve typed offsets after external array decay in static initializers.

## 2026-12-23 — Updated `global-data-relocs.md`
- Sprint 1094: Preserve byte addends for indexed external array initializer addresses.

## 2026-12-23 — Updated `global-data-relocs.md`
- Sprint 1093: Share grouped external-object and named-function initializer addresses.

## 2026-12-23 — Updated `global-data-relocs.md`
- Sprint 1092: Share static label address recognition and preserve label-difference widths.

## 2026-12-23 — Updated `global-data-relocs.md`
- Sprint 1091: Share grouped named initializer address recognition and symbolic results.

## 2026-12-23 — Updated `global-data-relocs.md`
- Sprint 1090: Normalize commuted grouped record-array member addresses and decay.

## 2026-12-23 — Updated `global-data-relocs.md`
- Sprint 1089: Use the shared member-decay result for direct record-array arrows.

## 2026-12-23 — Updated `global-data-relocs.md`
- Sprint 1088: Share the typed grouped record-array member decay result.

## 2026-12-23 — Updated `global-data-relocs.md`
- Sprint 1087: Keep record-array arrow addresses typed with or without arithmetic and parentheses.

## 2026-12-23 — Updated `global-data-relocs.md`
- Sprint 1086: Reuse constant evaluation for checked grouped enum and product operands.

## 2026-12-23 — Updated `global-data-relocs.md`
- Sprint 1083: Share typed record-array arrow addresses across scalar and brace static initializer routes.
## 2026-12-23 — Updated `frontend-and-types.md`
- Sprint 1085: size L/UL integer literals by target long width on ILP32/LLP64

## 2026-12-23 — Updated `architecture-pipeline.md`
- Sprint 1084: support C23 __VA_OPT__ in variadic macro expansion

## 2026-12-23 — Updated `global-data-relocs.md`
- Sprint 1082: Diagnose bare automatic arithmetic operands in static-local record brace and compound-value initializers.

## 2026-12-23 — Updated `multi-tu.md`
- Sprint 1081: Preserve member and index array addresses through LTO aggregate lowering.

## 2026-12-23 — Updated `global-data-relocs.md`
- Sprint 1080: Share scalar grouped named-lvalue evaluation while preserving relocation and pointer arithmetic routes.

## 2026-12-23 — Updated `global-data-relocs.md`
- Sprint 1079: Share named initializer member/index steps while keeping caller-specific grouping, arithmetic and relocation choices.

## 2026-12-23 — Updated `global-data-relocs.md`
- Sprint 1077: Keep string initializer atoms symbolic through recognition and materialize only the literal referenced by an accepted relocation.

## 2026-12-23 — Updated `global-data-relocs.md`
- Sprint 1078: Reserve the file-scope anonymous record and use the static brace writer so nested address leaves emit real edges.

## 2026-12-23 — Updated `global-data-relocs.md`
- Sprint 1076: Derive static-local mirror capture from the committed initializer suffix after union selection; leave runtime AST captures and the relocation format unchanged.

## 2026-12-23: Updated `global-data-relocs.md`

- Sprint 1065: Record complete initializer relocation edges at one boundary without changing their target encoding.

## 2026-12-23: Updated `global-data-relocs.md`

- Sprint 1064: Share the address/addend walk for file-scope string decay and grouped static brace array decay.

## 2026-12-23: Updated `frontend-and-types.md`

- Sprint 1063: Share materialization of compatible static-local record compound values with the static brace initializer.

## 2026-12-23: Updated `build-and-verification.md`

- Sprint 1062: Map initializer relocation producers and consumers and record the generated Joint 3 matrix baseline.

## 2026-12-23: Updated `build-and-verification.md`

- Sprint 1052: Record the pinned OpenSSH build and local functional checks against the matching GCC/musl lane.

## 2026-12-23: Updated `frontend-and-types.md`

- Sprint 1061: Recognize GNU aliases of `signed` at the lexer boundary.

## 2026-12-23: Updated `isa-backends.md`

- Sprint 1058: bit-scan-forward and additional conditional moves use the existing register-only x86 encoding path.

## 2026-12-23 — Updated `host-runtime-and-portability.md`
- Sprint 1054: Declare POSIX password database enumeration in virtual `<pwd.h>` and exercise it in the bundled sysroot.

## 2026-12-23 — Updated `isa-backends.md`
- Sprint 1053: Keep unencodable AArch64 compare constants in registers in both emitters.
- Sprint 1051: Share the flat FP record shape check and reuse RV32 call classification without changing placement.
- Sprint 1050: Use AArch64 D lanes for fixed two-double struct arguments and returns; keep whole-object stack fallback.
- Sprint 1049: Use two RV32 ILP32D FP argument slots for a named variadic two-float struct when both are free, without shifting the unnamed argument cursor.
- Sprint 1048: Use the RV32 ILP32D FP lane for fixed single-float record arguments and returns; preserve exhausted integer fallback.

## 2026-12-23 — Updated `frontend-and-types.md`
- Sprint 1060: Compress hardening-plan Step 0 to one paragraph, preserving 917 parked, the 907 reopen condition, and the unratified Sprint 780 deviation; docs only.
- Sprint 1059: Record Joint 9 (declaration / type identity) in the joint-hardening plan from the 2026-12-23 probe's 9 confirmed bugs; docs only.
- Sprint 1057: Report missing fields on known record layouts in unevaluated expressions and ratchet the diagnostics battery.
- Sprint 1056: Key materialized record conversions by their member arrays instead of allowing a tag-spelling fallback.
- Sprint 1055: Normalize grouped direct file-scope function declarators before the existing parser, preserving typedef returns and pointer binding.
- Sprint 1043: register-const params, const pointer-typedef binding, static linkage inheritance, fnptr-typedef indirect calls, unsigned const evaluation, parenthesized string initializers, linux/mman.h + sys/mman.h surface

## 2026-12-23 — Updated `build-and-verification.md`
- Sprint 1043: OpenSSL 3.5.10 smoke gate (no-shared/no-asm/no-engine/no-module) at -O0/-O2/-O3

## 2026-12-22: Updated `isa-backends.md`
- Sprint 1047: Use the base-PCS pair rule when AArch32 `va_start` skips a named aligned two-word record.
- Sprint 1045: Use the AArch32 base-PCS two-word placement for aligned unnamed records and vectors.
- Sprint 1044: Extend the shared RV32 named double overflow decision to the named prefix of variadic signatures.
- Sprint 1042: Share named float overflow word placement on RV32.
- Sprint 1041: Share the RV32 unnamed scalar pair recipe between caller and `va_arg` lowering.
- Sprint 1040: Reuse RV32 named pair placement for fixed double arguments after the FP registers fill.

## 2026-12-22: Updated `isa-backends.md`
- Sprint 1039: Consolidate RV32 named scalar pair placement with the existing packed and split rules.

## 2026-12-22: Updated `isa-backends.md`
- Sprint 1038: Share word placement for non-HFA composites on both sides of fixed AArch32 group trampolines.

## 2026-12-22: Updated `isa-backends.md`
- Sprint 1037: Share fixed AArch32 outgoing VFP lane selection and keep register moves in the emitters.

## 2026-12-22: Updated `frontend-and-types.md`
- Sprint 1036: Recognize direct block-scope `__builtin_va_list` declarations and keep the existing target-width layout.

## 2026-12-22 — Updated `isa-backends.md`
- Sprint 1035: Tail-transfer variadic capturing callbacks with an out-of-band static chain on ARMv7-A and RV32.

## 2026-12-22 — Updated `frontend-and-types.md`
- Sprint 1035: Limit variadic callback address-taking to hosted ARMv7-A and RV32 with by-reference captures.

## 2026-12-22: Updated `isa-backends.md`
- Sprint 1034: Fix fixed capturing callback placement and result-pointer forwarding on AArch32 and RV32.

## 2026-12-22: Updated `frontend-and-types.md`
- Sprint 1032: Preserve tagged aggregate-return function-pointer prototypes for indirect calls.

## 2026-12-22 — Updated `log.md`
- Sprint 1033: compress Step 0 of docs/joint_hardening_plan.md (606 to 396 lines); Step 0 done, 907 reopen condition, parked 917 and unratified Sprint 780 deviation preserved.

## 2026-12-22 — Updated `isa-backends.md`
- Sprint 1031: Table-drive AArch32 variadic scalar-pair placement while keeping the moves in each ISA emitter.

## 2026-12-22: Sprint 1028 RV32 musl reference

Updated [isa-backends.md](./isa-backends.md): bypass linking for preprocessing, and verify and build a matching RV32 soft-float libatomic from pinned GCC 13.3.0 source for fixture 166. Strict QEMU and existing fixture expectations are unchanged.

## 2026-12-22 — Updated `isa-backends.md`
- Sprint 1030: Match AArch32 aligned variadic aggregate reads and emit each RV32 variadic vector word once.

## 2026-12-22 — Joint Hardening Plan progress
- Sprint 1029: Record the landed Joint 2 classification queue and the current Joint 1 handoff. No compiler, fixture or gate changes.

## 2026-12-22 — Updated `build-and-verification.md`
- Sprint 1027: Test gate-cache hits and the CI bypass separately.

## 2026-12-22 — Updated `isa-backends.md`
- Sprint 1016: route fixed-vector lowering through the shared typed layout

## 2026-12-22 — Updated `isa-backends.md`
- Sprint 1024: abi32_ret descriptor adopted by ILP32 return consumers (ret_regs.h, complex_abi.c); behavior-preserving.
- Sprint 1015: share grouped stack layout and indirect result-pointer decisions

## 2026-12-22 — Updated `isa-backends.md`
- Sprint 1014: share scalar widths and ILP32 pair rules across ABI lowering boundaries

## 2026-12-22 — Updated `isa-backends.md`
- Sprint 1013: route HFA consumers through the shared value layout

## 2026-12-22 — Updated `isa-backends.md`
- Sprint 1012: share complex value layout across ABI lowering boundaries
- Sprint 1022: clear ILP32 matrix known-wrong ratchet (vec8 d0/core-pair, a32 align-8 composite even placement, rv32 two-FP-leaf fa pair); matrix 56/56 no ratchet.

## 2026-12-22 — Updated `isa-backends.md`
- Sprint 1010: share short-vector classification for fixed AArch32 d0/d1 and AArch64 D/Q results; retain Sprint 1025 variadic r0-r3 returns.

## 2026-12-22 — Updated `isa-backends.md`
- Sprint 1025: AAPCS32 variadic 128-bit vector results use r0-r3; fixed VFP and non-HFA aggregate return conventions stay unchanged.

## 2026-12-22 — Updated `build-and-verification.md`
- Sprint 1026: GitHub API transport for the landing lease (updateRefs CAS, commit-carried queue state)

## 2026-12-22 — Updated `build-and-verification.md`
- Sprint 1020 adds a disposable-remote-tested FIFO queue and an atomic landing lease fence; production adoption remains off.

- Sprint 1009: Joint 2 shares the typed AArch64 fixed short-vector classifier across the existing D/Q queries. Argument placement, the separate semantic-type fallback and variadic lowering stay unchanged.

## 2026-12-22 — Updated `build-and-verification.md`
- Sprint 1019 adds opt-in per-input pass tickets for structural opcode-table sub-gates; compiler execution gates remain uncached in shared mode.

- Sprint 1021: AArch32 scalar float conversion temporaries and signaling-NaN scratch start after the callee-save area, including with promoted arguments. The GCC split-TU sentinel checks r4–r6 in both emitters.

## 2026-12-22 — Updated `ir-and-regalloc.md`
- Sprint 1023: pair spill in-place contract; RISC-V32 mul64 reads sources before writing dlo, Sprint 1001 split helper removed.

## 2026-12-22 — Updated `build-and-verification.md`
- Sprint 1018 requires tested revisions, audited inert deltas and matching compiler bytes before carrying local compiler gates over a rebase.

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
