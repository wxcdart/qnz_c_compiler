---
type: Log
title: ZeroCC OKF Knowledge Bundle Log
description: Newest-first changelog tracking how and when the ZeroCC OKF knowledge bundle evolves alongside compiler sprints. Capped at ~30 KB; older entries rotate to docs/okf-archive/.
resource: okf/log
tags: [zerocc, changelog, log, okf]
timestamp: 2026-12-31T05:27:20Z
generated: antigravity-agent
verified: engineering-lead
status: active
---

# ZeroCC OKF Bundle Log

## 2026-12-31 — Updated `optimization-passes.md`
- Sprint 1491: enforce runtime alias guards/refusal for all unknown-alias load/store and store/store pairs in opt_vectorize and harden opt_loop_fusion dependence/shape checks.

## 2026-12-31 — Updated `build-and-verification.md`
- Sprint 1487 atomic type-tag leak

## 2026-12-31 — Updated `build-and-verification.md`
- Sprint 1486 weak function alias

## 2026-12-31 — Updated `build-and-verification.md`
- Sprint 1485 text/object zc helper note

## 2026-12-31 — Updated `optimization-passes.md`
- Sprint 1490: Joint 14 strict IEEE-754 FP reduction gating in vec_analyze.c, test/jit/opt_vec_fp_strict.c, and tools/verify/opt_contracts_diff.py.

## 2026-12-31 — Updated `optimization-passes.md`
- Sprint 1489: Joint 14 opt_licm_store_hoist must-execute and non-zero-trip trap safety (test/jit/opt_licm_store_hoist_safety.c).

## 2026-12-31 — Updated `optimization-passes.md`
- Sprint 1488: Joint 14 optimizer memory/trap & strict-FP contract inventory and plan (docs/joint-14-optimizer-contracts-inventory.md).

## 2026-12-31 — Updated `build-and-verification.md`
- Sprint 1484 own-linker TLS and custom sections

## 2026-12-31 — Updated `build-and-verification.md`
- Sprint 1483 zero_rt _exit/_Exit

## 2026-12-31 — Updated `build-and-verification.md`
- Sprint 1482 Joint 5 PE ctor/dtor, Mach-O diagnosis

## 2026-12-31 — Updated `build-and-verification.md`
- Sprint 1476 Joint 5 slice 3: driver mode matrix in CI heavy tier

## 2026-12-31 — Updated `isa-backends.md`
- Sprint 1481: Joint 7 nested-function contexts and trampoline inventory (docs/joint-7-nested-context-inventory.md).

## 2026-12-31 — Updated `frontend-and-types.md`
- Sprint 1481: Joint 9 declaration, type-identity, and dual-type inventory (docs/joint-9-declaration-inventory.md).

## 2026-12-31 — Updated `isa-backends.md`
- Sprint 1480: Joint 13 raw/text emitter decision-parity inventory (docs/joint-13-emitter-parity-inventory.md).

## 2026-12-31 — Updated `architecture-pipeline.md`
- Sprint 1480: Joint 12 aggregate value-representation inventory (docs/joint-12-value-repr-inventory.md).

## 2026-12-31 — Updated `global-data-relocs.md`
- Sprint 1479: Linked Joint 6 & Joint 10 PIC/address-materialization inventory.

## 2026-12-31 — Updated `ir-text-format.md`
- Sprint 1479: Joint 6 & Joint 10 inventory (IR symbol binding/visibility and PIC address-materialization sites).

## 2026-12-31 — Updated `build-and-verification.md`
- Sprint 1475 Joint 5 slice 2: declarative driver mode table

## 2026-12-31 — Updated `build-and-verification.md`
- Sprint 1474 Joint 5 slice 1: ctor priority + destructor emission, matrix 0 silent

## 2026-12-30 — Updated `isa-backends.md`
- **Sprint 1478** — a returned `_Float16` call result is no longer lost at
  `-O1`+; nested functions use the FP ABI for halves.

## 2026-12-30 — Updated `isa-backends.md`
- **Sprint 1477** — RISC-V half record members use FP registers; unnamed and
  overflow halves use the integer convention; matrix gains `f16`.

