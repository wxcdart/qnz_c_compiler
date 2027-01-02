---
type: Log
title: ZeroCC OKF Knowledge Bundle Log
description: Newest-first changelog tracking how and when the ZeroCC OKF knowledge bundle evolves alongside compiler sprints. Capped at ~30 KB; older entries rotate to docs/okf-archive/.
resource: okf/log
tags: [zerocc, changelog, log, okf]
timestamp: 2027-01-02T00:53:00Z
generated: antigravity-agent
verified: engineering-lead
status: active
---

# ZeroCC OKF Bundle Log

## 2027-01-02 — Updated `abi-sysv-x86_64.md`
- Sprint 1614: Joint 7 Slice 7.1 x86-64 W^X callback pool smoke (static/PIE/shared/multi-TU/own-linker), STB_LOCAL nested/stub linkage, and make test-nested-pool gate
## 2027-01-02 — Updated `build-and-verification.md`
- Sprint 1608: Darwin Stage 5 native macOS CI smoke (macos-15-intel), LC_UUID + LC_BUILD_VERSION.

## 2027-01-01 — Updated `target-model.md`
- Sprint 1598: ARM and Thumb soft float across calls (base AAPCS).
## 2027-01-01 — Updated `host-runtime-and-portability.md`
- Sprint 1597: Mach-O object symbols/relocations interop, own-link consumes.

## 2027-01-01 — Updated `host-runtime-and-portability.md`
- Sprint 1596: Darwin mod_init/mod_term startup, entry envp/apple, Darwin -S text.

## 2027-01-01 — Updated `host-runtime-and-portability.md`
- Sprint 1595: Mach-O relocation/binding (Joint 10 PIC, __got, LC_DYLD_INFO_ONLY rebase/bind, loader slide/bind/atexit, TLS diagnoses).

## 2027-01-01 — Updated `host-runtime-and-portability.md`
- Sprint 1594: Darwin target identity (__APPLE__/__MACH__, no __linux__), -arch and -mmacosx-version-min.

## 2027-01-01 — Updated `host-runtime-and-portability.md`
- Sprint 1593: Darwin neighborhood inventory in docs/darwin.md; silent-wrong globals/macros/extern-data/TLS probed, slices 1594-1597 claimed.
## 2027-01-01 — Updated `target-model.md`
- Sprint 1592: ARM and Thumb soft float within a function (`-c`, `-S`)

## 2027-01-01 — Updated `ir-and-regalloc.md`
- Sprint 1591: OP_X86_CRYPTO128 added (546 opcodes, payload_undeclared 291 -> 292).

## 2027-01-01 — Updated `frontend-and-types.md`
- Sprint 1591: AES-NI/PCLMULQDQ intrinsics provided; -maes/-mpclmul macros; GCC 4.8 blocker cleared, version unchanged.

## 2027-01-01 — Updated `target-model.md`
- Sprint 1589: RV32 soft float has no frame-size limit

## 2027-01-01 — Updated `target-model.md`
- Sprint 1588: ARM `-mfloat-abi=softfp` is refused on floating use

## 2027-01-01 — Updated `host-runtime-and-portability.md`
- Sprint 1586: PE imports route to ucrtbase.dll; stdio/stdarg UCRT surface

## 2027-01-01 — Updated `host-runtime-and-portability.md`
- Sprint 1585: PE entry stub parses GetCommandLineA into argc/argv

## 2027-01-01 — Updated `abi-sysv-x86_64.md`
- Sprint 1584: __builtin_ms_va_start/end/copy and __builtin_ms_va_list supported

## 2027-01-01 — Updated `frontend-and-types.md`, `host-runtime-and-portability.md`
- Sprint 1583: Windows PE target is LLP64 (4-byte long, 2-byte wchar_t, _WIN32)

## 2027-01-01 — Updated `architecture-pipeline.md`
- Sprint 1581: ARCHITECTURE.md and joint plan sequencing refreshed to landed state

## 2027-01-01 — Updated `target-model.md`
- Sprint 1582: RV32 soft float handles `<math.h>` and frames up to 16 KiB

## 2027-01-01 — Updated `target-model.md`
- Sprint 1579: RV32 soft float links against a soft musl named by ZC_RV32_MUSL

