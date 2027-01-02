---
type: Log
title: ZeroCC OKF Knowledge Bundle Log
description: Newest-first changelog tracking how and when the ZeroCC OKF knowledge bundle evolves alongside compiler sprints. Capped at ~30 KB; older entries rotate to docs/okf-archive/.
resource: okf/log
tags: [zerocc, changelog, log, okf]
timestamp: 2027-01-02T12:58:07Z
generated: antigravity-agent
verified: engineering-lead
status: active
---

## 2027-01-02 — Updated `target-model.md`, `zero-rt.md`
- Sprint 1660: zerocc links integer Cortex-M0 images; new integer helpers.

## 2027-01-02 — Updated `target-model.md`
- Sprint 1659: `-eabi` is bare metal; missing AArch64/RV64 startup is an error.

## 2027-01-02 — Updated `target-model.md`
- Sprint 1656: `-ffreestanding` stays Linux on Linux targets.

## 2027-01-02 — Updated `target-model.md`
- Sprint 1655: 15h probe; `-ffreestanding` removes `__linux__`.

## 2027-01-02 — Updated `isa-backends.md`
- Sprint 1652: AArch32 records passed to functions declared with ().

## 2027-01-02 — Updated `architecture-pipeline.md`
- Sprint 1654: ARCHITECTURE.md refreshed to landed state (Darwin, Joint 10.5/13, Cortex-M0); Darwin native smoke labeled unobserved.

## 2027-01-02 — Updated `build-and-verification.md`
- Sprint 1653: README support-matrix notes corrected to landed PIC/RVV/native-evidence state; darwin-native run labeled unobserved.

## 2027-01-02 — Updated `build-and-verification.md`
- Sprint 1651: README distilled to a short front door; stale PIC/shared status corrected to landed Joint 10/10.5.

## 2027-01-02 — Updated `isa-backends.md`
- Sprint 1650: signaling NaN bits through small float objects.

## 2027-01-02 — Updated `zero-rt.md`
- Sprint 1649: semihosting output and exit status.

## 2027-01-02 — Updated `target-model.md`
- Sprint 1649: Cortex-M0 boot check.

## 2027-01-02 — Updated `target-model.md`
- Sprint 1648: -g on Cortex-M0.

## 2027-01-02 — Updated `target-model.md`
- Sprint 1646: packed structs on Cortex-M0; atomic store wording fixed.

## 2027-01-02 — Updated `target-model.md`
- Sprint 1645: hosted CI runs the Cortex-M0 tests.

## 2027-01-02 — Updated `zero-rt.md`
- Sprint 1644: where M0 float helpers come from.

## 2027-01-02 — Updated `target-model.md`
- Sprint 1644: soft float on Cortex-M0.

## 2027-01-02 — Updated `zero-rt.md`
- Sprint 1643: Cortex-M0 bare-metal zero_rt archive.

## 2027-01-02 — Updated `target-model.md`
- Sprint 1643: Cortex-M0 bare-metal zero_rt archive.

## 2027-01-02 — Updated `isa-backends.md`
- Sprint 1642: ARMv6-M RSC and DMB lowering.

## 2027-01-02 — Updated `target-model.md`
- Sprint 1642: ARMv6-M 64-bit negation, DMB and string routines.

## 2027-01-02 — Updated `target-model.md`
- Sprint 1641: ARMv6-M division and 64-bit arithmetic supported via libgcc.

## 2027-01-02 — Updated `isa-backends.md`
- Sprint 1641: Cortex-M0 divide and 64-bit helpers through libgcc.

## 2027-01-02 — Updated `target-model.md`
- Sprint 1640: ARMv6-M freestanding integer objects accepted; other requests refused.

## 2027-01-02 — Updated `isa-backends.md`
- Sprint 1640: Cortex-M0 freestanding integer objects.

## 2027-01-02 — Updated `isa-backends.md`
- Sprint 1639: ARMv6-M register shifts, extends, BX/BLX and branch slots.

## 2027-01-02 — Updated `isa-backends.md`
- Sprint 1638: ARMv6-M load, store and push/pop lowering.