## 2026-12-30 — Updated `isa-backends.md`
- **Sprint 1473** — AArch64 half HFAs are passed and returned in `h0..h3`.

## 2026-12-30 — Updated `isa-backends.md`
- **Sprint 1472** — x86-64 records with `_Float16` members are SSE class;
  matrix gains `H2`, `H3`, `FH`, `DH`, `LH`.

## 2026-12-30 — Updated `isa-backends.md`
- **Sprint 1471** — ILP32 `_Complex char`/`short` parameters read from the
  right register/stack word; matrix gains `cchar`, `cshort`.

## 2026-12-30 — Updated `isa-backends.md`
- **Sprint 1470** — `va_arg` of a vector under 8 bytes no longer crashes;
  matrix gains `v4qi`, `v2hi`, `v2qi`.

## 2026-12-30 — Updated `build-and-verification.md`
- **Sprint 1469** — Joint 5 driver/link-mode inventory + mode-matrix probe;
  ctor priority/destructor silent in every mode.

## 2026-12-30 — Updated `frontend-and-types.md`
- **Sprint 1467** — sizeof of a VM member through typeof/arrow/deref/array-element/nested
  spellings reads the captured dimension (was placeholder 0).

## 2026-12-30 — Updated `isa-backends.md`
- **Sprint 1468** — x86-64 packed records of any size up to 16 bytes are MEMORY class; matrix gains `Pack*` types

## 2026-12-30 — Updated `isa-backends.md`
- **Sprint 1466** — RV32 nested stubs forward vectors through the plan; AArch64 `va_start` counts a captured HFA as one pointer

## 2026-12-30 — Updated `own-linker.md`
- **Sprint 1464** — linker-script validation: honored or diagnosed (overlap, containment,
  custom sections, reversed order, parser crashes); SUBALIGN/pattern order/COMMON-in-.bss honored.

## 2026-12-30 — Updated `own-linker.md`
- **Sprint 1463** — ARM GOT sized from live `R_ARM_GOT_BREL` demand: no 256-slot cap
  (excess targets silently got offset 0), no unconditional 1 KiB reserve.

## 2026-12-30 — Updated `zero-rt.md`
- **Sprint 1462** — 32-bit `mmap` and `lseek` match the `size_t` and `off_t` the headers declare

## 2026-12-30 — Updated `isa-backends.md`
- Sprint 1460: RV32 _Complex float and _Complex double FP-bank overflow (cfloat to 2 GPR/stack words, cdouble to 1 GPR/stack pointer without consuming fa7, plus trampolines); riscv32 at 0 known-wrong.

## 2026-12-30 — Updated `isa-backends.md`
- Sprint 1459: Fix RV32 8-byte aligned aggregate and vector ABI

## 2026-12-30 — Updated `isa-backends.md`
- Sprint 1458: Fix RV32 trampoline f32 init and clear RV32 ldouble/cint/cldouble

## 2026-12-30 — Updated `isa-backends.md`
- Sprint 1457: Fix AArch64 and RV64 typedef long double parameter and trampoline ABI

## 2026-12-30 — Updated `isa-backends.md`
- Sprint 1456: Fix AArch32 unaligned VFP load/store for packed structs

## 2026-12-30 — Updated `isa-backends.md`
- Sprint 1455: Fix AArch32 HVA vector struct ABI

## 2026-12-30 — Updated `isa-backends.md`
- Sprint 1453: Fix AArch32 cint and v2sf/v2si variadic ABI

## 2026-12-30 — Updated `isa-backends.md`
- Sprint 1452: Fix AArch64 and RV64 cfloat/cldouble nested trampolines

## 2026-12-30 — Updated `frontend-and-types.md`
- **Sprint 1461** — missing POSIX types in the built-in headers, one guarded fragment per type, virtual `sys/select.h`

## 2026-12-30 — Updated `frontend-and-types.md`
- **Sprint 1454** — built-in `S_IRWXU`, `labs`/`llabs` return types and AArch64 signal stack sizes match musl