## 2027-01-01 — Updated `frontend-and-types.md`
- Sprint 1571: advertised GCC version 4.7.0, and what it turns on

- Sprint 1569: decimal floating types are rejected outside x86-64

- Sprint 1568: AArch64 _Complex long double parts are real binary128 objects

- Sprint 1567: Joint 12 Slice 12.3 remaining record-representation consumers migrated; compatibility aliases retired

## 2027-01-01 — Updated `zero-rt.md`
- Sprint 1565: zero-rt-plan.md refreshed to landed state; plan pointer from zero-rt.md

## 2027-01-01 — Updated `target-model.md`
- Sprint 1561: RV32 soft float across calls

## 2027-01-01 — Updated `target-model.md`
- Sprint 1559: RV32 soft float inside a function for -c and -S

## 2027-01-01 — Updated `target-model.md`
- Sprint 1555: Cortex-M builds Thumb; more no-FPU spellings refused

## 2027-01-01 — Updated `frontend-and-types.md`
- Sprint 1553: Joint 12 Slice 12.2 aggregate value representation contract (record_repr.h) and assign/expr/lvalue migration

## 2027-01-01 — Updated `target-model.md`, `isa-backends.md`
- Sprint 1554: FPU-less requests fail on FP use

## 2027-01-01 — Updated `ir-and-regalloc.md`
- Sprint 1552: Joint 6 inventory Part 1b (Sprints 1506, 1526-1527, 1532, 1536, 1538-1541), tools/README.md refresh, and test/jit/bitfield_unsigned_divmod.c regression test

## 2027-01-01 — Updated `target-model.md`
- Sprint 1551: VFP-variant ABI sites ask the target table

## 2027-01-01 — Updated `target-model.md`, `isa-backends.md`, `own-linker.md`
- Sprint 1550: float ABI facts moved into the target table

## 2027-01-01 — Updated `target-model.md`, `own-linker.md`
- Sprint 1549: board triples link the bare-metal runtime and startup

## 2027-01-01 — Added `target-model.md`; updated `isa-backends.md`, `own-linker.md`, `index.md`
- Sprint 1548: target model page (ISA profile and environment); removed Cortex-M and RV32I soft-float overclaims

## 2027-01-01 — Updated `isa-backends.md`, `build-and-verification.md`
- Sprint 1543: RV32 hosted linking uses a hard-float (ilp32d) musl only

## 2027-01-01 — Updated `isa-backends.md`
- Sprint 1542: sigsetjmp/siglongjmp in the built-in setjmp.h

## 2027-01-01 — Updated `ir-and-regalloc.md`
- Sprint 1541: Joint 6 closure — retire legacy 0xFE flags sentinel from ir_verify.c/opt_gvn.c (flags_legacy_0xfe_allowed: False, 25 contracts at baseline) and refresh docs/joint_hardening_plan.md

## 2027-01-01 — Updated `ir-and-regalloc.md`
- Sprint 1540: Joint 6 imm64 payload declaration (97 ops) and AOT_FULL containment (ZC_V_PAYLOAD), closing all 5 payload-mask bits across 545 opcodes (payload_undeclared_ops 343 -> 291)

## 2027-01-01 — Updated `ir-and-regalloc.md`
- Sprint 1539: Joint 6 cond payload declaration (172 ops), AOT_FULL containment (ZC_V_PAYLOAD), binop unsigned-mark & opt stale-cond fixes (payload_undeclared_ops 506 -> 343)

## 2027-01-01 — Updated `ir-and-regalloc.md`
- Sprint 1538: Joint 6 width payload declaration (23 ops), AOT_FULL containment (ZC_V_PAYLOAD), stale-width cleanup in opt passes (payload_undeclared_ops 528 -> 506)

## 2026-12-31 — Updated `isa-backends.md`
- Sprint 1537: the built-in <elf.h> is now generated from the vendored musl header.

## 2026-12-31 — Updated `ir-and-regalloc.md`
- Sprint 1536: Joint 6 ratchet — alias payload declared on 17 rows (16 load/store forms + OP_CALL call flags), AOT_FULL ZC_V_PAYLOAD alias containment; ir_contract_check payload_alias_ops (undeclared 544 -> 528).

## 2026-12-31 — Updated `frontend-and-types.md`
- Sprint 1535: objects, parameters and members of never-defined struct or union types are errors.