## 2027-01-02 — Updated `isa-backends.md`
- Sprint 1635: AArch32 pcs("aapcs")/pcs("aapcs-vfp") per-signature
  calling-convention selection; split-TU pcs_mixed regression.

# ZeroCC OKF Bundle Log

## 2027-01-02 — Updated `isa-backends.md`
- Sprint 1637: isolated ARMv6-M ALU lowering and Thumb-1 execution differential.

## 2027-01-02 — Updated `target-model.md`

- Sprint 1636: RV32 soft float `double _Complex` divide.

## 2027-01-02 — Updated `target-model.md`

- Sprint 1634: bare-metal `zero_rt` archives provide `sqrt`, `sqrtf`, `fma`, `fmaf`.

## 2027-01-02 — Updated `global-data-relocs.md`
- Sprint 1633: ELF writer symbol indices uint32_t; >65535-symbol objects no longer wrap relocation targets.

## 2027-01-02 — Updated `global-data-relocs.md`
- Sprint 1630: Joint 10.5e matrix gate; Joint 10.5 complete.

## 2027-01-02 — Updated `global-data-relocs.md`
- Sprint 1629: Joint 10.5d switch/label/setjmp/nested PIC parity raw+text.

## 2027-01-02 — Updated `global-data-relocs.md`
- Sprint 1628: Joint 10.5c AArch32 GOT_PREL/PLT/-shared; pool branch/addend fixes.

## 2027-01-02 — Updated `target-model.md`

- Sprint 1632: RV32 soft float returns `float _Complex` and `double _Complex`.

## 2027-01-02 — Updated `target-model.md`

- Sprint 1625: RV32 without `M` calls libgcc-named multiply and divide helpers.

## 2027-01-02 — Updated `global-data-relocs.md`
- Sprint 1627: Joint 10.5b AArch32 PIC REL32 pool + .data.rel.ro.

## 2027-01-02 — Updated `global-data-relocs.md`
- Sprint 1626: Joint 10.5a PIC/PIE predefined macro levels.

## 2027-01-02 — Updated `global-data-relocs.md`
- Sprint 1621: Joint 10.4d cross-ISA own-linker ET_DYN shared libraries (AArch64 and RISC-V 64)

## 2027-01-02 — Updated `ir-and-regalloc.md`
- Sprint 1617: Joint 13 Slices 13.1-13.2 — burn emitter_diff_baseline to 0 (x86_64_asm_call FP slots), shared zc_call_unpack_args and multi-ISA zc_tramp_build_plan (tramp_plan.h), make test-emitter-diff gate

## 2027-01-02 — Updated `architecture-pipeline.md`
- Sprint 1616: Joint 5 closure — mode-conflict validation (zc_driver_mode_validate), mode-table W^X pool helper, -O0..-O3 driver matrix + conflict gate (make test-driver-matrix)

## 2027-01-02 — Updated `abi-sysv-x86_64.md`
- Sprint 1614: Joint 7 Slice 7.1 x86-64 W^X callback pool smoke (static/PIE/shared/multi-TU/own-linker), STB_LOCAL nested/stub linkage, and make test-nested-pool gate
## 2027-01-02 — Updated `build-and-verification.md`
- Sprint 1608: Darwin Stage 5 native macOS CI smoke (macos-15-intel), LC_UUID + LC_BUILD_VERSION.
## 2027-01-02 — Updated `frontend-and-types.md`
- Sprint 1611: virtual ucontext.h per-target layouts, configured-first

## 2027-01-02 — Updated `frontend-and-types.md`
- Sprint 1610: virtual sys/stat.h statx record/declaration, coverage layout checks

## 2027-01-02 — Updated `frontend-and-types.md`
- Sprint 1609: virtual float.h values from predefines, DEC public names, coverage value checks
## 2027-01-02 — Updated `own-linker.md`
- Sprint 1612: Mach-O __DATA_CONST segment for __got/mod_init/mod_term with SG_READ_ONLY and per-segment bind/rebase indices.

## 2027-01-02 — Updated `isa-backends.md`
- Sprint 1612: Darwin arm64 variadic stack model (pointer va_list, no register save area); Linux AAPCS64 unchanged.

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