## 2026-12-30 — Updated `frontend-and-types.md`
- **Sprint 1448** — built-in `signal.h` / `pthread.h` types share glibc include guards; `<sys/wait.h>` compiles again
## 2026-12-30 — Updated `abi-sysv-x86_64.md`
- Sprint 1451: fix AArch64 and RV64 _Complex double nested-stub entry overflow (nest-D7)

## 2026-12-30 — Updated `abi-sysv-x86_64.md`
- Sprint 1450: use element alignment for AArch64 complex HFA stack slots (clears aarch64 cdouble fixed/ind/vn overflow)

## 2026-12-30 — Updated `abi-sysv-x86_64.md`
- Sprint 1449: preserve VREG_0/VREG_2 before stack-slot LEA in lower_call_complex_ret (clears cint ret-L7 on AArch64/RV64/AArch32)

## 2026-12-30 — Updated `build-and-verification.md`
- **Sprint 1447** — hosted ABI matrix toolchain setup keeps its x86-64 musl out of `build/`

## 2026-12-30 — Updated `build-and-verification.md`
- **Sprint 1438** — ABI matrix (`make test-abi-matrix`) runs in the Heavy workflow with pinned cross toolchains

## 2026-12-30 — Updated `own-linker.md`
- Sprint 1443: NOLOAD canonical routing, section-type routing, startup arrays in GNU order

## 2026-12-30 — Updated `own-linker.md`
- Sprint 1442: own-linker alignment above page size (bss/common/segment p_align)

## 2026-12-30 — Updated `frontend-and-types.md`
- Sprint 1446: musl math.h long double virtual header parity (59 names, Joint 4 unresolved ledger at 0)

## 2026-12-30 — Updated `frontend-and-types.md`
- Sprint 1445: musl pthread.h virtual header parity (76 names)

## 2026-12-30 — Updated `frontend-and-types.md`
- Sprint 1444: musl signal.h and poll.h virtual header parity (28 names)

## 2026-12-30 — Updated `frontend-and-types.md`
- Sprint 1440 — variably-modified typedef struct members, offsetof after VLA members

## 2026-12-30 — Updated `build-and-verification.md`
- Sprint 1439 — hermetic GNU property partial-link fixtures under Bootlin assembler

## 2026-12-30 — Updated `isa-backends.md`
- **Sprint 1437** — AArch32 variadic 16-byte vectors by value; doubleword pad for unnamed expression arguments

## 2026-12-30 — Updated `isa-backends.md`
- **Sprint 1436** — AArch32 named composites in variadic signatures by value; matrix `vn` positions

## 2026-12-30 — Updated `isa-backends.md`
- **Sprint 1435** — AArch32 composites by value: unions, over-aligned and unnamed records; member-based argument alignment; matrix 1174 to 682

## 2026-12-30 — Updated `frontend-and-types.md`
- **Sprint 1434** — virtual `time.h` / `sys/time.h` musl parity; 16-byte ILP32 `struct timeval`, AArch32 time64 names

## 2026-12-30 — Updated `frontend-and-types.md`
- Sprint 1430: _Complex _Float128 objects/values on x86-64; parameter/return residual diagnosed

## 2026-12-30 — Updated `optimization-passes.md`
- Sprint 1429: fixed-width FP/mixed/reduction runtime scalar splats, generalized alias guard

## 2026-12-29 — Updated `build-and-verification.md`
- Sprint 1420: claims check fail-closed inside landing lease `land()`

Older entries are in the [2026 archive](../okf-archive/log-2026.md).

## 2026-12-30 — Updated `optimization-passes.md`
- Sprint 1418: RVV runtime reductions + FP runtime splats + neg diamond; measurement table in chronicle row

## 2026-12-30 — Updated `isa-backends.md`
- Sprint 1418: RVV indexed imm bit-4 contract, VLMAX zero/hadd invariants, header family gaps
## 2026-12-30 — Updated `host-runtime-and-portability.md`
- Sprint 1419: -c and multi-file PE unwind tables by default, structural evidence only

## 2026-12-30 — Updated `own-linker.md`
- Sprint 1419: Win64 .pdata/.xdata in COFF -c objects (ADDR32NB relocs) and multi-file PE links (merge/sort/validate)