## 2026-12-31 — Updated `isa-backends.md`
- Sprint 1533: the x86-64 machine-code emitter now pushes a by-value record over 256 bytes when it is the only argument.

## 2026-12-31 — Updated `own-linker.md`
- Sprint 1522: Joint 10.4c ET_DYN input reader (DT_SONAME -> DT_NEEDED), -shared --zerocc-link driver wiring, and empty-PATH hermetic .so gate (test-pic 58/58, test-sysroot 28/28)

## 2026-12-31 — Updated `own-linker.md`
- Sprint 1521: Joint 10.4b own-linker x86-64 eager .plt/.got.plt/.rela.plt (R_X86_64_JUMP_SLOT, DF_BIND_NOW) and undefined external imports (56/56 PASS)

## 2026-12-31 — Updated `own-linker.md`
- Sprint 1520: Joint 10.4a own-linker x86-64 ET_DYN shared-library core (W^X segments, .dynsym/.gnu.hash/.got/.dynamic/.rela.dyn, glibc+dynlink gate 54/54 PASS)

## 2026-12-31 — Updated `global-data-relocs.md`
- Sprint 1517: Joint 10.3d RISC-V 64/32 PIC-lite (AUIPC + R_RISCV_GOT_HI20 + R_RISCV_CALL_PLT) and -shared with QEMU .so gate (51/51 PASS)

## 2026-12-31 — Updated `global-data-relocs.md`
- Sprint 1516: Joint 10.3c AArch64 PIC-lite (ADRP+:got:) and -shared support with qemu-aarch64-static dynlink.c gate (45/45).

## 2026-12-31 — Updated `tls-static.md`
- Sprint 1515: Joint 10.3b x86-64 General-Dynamic TLS (R_X86_64_TLSGD + __tls_get_addr), call barrier & non-leaf 16B alignment, dlopen pthread gate (41/41).

## 2026-12-31 — Updated `global-data-relocs.md`
- Sprint 1514: Joint 10.3a ZcPicMode, -fsemantic-interposition preemption boundary, -fPIE copy-reloc avoidance, and LD_PRELOAD interposition gate (37/37).

## 2026-12-31 — Updated `ir-and-regalloc.md`
- Sprint 1532: Joint 6 ratchet — ZcOpSig payload mask (cond/width/alias/call/imm64 bits), OP_CALL alone declares the call payload, AOT_FULL ZC_V_PAYLOAD containment; ir_contract_check payload rows (undeclared 545 -> 544).

## 2026-12-31 — Updated `frontend-and-types.md`
- Sprint 1531: sizeof through a pointer declared before a block-scope struct definition is no longer 0.

## 2026-12-31 — Updated `optimization-passes.md`
- Sprint 1530: ADCE keeps AVX-512 opmask register writes; -O2/-O3 mask arithmetic no longer reads a stale register.

## 2026-12-31 — Updated `ir-and-regalloc.md`
- Sprint 1527: Joint 6 ratchet — temp `ZcTypeRef` boundary type and growable temp-tag table (65535 cap removed, `ir_contract_check.py` baseline moved).

## 2026-12-31 — Updated `frontend-and-types.md`
- Sprint 1529: sizeof/_Alignof reject never-defined struct and union types.

## 2026-12-31 — Updated `frontend-and-types.md`
- Sprint 1528: per-type pthread guards, so sys/types.h and a sysroot pthread.h mix under -static.

## 2026-12-31 — Updated `optimization-passes.md`
- Sprint 1525: ADCE keeps SVE predicate writes; Heavy SVE execution gate fixed.

## 2026-12-31 — Updated `frontend-and-types.md`
- Sprint 1526: Joint 6.1 remainder visibility declaration merging, pragma push/pop, gnu::visibility, text undefined directives.

## 2026-12-31 — Updated `zero-rt.md`
- Sprint 1524: zero_rt ftruncate and truncate on the Linux targets.

## 2026-12-31 — Updated `isa-backends.md`
- Sprint 1518: AArch32 default link is static musl; ARM/Thumb MOVW/MOVT .rodata carry fixed in elf_writer.c.