## 2026-12-30 — Updated `architecture-pipeline.md`
- Sprint 1417: docs refresh, Joint 11 Slice E and Windows evidence current

## 2026-12-29 — Updated `isa-backends.md`
- Sprint 1411: x86-64 loop-header alignment in both emitters

## 2026-12-29 — Updated `optimization-passes.md`
- Sprint 1411: emitter loop-header alignment note

## 2026-12-29 — Updated `perf-measurements.md`
- Sprint 1411: x86-64 loop-header alignment, sieve residual was layout

## 2026-12-29 — Updated `optimization-passes.md`
- Sprint 1409: closed byte tally gains SWAR main loop

## 2026-12-29 — Updated `perf-measurements.md`
- Sprint 1409: sum_count byte tally SWAR main loop, cnt 4.0x, kernel at gcc parity
- Sprint 1410: runtime integer scalar splats + rotated runtime-bound loops admitted; byte multiply and in-body invariant arithmetic refuse

## 2026-12-29 — Updated `perf-measurements.md`
- Sprint 1410: copy_loop runtime-scalar splat vectorizes; paired ratio vs gcc -O2 1.09 -> 0.75, text 789 -> 978 B (ceiling raised)

## 2026-12-29 — Updated `optimization-passes.md`
- Sprint 1408: LICM store hoisting refuses may-alias in-loop accesses (alias_local miscompile)

## 2026-12-30

- **Sprint 1433** — remaining musl `unistd.h` declarations.
- **Sprint 1432** — flag DCE keeps compares the unroller builds.
- **Sprint 1431** — AArch32 small records stay inside VFP group signatures.
- **Sprint 1428** — AArch32 far label addresses; no cloning of functions with static label tables.
- **Sprint 1427** — AArch32 nested stubs place record parameters by words.
- **Sprint 1426** — member and table-entry calls keep the returned record fields.
- **Sprint 1425** — RV32 ilp32d records with FP fields use FP registers.
- **Sprint 1424** — AArch32 short-vector aggregates and long double records.
- **Sprint 1423** — AArch32 array, complex and long double members count as HFA leaves.

## 2026-12-29

- **Sprint 1422** — AArch32 records no longer split after a stack argument.
- **Sprint 1421** — RV64 16-byte-aligned stack arguments take an even slot.
- **Sprint 1416** — AArch64 nested-function stubs accept vector parameters.
- **Sprint 1415** — AArch64 variadic vectors use SIMD registers.
- **Sprint 1413** — AArch64 records of short vectors are homogeneous aggregates (SIMD registers).
- **Sprint 1412** — `ZeroCCType.long_rank` keeps `long` distinct in type selection.
- **Sprint 1407** — hosted `-mthumb` made to run: A32-word emitters now
  translate to Thumb-2; ISA differential gained a `thumb` column.
- **Sprint 1406** — ILP32 plain 64-bit _Atomic load/store made atomic.
- **Sprint 1400** — RVV runperf vs cross gcc measured (scalar both sides,
  text 1.6–3.1×); LICM rename-hoists invariant slot loads; runtime-scalar
  splat + vector-loop overhead named residuals.
- **Sprint 1405** — gate_select reuses check_claims parser for claim touch globs.
- **Sprint 1404** — gate cache fingerprint binds build flags + compiler SHA-256, excludes gate-control metadata.
- **Sprint 1403** — gate_select fails closed to full without tested-base evidence after a rebase; tested base alone restores classification.
- **Sprint 1402** — 64-bit atomics on ILP32 via zero_rt CAS helpers.
- **Sprint 1401** — OKF log rotation: oldest entries moved verbatim to the 2026 archive; log back under its ~30 KB cap.
- **Sprint 1398** — AArch32 clone: syscall 120 plus child entry (ARM, Thumb, text twin).
- **Sprint 1399** — x86-64 runperf re-measure vs gcc -O2; LICM global-address
  hoist under renamed dest (sieve 1.29×→1.18×); sum_count byte-count
  reduction named worst residual.
- **Sprint 1397** — historical Sprint 857 nested-context proposal archived; live doc keeps the Sprint 865 W^X pool contract only.
- **Sprint 1396** — atomic increment/decrement; x86-64 fetch-add/exchange source register.
- **Sprint 1395** — static pointer conditionals that begin with an address.
- **Sprint 1394** — RVV `vfmv.v.f` esz=2 narrows via FP scratch f15/fa5, not in place on the source (outside PR #2).
- **Sprint 1393** — types of integer constants of 2^31 and above.
- **Sprint 1392** — narrow-atomic width and extension, AArch32 operand/result clobbers,
  x86-64 bitwise fetch register collision.
- **Sprint 1391** — CONTRIBUTING.md outside-PR process (MIT confirmation, sprint assigned at merge, gates, IR/ABI maintainer signoff); README Contributing refreshed.
- **Sprint 1390** — check_claims.py plan-prose drift lint: plan docs must not restate claim status/expiry.

## 2026-12-28

- **Sprint 1389** — floating compound assignment into bit-fields.
- **Sprint 1388** — implicit floating to integer conversion is inserted as a cast and matches explicit casts.
- **Sprint 1387** — 32-bit `long long` parameters receive widened arguments, inlined or called.
- **Sprint 1386** — the omitted-middle conditional `a ?: b` is lowered with `a` evaluated once.
- **Sprint 1385** — scalar static initializers accept a label difference; it stored 0 before.
- **Sprint 1384** — wide string literal elements have `wchar_t`'s or `char32_t`'s signedness.
- **Sprint 1383** — wide and plain character constants have gcc's signedness on every target.
- **Sprint 1382** — static label tables after a nested function resolve in the right function.
- **Sprint 1381** — `#if` does signed arithmetic as signed; `#if -1 < 0` was false.
- **Sprint 1380** — `__builtin_classify_type` matches GCC and is a constant expression.
- **Sprint 1379** — `__label__` names are block-scoped; same-named labels in two blocks no longer miscompile above -O0.
- **Sprint 1378** — labelled final statement of a statement expression has a value. Open: `__label__` scoping at -O1 and above.
- **Sprint 1377** — constant `a ?: b` and floating conditional initializers. Open: pointer `?:` initializers.
- **Sprint 1376** — enums are compatible with `unsigned int` or `int` as in gcc.
- **Sprint 1375** — constant expressions fold in C types; character constants sign-extend where char is signed. Open: `#if` character constants stay unsigned.
- **Sprint 1374** — packed enums are narrow, enums wider than 32 bits are 64-bit, and narrow fixed-type enums load at their width. Open: `sizeof` of a 64-bit enumerator is 4.
- **Sprint 1373** — fast integer predefines follow the virtual `stdint.h` (musl). Open: glibc hosts use 64-bit 16/32-bit fast types.
- **Sprint 1372** — the trailing-qualifier loop takes `_Atomic`; the type walker decays array arms of `?:`.
- **Sprint 1371** — Thumb VLA: `it eq` before the saved-SP `moveq` in `-S`, Thumb-2 encodings for `vla_alloc` in the MC emitter. Direct Thumb object output still crashes for hosted programs.
- **Sprint 1370** — the unevaluated type walker types `({ ... })` by parsing the block into a scratch arena and typing its last item before the block's scope closes.
- **Sprint 1369** — `zc_strip_hide_suffix` removes the `~N` rename suffix in diagnostics and DWARF names.
- **Sprint 1368** — `zc_parse_gnu_auto_decl` applies the 1351 renaming from the `;` on, so the initializer still sees the outer name.
- **Sprint 1367** — 917 docs drift corrected: prose no longer restates claim status/expiry (917 landed); live state is in `in-flight/` + generated `IN-FLIGHT.md`.
- **Sprint 1356** — development/architecture/hardening/Windows docs refreshed to the live board (Joint 9 landed, Joint 10 before Joint 13, Slice D closed, 917 expiry undecided).

## 2026-12-26

- **Sprint 1366** — local scope end: the parser marks a block's and a `for` statement's declarations `scope_ended` as it leaves them, the flags are cleared after each body parse, and lowering ends `for`-init names after the loop (entry count kept on the `NODE_FOR` `desig_idx`). A nested function's capture snapshot takes only live locals.
- **Sprint 1365** — variably modified rows: one saved slot per runtime dimension, `zc_vm_row_sym` reports the subscript depth, row `sizeof` expressions lowered from the operand.
- **Sprint 1364** — PE COFF objects: clean REL32 addends, exact symbol match, `.data` relocations, `.bss`, internal-linkage symbols; function addresses in the direct PE writer.
- **Sprint 1363** — ms_abi/Win64 frames reserve all seven callee-saved GPR slots.
- **Sprint 1362** — parenthesized string initializers, narrow `?:` sizeof, row-pointer `sizeof *p`, atomic aggregate `_Alignof`.
- **Sprint 1361** — `(*v)[n]` parameters record their runtime row bound for entry evaluation.
- **Sprint 1360** — single-unit PE images emit `.pdata`/`.xdata` by default; COFF objects and multi-unit links still do not.
- **Sprint 917** — native Win64 unwind test (MinGW-only) added to CI; PE output needs `-fseh` for `.pdata`.
- **Sprint 1359** — built-in `stdint.h`/`inttypes.h` take 64-bit and pointer ranks from the target predefines, matching musl.
- **Sprint 1358** — the driver warns for `-fPIC`/`-fPIE` on ELF (Joint 10 stage 0 complete).
- **Sprint 1357** — `setup_musl_cross.sh` fetches the GCC source from a mirror list; the SHA-256 still decides what is accepted.
- **Sprint 1354** — `zero_cc_parse_param_list` re-parses a `name(`-shaped parameter with the declarator parser (C99 6.7.6.3p8).
- **Sprint 1355** — the function record takes the renamed (`name~N`) parameter names, which the inliner matches against the body.
- **Sprint 1353** — `vla_dim` references in local types are cloned alongside the deferred (`lto_defer`) function body.
- **Sprint 1352** — row-pointer arithmetic scales by the runtime row stride; a local `T (*p)[n]` keeps its bound in a hidden slot (`NODE_DECL_ROW_BOUND`).
- **Sprint 1351** — block-scope hiding of typedef names and enumeration constants by token renaming (`parser/scope_hide.h`).
- **Sprint 1350** — `lower_member_chain_addr` starts from the SROA member slot when the chain's first segment is a scalar-replaced member (`h.p->v` segfaulted).
- **Sprint 1349** — the aarch64, riscv and aarch32 `vla_alloc` emitters (raw and text) honor the saved-SP watermark slot.
- **Sprint 1075** — unsupported `_BitInt` diagnostic (a file's own `_BitInt` identifier is kept); ELF `-shared` rejected (Joint 10 stage 0, `-shared` half).
- **Sprint 1073** — `sizeof (T[]){...}` completes the array type from its initializer in the constant evaluator, the AST builder and the type walker through one helper.
- **Sprint 1072** — prefixed character literals carry their type and masked value from the lexer through the parser, type walker, semantic pass and constant initializers.
- **Sprint 1071** — leading `_Atomic` before `struct`/`union`/`enum` in block-scope and member declarations; atomic aggregate member layout.
- **Sprint 1333** — `ms_abi` vector and `_Complex` arguments
  (`joint_hardening_plan.md`, Joint 11 slice D).
- **Sprint 1332** — record `?:` over call results
  (`joint_hardening_plan.md`, Joint 11).
- **Sprint 1331** — `ms_abi` on function-pointer parameters
  (`joint_hardening_plan.md`, Joint 11 slice D).
- **Sprint 1330** — Windows lessons from Go and Rust (`windows.md`).
- **Sprint 1329** — `ms_abi` record call results; matrix `cbret` rows
  (`joint_hardening_plan.md`, Joint 11 slice D).
- **Sprint 1327** — `win64` rows in the ABI matrix (`joint_hardening_plan.md`,
  Joint 11 slice D).
- **Sprint 1325** — development plan / architecture / joint sequencing
  refreshed: Windows neighborhood, Joint 11 B/C/D progress, canonical
  type view, Joint 9 expiry 2027-01-06 (`architecture-pipeline.md`,
  `frontend-and-types.md`, `host-runtime-and-portability.md`).
- **Sprint 1324** — Windows neighborhood plan (`docs/windows.md`):
  MinGW-w64 + UCRT, executable first, DLLs after classification, native
  CI evidence bar (`host-runtime-and-portability.md`).
- **Sprint 1323** — one x87 boundary predicate (`joint_hardening_plan.md`,
  Joint 11 slice D).
- **Sprint 1322** — call convention follows the callee; record sret copies
  every byte (`abi-sysv-x86_64.md`).
- **Sprint 1321** — one System V record class (`joint_hardening_plan.md`,
  Joint 11 slice D).
- **Sprint 1320** — record head `aligned(N)` takes effect
  (`frontend-and-types.md`).
- **Sprint 1319** — a compound literal of a memory-class record is
  address-form (`abi-sysv-x86_64.md`).
- **Sprint 1318** — an array element that is a record is never a scalar
  initializer target (`frontend-and-types.md`).
- **Sprint 1317** — function entry reads the shared SysV placement
  (`abi-sysv-x86_64.md`).
- **Sprint 1316** — lease wording corrected to post-cutover practice in
  AGENTS.md, ARCHITECTURE.md, and `build-and-verification.md`.
- **Sprint 1315** — `va_start` and nested stubs share one SysV placement
  (`abi-sysv-x86_64.md`).
- **Sprint 1314** — a vector member is an SSE leaf in mixed records
  (`abi-sysv-x86_64.md`).
- **Sprint 1313** — a block-scope `extern` hides nothing
  (`frontend-and-types.md`).
- **Sprint 1312** — a record wrapping a 16-byte vector is SSE+SSEUP
  (`abi-sysv-x86_64.md`).
- **Sprint 1311** — a called name binds to the innermost declaration
  (`frontend-and-types.md`).
- **Sprint 1310** — misaligned 9-16 byte records are MEMORY class
  (`abi-sysv-x86_64.md`).
- **Sprint 1309** — a padding-only eightbyte takes no register
  (`abi-sysv-x86_64.md`).
- **Sprint 1308** — `_Complex double` is never split between XMM and stack
  (`abi-sysv-x86_64.md`).
- **Sprint 1307** — `long double` typedef parameters keep their ABI
  (`abi-sysv-x86_64.md`).
- **Sprint 1306** — 8-byte vectors are SSE class (`abi-sysv-x86_64.md`).
- **Sprint 1305** — `_Complex` struct members keep their floating class
  (`abi-sysv-x86_64.md`).
- **Sprint 1304** — nested-function frame, parent and capture rules
  (`abi-sysv-x86_64.md`).
- **Sprint 1334** — `ms_abi` 16-byte parameters (vector, `_Complex`,
  `__int128`) received by reference; `__int128` arguments passed the same way.
- **Sprint 1335** — `ms_abi` 16-byte vector and `__int128` results use XMM0.
- **Sprint 1336** — `ms_abi` `_Complex` results follow the Win64 record rule.
- **Sprint 1337** — block scope `ms_abi` declarations parse; capturing `ms_abi`
  nested functions cannot have their address taken (parked, see
  `docs/ms_abi_nested_functions.md`).
- **Sprint 1338** — record call results returned across calling conventions.
- **Sprint 1339** — complex arguments to scalar `ms_abi` parameters.
- **Sprint 1340**: one System V rule places the SSE-class units of a record argument at the call site (`sysv_call.h`).
- **Sprint 1341**: `va_arg` two-unit reads take their banks from `ZcSysvClass` and share one cursor rule (`sysv_vaarg.h`).
- **Sprint 1342**: frame temporaries start past the callee-saved save area; long double leaf returns no longer clobber the caller's registers.
- **Sprint 1343**: RISC-V nested functions use the target binary128 convention for `long double`.
- **Sprint 1344**: `sizeof` types calls on members, array elements and call results.
- **Sprint 1348**: 64-bit integer abs built-ins fixed on 32-bit targets.
- **Sprint 1347**: virtual `inttypes.h` functions and `sys/stat.h` at-style calls; `S_ISFIFO`/`S_ISCHR` fixed.
- **Sprint 1346**: a parameter's leading `ms_abi` no longer changes the outer function.
- **Sprint 1070**: grouped typedef lists parse one declarator at a time.
- **Sprint 1069**: C23 `auto` bugs confirmed fixed; regression case added.
- **Sprint 1068**: inner-block record tags get their own internal name.
- **Sprint 1067**: VLA typedef bounds are captured in hidden locals; typedef-named objects take the VLA path.
- **Sprint 1066**: each file-scope declarator in a list is dispatched by its own shape.
- **Sprint 1345**: `ms_abi` functions save and restore xmm6 to xmm15.
- **Sprint 1303** — x86-64 nested-function stubs place by-value records and
  16B vectors as System V does (`abi-sysv-x86_64.md`).

## 2026-12-26 — Updated `abi-sysv-x86_64.md`
- Sprint 1302: `__int128` argument placement.
- Sprint 1301: a 9-16B record argument never splits between registers and stack.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1300: x86-64 record return query over the ABI view.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1299: one canonical type view for ABI placement (Joint 11 slice C).

## 2026-12-25 — Updated `build-and-verification.md`
- Sprint 1298: Joint 11 ABI matrix gate and known-wrong ratchet.

## 2026-12-25 — Updated `isa-backends.md`
- Sprint 1297: callee-saved FP registers on AArch32 and RISC-V.

## 2026-12-26 — Updated `build-and-verification.md`
- Sprint 1296: hardening plan critique review — Joints 12–13 added, closure rule, Joint 11 B/C sequencing + canonical type view, Joint 6 minimal slice, Joint 9 expiry decision recorded.
- Sprint 1295: development plan refreshed to current board (lease, Joints 9–11, PIC-lite, aports sequencing).
- Sprint 1294: coding style guide audited and refreshed (claims, lease, gates, readability, vendored deps).
## 2026-12-25 — Updated `build-and-verification.md`
- Sprint 1293: gcc.dg cases are live torture tests via c-torture wrappers; README corrected.

## 2026-12-25 — Updated `isa-backends.md`
- Sprint 1292: LP64D FP-record arguments and returns.

## 2026-12-25 — Updated `isa-backends.md`
- Sprint 1291: text-assembly nested stubs mirror the raw stubs.

## 2026-12-25 — Updated `isa-backends.md`
- Sprint 1290: AArch64 even-register rule for 16-byte-aligned arguments.

## 2026-12-25 — Updated `isa-backends.md`
- Sprint 1289: two-word records at the last argument register and in nested-function stubs.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1286: extern record objects by value.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1285: record assignment values.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1284: grouped record values in elided brace lists.

## 2026-12-25 — Updated `isa-backends.md`
- Sprint 1283: nested functions with quad values.

## 2026-12-25 — Updated `isa-backends.md`
- Sprint 1282: x86-64 one-word FP records use XMM registers (also `abi-sysv-x86_64.md`).

## 2026-12-25 — Updated `isa-backends.md`
- Sprint 1281: unions too large for registers are MEMORY class.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1280: record values of comma and statement expressions.

## 2026-12-25 — Updated `own-linker.md`
- Sprint 1279: partial linker merges GNU property notes with GNU ld -r semantics instead of rejecting ordinary GCC objects (Dec 25 nightly partial-empty-path).

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1278: record values as brace-initializer elements.

## 2026-12-25 — Updated `isa-backends.md`
- Sprint 1277: AArch64 HFA results.

## 2026-12-25 — Updated `isa-backends.md`, `hermetic-toolchain-roadmap.md`
- Sprint 1276: AArch64 fixed HFA arguments and nested-function stubs; corrected the AArch64 `long double` format.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1275: bit-field promotion in the unevaluated type walker.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1274: variable-length array row strides.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1273: wide strings into array members.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1272: signedness of enum members and bit-fields.

## 2026-12-25 — Updated `build-and-verification.md`
- Sprint 1271: vendored-dep READMEs and deliberate-update scripts for bearssl, quickjs, ryu, c-torture, gcc.dg.

## 2026-12-25 — Updated `frontend-and-types.md`
- Sprint 1270: compound-literal and conditional pointers in static initializers.