## 2026-12-31 — Updated `frontend-and-types.md`
- Sprint 1523 Joint 12.1 representation differential corpus landed; probe clean vs GCC O0-O3 AOT+JIT.

## 2026-12-31 — Updated `zero-rt.md`
- Sprint 1513: Joint 10.2b -fvisibility=hidden, PIC zero_rt_pic.a / libzero_rt.so, errno/malloc policy, driver_mode_matrix shared 13/13 ok, make test-pic 33/33.

## 2026-12-31 — Updated `tls-static.md`
- Sprint 1512: Joint 10.2a x86-64 Initial-Exec TLS (R_X86_64_GOTTPOFF) via addr_mat.h for -fPIC/-shared, -ftls-model=local-exec|initial-exec, ZC_MODE_SHARED.tls=true.

## 2026-12-31 — Updated `global-data-relocs.md`
- Sprint 1510: Joint 10.1b x86-64 ELF -shared/-pie driver support, x86_tramp_data_address PIC-lite, ZC_MODE_SHARED update, and make test-pic differential gate (pic_stage1_diff.py).

## 2026-12-31 — Updated `global-data-relocs.md`
- Sprint 1509 (Joint 10.1a): ZcAddrMatClass classifier (addr_mat.h), optimizer queries, and x86-64 PIC-lite raw/text emitters (PC32 + REX_GOTPCRELX, zero DT_TEXTREL).

## 2026-12-31 — Updated `ir-and-regalloc.md`
- Sprint 1506 (Joint 6.2): separate REG_FLAGS (1) from FLAGS_NONE (0xFF), fix flag_dce/ADCE/live_range/GVN flag checks, add ZC_V_FLAGS_RANGE, and ratchet ir_contract_check.py.

## 2026-12-31 — Updated `ir-text-format.md`
- Sprint 1505 (Joint 6.1): symbol binding (private/weak) and visibility (hidden/protected) across C attributes, ZIR, ELF writer, and text asm.

## 2026-12-31 — Updated `isa-backends.md`
- **Sprint 1511** — built-in headers gain musl constants.

## 2026-12-31 — Updated `isa-backends.md`
- **Sprint 1508** — repo include headers mirror the built-in ones.

## 2026-12-31 — Updated `isa-backends.md`
- **Sprint 1507** — built-in prototypes match musl.

## 2026-12-31 — Updated `isa-backends.md`
- **Sprint 1504** — built-in header record layouts match musl.

## 2026-12-31 — Updated `isa-backends.md`
- **Sprint 1503** — AArch32 half parameter unpacking order.

## 2026-12-31 — Updated `build-and-verification.md`
- Sprint 1501: wire make test-opt-contracts into Makefile, gate_select.py, and per-push CI to close Joint 14.

## 2026-12-31 — Updated `optimization-passes.md`
- Sprint 1500: harden SLP aliasing/barriers/broadcast, GVN/PRE index/width/flags/restrict safety, loop_delete multi-exit/slot overlap, loop_unswitch preheader seq, and branchless volatile/type guards.

## 2026-12-31 — Updated `isa-backends.md`
- **Sprint 1502** — per-target vector alignment cap.

## 2026-12-31 — Updated `isa-backends.md`
- **Sprint 1499** — Win64 32-byte vector return and stack parameters.

## 2026-12-31 — Updated `build-and-verification.md`
- **Sprint 1498** — Joint 5 probe: helper note scoped to exact runtime helpers (1485 header-coverage breakage), unimplemented `-f`/`-m` warn, `-m32` diagnosed.

## 2026-12-31 — Updated `isa-backends.md`
- **Sprint 1497** — 32-byte vector argument placement.

## 2026-12-31 — Updated `isa-backends.md`
- **Sprint 1496** — `_Complex _Float16` argument and return placement.

## 2026-12-31 — Updated `isa-backends.md`
- **Sprint 1495** — 16-byte integer complex placement; ILP32 aligned records.

## 2026-12-31 — Updated `isa-backends.md`
- **Sprint 1494** — AArch32 homogeneous aggregates; small vector alignment.

## 2026-12-31 — Updated `isa-backends.md`
- **Sprint 1493** — trampolines classify scalar halves as FP arguments.

## 2026-12-31 — Updated `isa-backends.md`
- **Sprint 1492** — AArch32 half records and stacked half scalars as arguments.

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
