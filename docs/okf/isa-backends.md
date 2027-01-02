---
type: Architecture
title: Multi-ISA Backends (x86-64, AArch64, RISC-V) & Linker/JIT
description: Backend vtable interface (ZeroCCISABackend), JIT machine code emission, AOT assembly generation, parallel argument moves, and symbol relocation resolution.
resource: backend/isa-backends
tags: [backend, x86_64, aarch64, riscv, jit, aot, elf, relocations]
timestamp: 2027-01-02T12:13:59Z
generated: antigravity-agent
verified: engineering-lead
status: active
---

# Multi-ISA Backends (x86-64, AArch64, RISC-V) & Linker/JIT

ZeroCC abstracts target code generation behind `ZeroCCISABackend`
(`src/zero_cc/isa/isa_backend.h`; registry `backend_registry.c`), four
architecture families / five targets. Every emitter exists as a raw
machine-code (MC/JIT/`-c`) twin and a GNU text-asm (`-S`) twin; a fix to
one checks the other (Joint 13 decision-parity inventory: `docs/joint-13-emitter-parity-inventory.md`; Joint 7 nested-context inventory: `docs/joint-7-nested-context-inventory.md`). ABI detail: [abi-sysv-x86_64](./abi-sysv-x86_64.md);
IR/regalloc contract the backends consume:
[ir-and-regalloc](./ir-and-regalloc.md).

| Target | Raw MC | Text asm | Split-out files |
| --- | --- | --- | --- |
| x86-64 | `isa/x86/x86_64.c` | `x86_64_asm.c` | raw: `x86_64_avx512.c`, `x86_64_vec.c` (128/256-bit packed ALU), `x86_64_vec128.c` (128-bit helpers), `x86_64_fp.c`, `x86_64_alu.c`, `x86_64_ctl.c`, `x86_64_int128_atomic.c`; text: `x86_64_asm_avx512.c`, `x86_64_asm_vec.c`, `x86_64_asm_int128.c`, `x86_64_asm_call.c`; 42 text twins colocated with MC emitters (438) |
| AArch64 | `isa/aarch64/aarch64.c` | `aarch64_asm.c` | `aarch64_vec.c`/`aarch64_asm_vec.c` (NEON/SVE/vec128), `aarch64_tramp.c`, `aarch64_i128.c`, `aarch64_syscall_trap.c`, `aarch64_fp.c`, `aarch64_asm_call.c` |
| AArch32 (ARMv7-A; Thumb-2) | `isa/aarch32/aarch32.c` | `aarch32_asm.c` (included into `aarch32.c`) | `aarch32_fp64.c` (VFP scalar + 64-bit pairs), `aarch32_syscall_trap.c` (syscall/trap/overflow/ASan/stack/trampoline); `-mthumb` Thumb-2 encoding, IT blocks, interworking `blx` (185, 275). Hard float only; no Cortex-M profile yet ([target-model](./target-model.md)) |
| RISC-V RV64GC | `isa/riscv/riscv64.c` | `riscv_asm.c` | shared encoders `riscv_common.h`; `riscv64_vec.c`, `riscv_asm_vec.c`, `riscv64_tramp.c`, `riscv64_fp.c`, `riscv64_syscall_trap.c`, `riscv_asm_i64.c`, `riscv_asm_trap.c` |
| RISC-V RV32GC | `riscv32.c` | shared `riscv_asm*.c` | i64 GPR64 pairs (170). `ilp32d` only; no soft-float code generation ([target-model](./target-model.md)) |

File splits (348–380) were pure moves: 308-file output byte-identical at
-O0/-O2/-O3 and under ASan/UBSan where checked; only linkage of shared
emitters changed (non-static, declared in the per-ISA `*_internal.h`).

Sprint 1466: `zc_rv32_nested_forwards` accepts vector parameters, so the RV32 nested stub aligns a stacked 8-byte vector as callers do. AArch64 `va_start` treats a by-reference capture as one GP pointer even when the captured object is an HFA. Covered by `test/isa_qemu/233_*` and `243_nested_variadic_captured_hfa.c`.

Sprint 1468: `zc_abi_sysv_unaligned_record` covers records of 8 bytes or less too, and `zc_sysv_save_param` reads a one-word MEMORY record from the caller stack. The ABI matrix types `PackI`, `PackS`, `PackF` and `Pack7` cover it.

Sprint 1470: `va_arg` of a vector under 8 bytes reads the word, so `zc_va_arg_small_vector` gives it a frame slot and returns the slot's address, which is what vector values are. RV64's `va_arg` already returns an address and is left alone. Win64 nested functions with these types stay in the ratchet.

Sprint 1471: every integer `_Complex` parameter on a 32-bit target uses 4-byte words, including `_Complex char` and `_Complex short`. They were read at an 8-byte stack stride. Matrix types `cchar` and `cshort` cover them.

Sprint 1472: the ABI leaf view reports `_Float16` and `__bf16` record members as FP leaves, so SysV x86-64 gives such eightbytes SSE class. Matrix types `H2`, `H3`, `FH`, `DH` and `LH` cover it. Open: the same shapes on AArch64, RISC-V and Win64 are in the ratchet, and AArch32 crashes on them.

Sprint 1473: AArch64 half HFAs use the FP stream for fixed arguments and results (`zc_a64_hfa_classify`); a 2-byte result lane moves through a frame word (`zc_a64_half_lane`). Matrix types `H2` and `H3` are clean on AArch64. The 1472 note about AArch64 is closed for these shapes.

Sprint 1477: `zc_rv64_fp_record` counts `_Float16`/`__bf16` members as FP leaves. A half in an FP register is NaN-boxed (`zc_rv_box_half` sets bits 31:16, `flw` boxes the rest) because GCC callees move it with `fmv.s`. An unnamed half, or one past the FP registers, uses the integer convention in caller and callee. Open: `f16` through a nested function or a callback result (`cbret`, `nest`) is in the ratchet.

Sprint 1478: half and bf16 returns are excluded from sibling tail calls, because the conversion after the call overwrote the FP return register. Nested functions use the FP ABI for halves in caller, prologue and return, as their pointer callers already did. `zc_load_half_result` NaN-boxes the result on RISC-V. Open: `nest-D7` in the ratchet.

Sprint 1492: on AArch32 a two-half record argument arrives as its packed word unless the expression yields an address; the VFP copy stores the word before splitting it into S lanes. Only `A32_VFP_OBJECT` shapes re-pack from memory on the stack path; a scalar half is a value.

Sprint 1493: the trampoline planners classify a scalar half as an FP argument (`zero_cc_tramp_unit_is_fp`, `zc_tramp_rv32_scalar_place`); past fa7 a RISC-V half stays in the integer convention, which the nested callee reads. This clears `nest-D7` for `f16`.

Sprint 1652: a call through a `()` declaration names no parameter types, so a call that passes a record is described by its promoted argument types (`zc_a32_unproto_params`) and then placed like a prototyped call.

Sprint 1494: `zc_a32_homogeneous_leaves` is the one AAPCS32 homogeneous-aggregate count (struct members add, union members take the widest, record arrays multiply, packing ignored). Half results stay out of VFP return (GCC returns only one lane). A packed homogeneous result is copied to an aligned slot before VLDR. Power-of-two vectors below 16 bytes align to their size.\n\nSprint 1495: a 16-byte integer complex has 8-byte alignment (no even register pair in va_arg) and is never split between the last argument register and the stack on SysV x86-64 or AAPCS64 (`zc_cx_int_pair_spills`). ILP32 record alignment for variadic pairs follows the members, not an `aligned` attribute on the record type.

Sprint 1496: `_Complex _Float16` is one XMM eightbyte on SysV x86-64, an h0/h1 HFA on AArch64, two NaN-boxed FP registers (or one packed word) on RISC-V, and a core word on AArch32 (`cx_half_abi.h`). AArch64 nested functions take it as one word, which the trampoline rebuilds from h registers.

Sprint 1497: a vector over 16 bytes is MEMORY on SysV x86-64 (stubs pad it to a 32-byte stack slot, `zc_tramp_memory_words`), a hidden pointer on AArch64 (`va_arg` too) and RISC-V, and a by-value composite on AArch32 (`zc_a32_composite_competitor`).

Sprint 1499: Win64 returns a vector over 16 bytes by hidden pointer (`zero_cc_abi_type_uses_sret_fn`), and `ms_abi` stack parameters count as `incoming_stack_args`, which turns off the `_Alignas` frame realign.

Sprint 1502: vector alignment is capped like GCC, 8 on AArch32 and 16 on AArch64/RISC-V (`type_set_target_vector_align`); x86-64 aligns to the size.

Sprint 1503: AArch32 half parameters are unpacked by a deferred copy (`ZC_FPSTACK_HALF`) after every argument register is saved.

Sprint 1504: built-in header records follow musl layouts (fixtures `259_musl_*`). Host glibc headers that define `struct sigevent` are honoured through `__sigevent_t_defined`; `struct statx` is omitted because the kernel's `linux/stat.h` would redefine it.

Sprint 1511: musl constants live in `virtual_headers_constants.h` (generated from musl 1.2.6 preprocessor expansions, per target) and are appended after each built-in header body. Fixtures `261_musl_*` compare every value with musl GCC.

Sprint 1508: `make all` builds every `test/**` fixture with the host compiler against `include/`, so `include/stdatomic.h` and `include/threads.h` must mirror the built-in headers.

Sprint 1507: built-in prototypes follow musl (fixture `260_musl_prototypes`), and `threads.h` declares no `pthread_*` names.

Sprint 1518: the AArch32 system-linker link (not `-shared`) is static musl via `driver_arm_musl.h` (`ZC_AARCH32_MUSL`, bundled sysroot, vendor prefix); there is no glibc fallback. ARM/Thumb `MOVW`/`MOVT` address pairs must not carry a section addend: `jit/elf_writer.c` retargets them to a local label with addend 0, or the `MOVT` half loses the carry past 64 KB.

## Cross-target rules (intro-level)

- x86-64 `__builtin_ia32_pause()` (783): operand-free asm path, compiler
  memory clobber, no hardware fence; both twins emit `pause`.
- Thumb branch fixups (546): decode both little-endian halfwords from
  unsigned bytes before patching displacement (no shifting of negative
  promoted bytes; condition bits intact).
- AArch64 GNU vectors, fixed signatures: 16-byte vectors take one whole
  SIMD register each (`q0`–`q7`), 16-byte-aligned stack slots after
  exhaustion, return in `q0` (866); 8-byte vectors take `d` registers,
  one 8-aligned stack slot once the FP window is full, later GP placement
  and 16-byte alignment unchanged, raw bits preserved, text narrowing
  saves/restores its callee-saved vector scratch so a GCC caller's `d15`
  survives (888). Sprint 1009 shares one typed short-vector classifier
  for the existing D and Q queries. Variadic classification and the
  separate argument fallback are unchanged.
  Fixtures: `test/abi_interop/aarch64_vec128/`, `aarch64_vec64/`.
- AArch64 `va_list` (1202): the native 32-byte AAPCS64 cursor stores
  stack, GP and FP/SIMD top pointers and two signed 32-bit offsets. Raw
  and text spills share ascending 8-byte GP and 16-byte vector banks.
  Scalar, pair and HFA reads share cursor advancement. Unnamed `__int128`
  uses an even GP register or a 16-byte-aligned stack slot. An unnamed
  two-word plain record cannot straddle the last GP and the stack.
  `test/abi_interop/aarch64_va_list/check.sh` covers both directions of
  GCC forwarding and independent cursor copies at O0-O3. Other targets'
  list layouts and the AArch64 variadic short-vector extension are unchanged.
- Darwin arm64 variadic ABI (1612): Apple passes every variadic
  argument in 8-byte stack slots after the named stack arguments;
  `va_list` is a plain pointer cursor and there is no register save
  area. Caller lowering exhausts both register streams at the
  variadic boundary so the existing spill machinery assigns stack
  slots in argument order; the prologue records the named
  stack-slot count for `va_start`; `va_arg` reads stack-object
  spans with 16-byte alignment for over-aligned types and an
  indirect pointer for >16-byte aggregates. Named arguments keep
  AAPCS64 placement, nested variadic functions keep the internal
  chain ABI, and Linux AArch64 keeps the 32-byte cursor above.
  Evidence: asm layout vs clang arm64-darwin reference shapes in
  `make test-macho`; native arm64 execution is still Stage 5
  (`docs/darwin.md`). Darwin arm64 `long double` remains the
  binary128 model, not Apple's `double`.
- AArch32 fixed 16-byte vector results keep their distinct AAPCS-VFP
  d0/d1 row in the shared typed classifier (1010). Fixed indirect calls
  still use those lanes; true variadic results keep the base PCS r0-r3
  convention from Sprint 1025.
  Fixture: `test/abi_interop/a32_fixed_vec128_ret/`.
- The strict ISA QEMU runner (1017) keeps both ILP32 `__int128` fixtures
  eligible. If the static-musl GCC reference lacks the type, only those
  fixtures use checked stdout and require exit 0; results identify that
  oracle explicitly. The reference linker adds libatomic only for the
  RV32 wide-atomic fixture. Unexpected reference errors still fail the
  strict gate.
- Sprint 1028: the generated RV32 musl wrapper routes `-E` directly to
  GCC for macro probes. RV32 setup verifies the pinned GCC 13.3.0 source
  and builds only its static libatomic against RV32 musl headers and
  the same float ABI (ilp32d since Sprint 1543). The wrapper checks the archive
  for ELF32 RISC-V double-float members and links it after the objects only when
  `-latomic` is requested. The compiler versions and strict QEMU policy
  are unchanged.
- AArch64 FP/SIMD preservation (1011): AAPCS64 preserves the low 64 bits
  of v8–v15. Regular functions do not have FP save slots, so both the
  scalar and vector allocator pools exclude those registers. Raw and
  text emitters use caller-saved v28/v29 for FP scratch and v30 for
  narrowing and multiply-high; v16 stays reserved for existing helpers.
  Named split-TU regression: `test/isa_qemu/aarch64_callee_saved_fp_scratch.c`.
- Scalar FP builtins read bit patterns, not scaled values:
  `__builtin_isnormal` inspects the exponent (high 32-bit word works on
  ILP32/LP64; widened `float` keeps the binary32 threshold; quad keeps
  its object path) (871); `__builtin_fpclassify` mirrors GCC argument
  order (NaN, infinite, normal, subnormal, zero), single evaluation,
  smaller formats keep their normal threshold, quad reads both words
  without rounding through binary64 (875); `__builtin_signbit[ f]` reads
  the sign from the high word on ILP32 and scalar `copysign` replaces
  only that sign bit (872); RISC-V `FCVT.D.S` canonicalizes NaN sign, so
  widening saves/restores the binary32 sign (payload still canonical)
  on RV32/RV64 both twins (877); explicit double `__builtin_fmin` with
  two literal zeros folds before libm alias resolution (negative zero if
  either arg negative; integer zero is positive zero; nonliteral and
  ordinary `fmin` keep the linked provider) (894).
- Raw AArch64 call staging (676): allocate the padded outgoing area
  before any stack-argument access; 8-byte ABI slots at fixed offsets,
  padding above; snapshot integer register inputs in a separate
  rounded-up block below, load argument registers, remove scratch before
  the call; SP stays 16-byte aligned throughout. Raw AArch64 only.
- Text call-emitter stack slots (375): AArch32/AArch64/RISC-V
  `stack_pos_list[]` is zero-initialized so alignment-skipped padding
  slots deterministically store argument 0 (never read by callee);
  `-S` output no longer depends on stack contents. x86-64 tracks
  assigned slots (`stack_pos_set`) and was unchanged.

## ILP32 placement matrix gate (995)

`tools/verify/ilp32_matrix.py` (`make test-ilp32-matrix`): split-TU GCC
differential zg/gz/zz/gg, AArch32 + RISC-V32, O0-O3, raw + text, over
scalar/pair-boundary/FP/HFA/vector/struct-sret/union/complex/variadic/
indirect/stack-overflow rows (`test/abi_interop/ilp32_matrix*.c`).
Sprint 1022 cleared the Sprint 995 known-wrong ratchet (mix/pair/
pairret had already turned correct upstream): every field must now
match in every direction. The fixes: AAPCS-VFP fixed vec8 returns in
d0 (variadic/RV32 vec8 in the core pair, both words); AArch32 align-8
composites start on an even core register (r2/r3 after an sret r0)
or even stack word on both caller and callee; RISC-V32 ilp32d
two-FP-leaf structs (`struct{float,float}`, `struct{double,double}`)
pass and return in fa0/fa1, beating the >2*XLEN by-reference rule,
with the integer/by-ref fallback when fewer than two fa registers
remain. Mixed-leaf and single-leaf FP structs on RV32 keep the
integer convention (named residual, closed by 1425). __int128 rows stay
expected-value oracles (167/168); GCC rejects __int128 on ILP32.

Sprint 996 extraction (narrowed scope): AArch32 composite word
placement now goes through `abi32_a32_place_words`/`abi32_a32_even_word`
in `abi32.h`, consumed by caller marshalling and callee parameter save
in `a32_vfp_groups.h`; matrix identical before/after (56 passed, same
known-wrong ratchet). Shared-consumer rewiring (call.c/varargs.c/
complex_abi.c/ret_regs.h) remains deferred until after Joint 2.

Sprint 997 extraction (narrowed scope): RISC-V32 placement rule rows
live in `abi32.h` (`abi32_rv32_take_pair`: named 64-bit pairs pack
with no even rule and may split a7/stack; variadic pairs even-pair,
never split; `ABI32_RV32_CORE_REGS`/`FP_REGS` consumed by the
riscv32.c descriptor). Matrix identical before/after. Shared-consumer
rewiring deferred until after Joint 2.

Sprint 1024: `abi32_ret` is the single ILP32 return-placement
descriptor (void/int/FP/complex/HFA/words/vector, variadic input for
the AAPCS32 base PCS, FP lane count/bytes/packed output). Return
consumers in `ret_regs.h` and `complex_abi.c` ask it instead of
re-deriving per ISA; behavior-preserving, matrix identical.

Sprint 1030 keeps the caller and `va_arg` in sync for 5–8 byte AArch32
composites aligned to 8 bytes: consume an even core pair or an aligned
stack slot and return the object's address. Ordinary two-word aggregates
keep the word-stream read. RV32 anonymous 8-byte vectors emit both words
once through the aligned pair path, without a second fixed-vector tail.
The existing strict QEMU fixtures 31 and 71 distinguish both regressions.

Sprint 1031 makes the ordinary AArch32 variadic scalar pair recipe
row-driven. `ABI32_INT64` and `ABI32_FP64` share a two-word core pair
starting on an even register, or an 8-byte-aligned stack pair without
splitting. Caller lowering and named parameter save evaluate that rule;
`va_start` counts named pairs and `va_arg` uses the same width and
alignment on its register-save and overflow cursors. Fixed VFP, aggregate
and vector placement, RV32, and emitter register moves are unchanged.

## AArch32 ABI rules

Sprint 1635: per-signature PCS selection. `pcs("aapcs")` /
`pcs("aapcs-vfp")` (also `__pcs__`) is carried on the function type
(`fn_a32_pcs` / `ZeroCCFunction.a32_pcs`, 0=default, 1=base, 2=VFP)
through declarations, definitions, typedefs and function-pointer
types; call lowering installs the callee PCS as
`c->lowering.a32_pcs` while marshalling, so `zc_a32_base_pcs` answers
per signature for caller, callee saves and returns in both emitters
(no emitter change: IR placement carries the decision). Variadic is
always base; a variadic pcs-vfp definition or call errors like GCC.
Base-PCS complex/vector placement uses core/stack words (vec128
results in r0-r3, not sret). Explicit-PCS functions are excluded from
the small inline candidate shape and sibling/tail calls. Split-TU
regression `test/abi_interop/aarch32/pcs_mixed/`. Softfp floating use
stays refused (1588); pcs selection inside a softfp TU is not claimed.

Scalar float casts and signaling-NaN fixups allocate scratch beyond the
callee-save area (1021). A GCC caller with live r4–r6 checks both emitters,
including O0 functions whose arguments stay in registers.

A signaling NaN keeps its bits through `float`, `_Float16` and `__bf16`
objects on every ISA (1650): the fixups rebuild it from the source bits,
because RISC-V conversions return the canonical NaN (the old fixup made that
infinity) and a 32-bit temp holds only half a double. Passing or returning a
`float` still quiets the NaN; GCC keeps it.

- 64-bit integer placement goes through `abi32_a32_take_i64_pair`:
  even core pair or aligned stack pair, never split — fixed parameter
  saves and trampoline word planner (923), fixed scalar captures with a
  named 64-bit integer in both emitters (903), and outgoing fixed scalar
  signed/unsigned 64-bit arguments (952; call lowering still emits a
  dummy for a skipped core register and records each stack word
  explicitly). Return lowering, variadic calls, FP, aggregates, RV32
  keep their existing rules. ILP32 CI split-TU GCC fixture covers a hole
  after an odd stack word.
- Fixed AArch32 group trampolines use `abi32_a32_place_words` for
  non-HFA composites (1038), as caller marshalling and callee saves do.
  The same word placement handles public entry and capture-prepended
  target slots; the trampoline still maps and moves the values. The GCC
  split-TU callback checks a core/stack split and an odd stack-word hole.
- Fixed VFP groups (592): caller and callee share classification —
  float/double complex, 8/16-byte vectors, naturally aligned flat
  float/double homogeneous structs reserve whole aligned groups in
  s0–s15; first group that cannot fit closes the register window and
  goes to the caller stack in argument order. The 16-entry FP metadata
  records only occupied register units, with explicit S/D lane tags for
  groups, consumed by both emitters. A shared outgoing call-slot planner
  decodes those tags and uses the ABI32 scalar backfill/spill rules without
  reading emitter state. The raw and text emitters still move registers and
  load from spills in their respective forms. Integer complex stays core/stack;
  half, extended/decimal, other aggregates, variadic and nested
  signatures are outside this path. Named scalar VFP placement streams
  without the old 64-argument prescan cutoff; only s0–s15 hold register
  arguments (590). One-word homogeneous float arguments are materialized
  from their existing form (locals/literals/call results may carry the
  raw word; globals/indexed/member lvalues may carry an address — test
  expression form before loading) (596); multiword homogeneous local
  structs are taken from storage before marshalling, comma prefixes run
  once (678).
- Variadic calls use the AAPCS base PCS, not VFP lanes: named
  float/double parameters consume core words (float one word, double an
  even pair or aligned stack pair); callee saves and `va_start` count
  the same words (611). Variadic results: float in `r0`, double in
  `r0:r1`, caller reconstructs from core words, direct and indirect
  (612). A true variadic 16-byte containerized vector returns in `r0`
  through `r3`, including calls through typed variadic pointers (1025).
  Fixed prototypes keep `d0`/`d1`; same-size non-HFA aggregates still
  use a hidden return pointer. `_Float16`/`__bf16` variadic: one core/stack word per argument
  including named parameters, result in `r0`, `va_arg` reads the low
  half; fixed prototypes keep the S-lane VFP variant (600).
- Half arithmetic keeps the double value model; private conversion
  helpers take a core word of raw binary16 bits (never integer bits as
  an FP temporary), preserving direct binary64 rounding and
  signaling-bit handling; a fixed signature reserves one S lane per
  `_Float16` with grouped stack spill after VFP fills (598). Scalar
  `_Float16` initializers/simple assignments reuse the exact binary16
  bits paired with the same-format value temp, avoiding reconversion of
  signaling NaNs (`0x7d00` → `0x7d01`) (618).
- r9 is in the initial used-callee-saved mask with r8/r10, so emitters
  allocating it as scratch save/restore it (602).
- Both emitters emit direct `cmp #0x80000000` for `INT32_MIN`;
  `cmn #0x80000000` differs in the overflow flag for signed branches
  (651). ARM-state raw `.rodata` MOVW/MOVT pairs resolve against exact
  local symbols with zero embedded and explicit addends (carry across a
  64 KiB boundary preserved; own linker no longer mistakes an odd data
  symbol for a Thumb function) (589). ARM-mode GNU-text definitions emit
  `.type <symbol>, %function` for ARM/Thumb interworking under GNU ld;
  Thumb definitions keep `.thumb_func`; raw output unchanged (926).

- Own-linker `_start` stubs forward the process arguments (Sprint 978):
  every ISA stub (x86-64, AArch64, AArch32, RISC-V 64/32) loads `argc`
  from the initial stack and passes the initial stack pointer as the
  second argument; `zeroc_main_wrapper` derives `argv`/`envp`, sets
  `environ`, and calls `main(argc, argv, envp)`. Before this, `main`
  received garbage (or 0 on riscv32) for `argc` and no valid
  `argv`/`envp` under `--zerocc-link`. Regression
  `test/isa_qemu/161_main_argc_argv_envp.c`; see
  [own-linker.md](./own-linker.md).

## RISC-V ABI rules

RISC-V scalar FP compare consumers emit the requested predicate directly in
raw and GNU text output. Unordered comparisons are unequal, not equal:
`!=` inverts `feq.d`; ordered predicates use `flt.d` or `fle.d`. Both
emitters use the recorded operand registers when materializing a result
or branch, rather than keeping a scratch ordering value across the IR.

- RV64 LP64D: named `float` register arguments reload with `flw` in
  both emitters for NaN-boxed singles (586). Named float/double
  arguments beyond `fa0`–`fa7` go to the next free `a` register, then
  one 8-byte stack slot; mirrored in parameter saves and `va_start`;
  anonymous arguments keep the integer path (587).
- RV64 native `va_list` (1203): `s0` anchors the saved `s0`/`ra`
  pair below the integer argument save area, whose last slot abuts
  entry `sp`. The cursor starts at the first unused `a` slot or after
  the named stack slots, using the parameter-placement counters. Raw
  and text emission share the frame geometry. Unnamed aligned pairs
  skip odd GP and stack slots; unaligned records can straddle the
  boundary. `va_copy` copies one pointer. Nested unnamed complex uses
  nested unnamed complex uses the GP stream; named placement and RV32 are
  unchanged. The existing scalar long-double double-model residual is
  separate.
- AArch64 & RV64 nested-function trampolines (1452): `_Complex float`
  overflowing the FP register bank unpacks from a packed 64-bit slot
  (RV64 GPR/stack, AArch64 stack) via 32-bit `flw`/`ldr s`; RV64
  `_Complex long double` uses 1 GPR/stack hidden pointer and preserves
  `a0` (`sret`); AArch64 `_Complex long double` uses `ZC_HFA_NAMED_COMPLEX`
  with 16B-aligned stack overflow and `x11` as the `off > 256` address
  scratch in `aarch64_tramp.c`.
- AArch32 `cint` & `v2sf`/`v2si` variadic ABI (1453): `_Complex int` (>4B)
  uses `sret` on AAPCS32 (`zero_cc_abi_type_uses_sret_fn`, `a32_cx_sret`),
  enforces AAPCS32 C.5 no-`r3`/stack-split across caller/callee/trampoline,
  and excludes complex integers from `i64` even-register pairing; 8-byte
  vectors (`v2sf`/`v2si`) in variadic calls use `zc_a32_variadic_record`
  and `zc_a32_dword_aligned` for 8-byte stack alignment.
- AArch32 HVA vector-struct ABI (1455): `zc_a32_hva_return_type` returns
  homogeneous 8/16-byte vector structs (`Vec`, `Vec2f`, `Vec2i`, `Vec2x2`)
  in `d0`–`d3`; `zc_a32_vfp_shape` aligns HVA VFP lanes by `one / 4`;
  `zc_a32_dword_aligned` and `zc_a32_unnamed_unit8_rule` keep 8-byte vector
  structs dword-aligned on variadic/base-PCS boundaries.
- AArch32 unaligned VFP load/store bounce (1456): `aarch32_emit_fp_bounce`
  and `aarch32_emit_fp_bounce_asm` bounce unaligned VFP loads/stores
  (`OP_VLOADSD`/`OP_VSTORESD`/`OP_VLOADSS`/`OP_VSTORESS` and non-4B-aligned
  frame offsets) through a stack slot using `lr` + saved `r0`, clearing
  packed-struct `SIGBUS` across both raw and text paths.
- AArch64 & RV64 scalar `long double` (1457): `zero_cc_declarator_stack.h`
  preserves `is_long_double` from `typedef long double` on all binary128
  targets; `zc_tramp_is_quad_scalar` routes RV64 scalar `long double`
  through 2 GPR/stack units and AArch64 spilled `long double` through
  16B-aligned stack slots; `zc_try_lower_tail_call` refuses sibling TCO
  on `zc_zt_is_quad` returns.
- RV32 trampoline & quad ABI (1458): `zc_tramp_plan32_push` initializes
  `f32 = false`; `zero_cc_tramp_unit_is_fp_isa` and
  `zero_cc_tramp_unit_slots_isa` route RV32 scalar `long double` and
  `_Complex long double` as 1-word hidden pointers, clearing RV32
  `ldouble`, `cint`, and `cldouble`.
- RV32 8-byte aligned aggregates & vectors (1459): `zc_rv32_align8_composite_pad`
  and `core.c`/`varargs.c` align 8-byte dword-aligned aggregates and
  vectors on the stack when named and in both GP/stack when unnamed
  variadic, clearing `D1`, `UnionD`, `Vec2f`, `Vec2i`, `v2sf`, `v2si`.
- RV32: objects marked ilp32d for GCC interop (583, only with 584);
  named float register arguments NaN-boxed, named float/double overflow
  marshalled through integer registers and stack, mirrored in callee
  and `va_start` accounting (584). The single-word overflow decision is
  shared by those three consumers and fixed trampoline placement (1042);
  they retain their own FP cursor and raw single-precision bit moves.
  By-value structs/unions over one word
  bypass frameless single-GPR parameter promotion; frame path reads both
  words of a 5–8 byte aggregate, return delivers a0/a1 (604); direct
  by-value compound literals of 5–8 bytes take the second word from the
  initialized literal object (607). Capturing adapters: a named
  `long long` consumes successive entry words — second word saved `a2`
  after a preceding `int`, or incoming stack word 0 when the first word
  starts at `a7` (902). The named scalar pair decision also aligns fully
  stacked pairs (1039). Caller marshalling, callee saves, named `va_start`
  accounting, and fixed trampoline entry/target placement use that rule;
  unnamed arguments and aggregates keep their own rules. When `fa0`–`fa7`
  fill, fixed RV32 double callers and callees use this same pair decision
  (1040). The named prefix of variadic signatures uses that decision too
  (1044), as `va_start` already did. Spill and save order are unchanged.
  For unnamed `long long`
  and `double`, caller placement and `va_arg` use one even/no-split recipe
  with aligned stack overflow that closes the core stream (1041). Dummy
  register moves and runtime cursor emission stay in their consumers.
  Nested-function adapters share the first
  incoming FP save offset calculation; on RV32 it follows all eight
  integer save slots, 8-byte aligned (718). Text call emitter loads
  kind-0 fpslot helper arguments (scalar `_Float16`/`__bf16` and complex
  helpers) from the frame slot in `OP_CALL_FPSLOT`, matching raw (760).

## Lazy backend initialization & vtable

The ISA→vtable registry lives in `backend_registry.c` (114: extracted
from `x86_64.c`). Backend structs (`x86_64_backend`, `aarch64_backend`,
`riscv64_backend`, `riscv32_backend`, plus AArch32) are non-`const`,
lazily wired with asm-emitter callbacks by `zero_cc_init_backends_once()`
inside `zero_cc_get_backend()` / `zero_cc_get_native_backend()`.

- **Capability sub-vtables**: the 731 function-pointer fields of
  `ZeroCCISABackend` are grouped into seven embedded sub-vtables —
  `core` (prologue/ABI/scalar, inline asm, control flow), `simd128`,
  `simd256`, `avx512`, `sve`, `rvv`, `int128` (`__int128` + rv32 i64
  pairs). Access `BE(c)-><group>.<field>`; a missing capability is a
  zero-initialized group (all NULL). New features go in the matching
  group, never a loose field. Wiring inventory: generated matrix at the
  end of this page (`tools/verify/backend_matrix.py --check`).
- **RV32 copy-initialization** (114): RV32 reuses RV64 MC emitters
  (branching on `c->isa`, e.g. `lw`/`sw` vs `ld`/`sd`); only the 4-byte
  frame sequence is RV32-specific. `riscv32_init_backend()` runs first
  in `zero_cc_init_backends_once()`, copies `riscv64_backend`, overrides
  `isa`/`conv`/frame functions, zeroes the RV64-only GPR128 scratch pool
  and `emit_mul128_*`. Sole cross-TU call: `riscv64_emit_mov_imm`.
- **Signature conformance** (41): every callback must match its slot
  signature exactly — a mismatch only warns
  (`-Wincompatible-pointer-types`) but reads garbage for extra
  parameters. Historical bites: RISC-V `emit_load/store_32/16/byte`
  trailing `offset` the slot never supplied; `emit_lea_rip` taking
  `const char*` where the slot passes `size_t rodata_offset`. Clean
  build surfaces drift as warnings.
- **Raw object emission default** (41): all targets default to direct
  raw binary objects via `elf_writer` (`src/zero_cc/jit/elf_writer.c`)
  for `-c` (ELF64; ELF32 for riscv32/aarch32) and `-o` (object, then
  system cross-linker `-static`). `ZC_TEXT_AOT=1` routes through text
  asm + system cross-assembler instead.
- x86-64 integrated AT&T assembler accepts equal-width register forms of
  `cmova`, `cmove`, `cmovne`, `cmovg`, `cmovl`, `cmovle`, and `bsf` at
  16/32/64 bits, with explicit `w`/`l`/`q` or inferred width (793, 1058).

### Computed goto & label addresses (84)

- `emit_jmp_reg(c, reg)`: x86-64 `jmp *%reg` (`0xFF /4`, REX.W if
  reg ≥ 8); AArch64 `br xN`; RISC-V `jalr zero, 0(reg)`.
- `emit_lea_label(c, dst)` returns the displacement-field offset to
  patch: x86-64 `leaq disp32(%rip), %dst`, `rel32 = target - (pos+4)`;
  AArch64 `adr xN`, `imm21 = target - pos`; RISC-V `auipc`+`addi`
  hi20/lo12 sign-adjusted pair.

### Inline `OP_SETJMP` / `OP_LONGJMP`

Both twins (`lowering/mc/mc.c`, `asm_emitter.c`) emit inline sequences
on all five targets, resume label via `emit_lea_label` + `patch_jmp`.
Buffer layout: FP (`%rbp`/`x29`/`s0`) at `0`, resume PC at `word_size`,
SP at `2*word_size` (word = 8, or 4 on 32-bit). SETJMP computes the PC
into scratch1 (`%r10`/`x16`/`t1`), copies SP (AArch64 `add Rd, sp, #0`
— reg 31 in `orr` is `xzr`), zeroes VREG_0 (`%rax`/`x0`/`a0`) on the
initial path. LONGJMP copies buf→scratch1 and val→VREG_0 avoiding
overlap when buf is in VREG_0, reloads FP/SP/PC (PC into scratch2
`%r11`/`x17`/`t2`), jumps via `emit_jmp_reg`.

Raw-emitter gate: [five-ISA snapshot](./build-and-verification.md#cross-isa-raw-binary-emitter-differential-test-make-test-isa-qemu)
(`make test-isa-qemu`); AArch64 strict-alignment system-mode checks are
separate. (The 2026-12-03 re-audit numbers — isa128 168/168,
isa-qemu 70/80 with pre-existing mismatches — are superseded: 356
closed the last isa-qemu mismatches at 90/90 and the battery has grown
since; do not quote 70/80 as current.)

## `sret` and aggregate argument/return conventions

AArch64 (1289): a 9-16 byte record or `__int128` with only x7 left goes wholly on the stack,
for named and variadic arguments; caller, callee entry, `va_start` and the
nested stub agree. HFAs stay in the FP bank. RV64 and RV32 may split across a7
and the stack.
AAPCS64 C.10 (1290, `ir/lowering/a64_pair.h`): `__int128` and records with a
16-byte-aligned member start at an even register or an aligned stack slot; an
aligned attribute on the record type does not count.
RV64 stack alignment (1421): a 16-byte value with 16-byte alignment passed
wholly on the stack starts an even slot (caller, callee entry and both nested
stub emitters); variadic vector pairs align like aligned records.
ILP32D FP records (1425): RV32 shares the LP64D record classifier with XLEN 4,
so one or two FP fields, or one FP and one integer field, pass and return in FP
registers, named variadic arguments included. A nested function takes them the
same way when its stub can forward every parameter, and returns them in FP
registers so calls through pointers agree. Open: RV64 nested functions still
return such records in integer registers when called through a pointer.
Callees that are general expressions (1426): `p->f()`, `tab[i]()` and `get()()`
derive the result type from TypeInfo, so lowering restores the record's member
list before the AArch32 and RISC-V return classifiers read it.
AArch32 nested stubs (1427): signatures with record parameters use the word
planner; the unit list staged stack words through d7 and lost the last FP
argument. Align-8 records take an even core pair there.
Small records (1431): a struct or union of up to 8 bytes with no VFP shape is
an ordinary core-word argument inside a VFP group signature. It used to reject the
group, so larger records went by reference. Fixture:
`test/abi_interop/aarch32/small_record_mix/run.sh` (not wired into CI).
Label addresses (1428): AArch32 `&&label` and `setjmp` resume addresses use
MOVW/MOVT plus ADD from PC (any distance). AArch64 keeps ADR and errors past
1 MiB. Constant-argument cloning skips functions whose static data holds
`&&label`, since the table points into one body.
AAPCS32 short-vector aggregates (1424): one to four 8- or 16-byte vectors of one
size are VFP objects (arguments); binary64 `long double` members no longer force
records over 8 bytes by reference. Open: vector-aggregate returns and variadic
rows.
AAPCS32 homogeneous aggregates (1423): float/double array members, `_Complex`
members and binary64 `long double` members count as leaves (the RV32 two-leaf
rule shares the walk). Open: unions, over-aligned records and records over 8
bytes outside the VFP group path.
AAPCS32 C.5 (1422): a record splits between r0-r3 and the stack only while no
argument is on the stack; a VFP overflow closes the split. Open: nested
functions through pointers with VFP overflow plus a record, and records over
8 bytes, which still pass by reference.
RV64 LP64D records (1292, `ir/lowering/rv64_fp_record.h`): one or two FP leaves,
or one FP and one integer leaf, use FA (and one A) register for named arguments
and returns when both banks have room, else the integer convention. Unions and
pointer members are excluded. Nested stubs rebuild such a record
(`isa/riscv/rv64_tramp_record.h`) and pass it on as integer words. Open: x86-64,
AArch32 and RV32 nested stubs still fail some FP-record shapes.

Callee-saved FP registers (1297): prologues save none of them on RISC-V, so
fs0-fs11 are reserved from allocation; AArch32 reserves d8-d13 and saves the
d14/d15 scratches at the frame top, which makes every AArch32 function framed.
`tools/verify/callee_saved_abi.py` probes all five targets from a GCC caller.

Nested stubs exist twice (raw emitters and `isa/tramp_asm.c`); a placement change
must update both and run `make test-emitter-diff-cross`.
Check: `tools/verify/rv64_float_abi.py --aarch64`.

Structs over the register-return limit return via a caller-allocated
buffer: x86-64 pointer in `%rdi`, integer args shift from `%rsi`,
callee returns pointer in `%rax`; AArch64 pointer in `x8` (no arg
shift), callee preserves `x8`, returns it in `x0`; RISC-V pointer in
`a0`, args shift from `a1`, returns `a0`. See
[abi-sysv-x86_64](./abi-sysv-x86_64.md) for the SysV classification.

ILP32 limits: register-return limit 8 bytes on RV32
(`ret_struct_max_regs_size`); larger structs and 16-byte vectors return
via `a0` sret; by-value aggregates over 8 bytes pass by hidden pointer
(`zero_cc_abi_agg_ref_threshold` = 8 for RV32 and AArch32 — 353/354/355;
the AArch32 9–16-byte hidden-pointer rule is a zerocc-internal
convention, not the AAPCS register copy). sret/return/initializer
copies move 4-byte words on 32-bit targets; 8-byte integer initializer
leaves store both words (`zc_store_i64_leaf32`); local aggregate
zero-fill uses 4-byte stores (356). Nested capture args past the GP
window ride the caller stack (354). Known gap: 64-bit vector elements
(`v2di`) on ILP32 still truncated to 32 bits (353).

### Placement rules by shape

| Shape | Rule |
| --- | --- |
| Named double overflow (575) | After 8 double registers: AArch32 two words at 8-aligned stack offset; RV32 remaining `a` registers, may split `a7`/stack, else aligned stack slot. Named scalar doubles only. |
| AArch32 plain FP (585) | `abi32_assign` over full s0–s15 in caller prescan, callee save (`zc_a32_param_vfp`, ≤64 params, -1 = stacked), `va_start`, both call emitters; stacked args ride the caller-stack word stream. FP-stream competitors and nested callees originally kept legacy 8-slot placement (see competitor rows). |
| FP args past 16 (728) | `IRCallMeta` FP spill metadata sized `IR_CALL_MAX_ARGS` (256); producer emits every FP-stream entry (old 16 cap dropped args 17+ on x86-64/AArch64 raw). AArch32 plain sequences stack past s15; emitters skip stack placements in register-load loop. |
| Named complex `va_start` (729) | Counts `_Complex` in its real stream: one FP slot per floating half (one total for single-register `_Complex float`), one GP slot per 8 bytes integer complex; x86-64 `_Complex long double` stays SysV stack. |
| 32-bit complex (732) | RV32 `_Complex long double` `va_arg` reads GP stream at 16-byte stride. Named `_Complex float` ILP32: AArch32 variadic = two core words; RV32 halves are float bits in fa regs (`flw`/`fsw`, never `fsd`), past fa window the scalar-float GP/stack stream. 32-bit `_Complex double`/`long double` half past FP window = aligned pair of stack words. |
| AArch32 named variadic `_Complex double` (966) | Use two aligned base-PCS core/stack pairs (may split between r2:r3 and stack); prologue and `va_start` count the same words. Fixed signatures and other ISAs unchanged. |
| Constant complex LD (734) | `1.0iL` is `_Complex long double` (16-byte stride except AAPCS32 where LD = double) in literal twins + materialization; complex arithmetic applies usual conversions. |
| Indirect calls (736/737/740) | `zero_cc_effective_call_params` reattaches struct member layout dropped by pointee TypeInfo conversion (AArch32 HFA fires for indirect callers); variadic detection covers AArch32/RV64/RV32 indirect; extern function-pointer objects call indirectly through the stored pointer (`is_object`). |
| RV32 named variadic two-float record (1049) | An ordinary `struct { float a, b; }` in a named parameter uses two `fa` registers only when both are free; otherwise it uses the integer convention without occupying the last free FP register. The prologue and `va_start` agree on the named FP slots so the first unnamed value is still read from its original location. |
| RV32 fixed single-float record (1048) | An ordinary `struct { float x; }` uses the next `fa` argument register if available, otherwise the existing integer convention, and returns its raw binary32 payload in `fa0`. Both call directions and the exhausted fallback have independent split-TU GCC checks. Variadic placement is unchanged. |
| RV32 named `long long` (764) | Packs into next two `a` registers, no even-pair rule (`int,ll` → a0,a1:a2), splits a7/stack; all-stack stays 8-aligned. Only anonymous variadic args take even-pair/no-split. Caller/callee/`va_start` mirror; AAPCS32 keeps even/no-split. |
| RV32 variadic `_Complex double` (813) | Anonymous (16B > 2·XLEN) passes by reference: one GP word = pointer to caller copy; `va_arg` dereferences. Named rides fa pairs; `_Complex float` tail = two GP words; `_Complex long double` same by-reference (quad conversion gap separate). Capture-shifted nested variadic calls skip hidden capture/goto params; by-reference captures count one GP word in `va_start`; inliner refuses nested variadic callees with hidden params. |
| AArch32 HFA/competitors (825) | Nested/half HFA are VFP objects (one S lane per leaf, packed bytes on stack overflow, `zc_a32_hfa_leaves`). Non-HFA composites >8B are core/stack word-stream competitors (split allowed, 8-byte alignment starts even), not hidden-pointer; plain FP neighbours keep S-lane placement. Shared predicates in `tramp_stub.h`. Half-HFA return excluded (GCC self-inconsistent). |
| AArch32 HFA return (830) | Non-variadic 1–4-leaf homogeneous float/double aggregate (nested ok, packed excluded) returns in s0–s3/d0–d3; caller materializes lanes to a frame object. Odd S lanes ride a lane flag on raw single load/store ops; DCE/ADCE root VREG_F2/F3. Variadic keeps base-PCS sret over one word (`zero_cc_abi_type_uses_sret_var`). |
| AArch32 fixed 8-byte union return (967) | An ordinary integer member rules out homogeneous VFP aggregates. Hidden result pointer in r0; explicit GP arguments start at r1. Caller uses its own buffer address after the call. Other union and return forms are unchanged. |
| ILP32 scalar 64-bit result (968) | Caller and callee share one classifier for signed/unsigned integer pairs. Low/high stay r0/r1 on AArch32 and a0/a1 on RV32; extension and emissions are unchanged. |
| AArch32 vector/complex return (887/834) | Fixed 16-byte GNU vector returns as two raw doubleword lanes in d0/d1; caller copies into address-form object. Fixed `_Complex float` returns s0/s1; variadic floating `_Complex` return is sret (base PCS), result is buffer address. Scalar-operand returns build `{real,0}` at element width. `(void)` pointer prototypes keep zero-parameter fixed signature. |
| Scalar→complex return (859) | `{real,0}` materialized at destination component width after integer conversion; AArch64/RV64 `_Complex float` returns in two FP registers, not one packed register. |
| Complex ABI cluster (974) | AAPCS64 floating `_Complex` is a two-lane HFA (s/d/q pair, whole object on stack past FP window, FP stream exhausted) for named/anonymous/return/`va_arg`; `_Complex long double`/`_Float128` parts are true binary128 at ABI boundaries only (985: internal objects keep double payloads at stride 16; conversion at call marshal, named-param save, return, `va_arg` — part load/store conversion in 974 disagreed with constants/locals/part assignment/atomics and broke isa_qemu 107/108/109/117/125/70). Complex args bypass the raw HFA record marshal; the complex HFA descriptor carries stack slots/alignment; `_Complex _Float16` is an h-lane HFA parameter; nested RV64 variadic complex `va_arg` reads the internal FP stream. RV64 psABI: named float/double complex in fa pair only when wholly fitting, else whole GP/stack aggregate (float packed one word); anonymous variadic rides GP stream (float packed, double two words); `_Complex long double`/`_Float128` by reference named+anonymous and sret return, quad parts at the boundary, double payloads internally. `_Complex float` single-FP-register packing is x86-64 only. Scalar RV64 `long double` ABI remains the separate double-model residual. Regression `test/abi_interop/complex_abi/check.sh` (28 split-TU cells vs GCC, raw+text, O0/O2), `test/isa_qemu/159_complex_abi.c`. |
| AArch32 s30 narrowing (862) | Single-precision stores narrowing through s30 save/restore callee-saved d15 in both emitters (D16 VFP file, stack balanced). |
| Shared complex value layout (1012) | `abi_value_layout.h` gives call lowering, named parameter save and cursor accounting, return emit/read, and `va_arg` the same component width, FP packing, integer return pair offset, and RV32/RV64 by-reference/FP or GP routing rules. Consumers still place values in the target's registers/stack and perform boundary conversions; existing AArch32 base-PCS and AArch64 HFA placement stay in their target helpers. Half-HFA returns are unchanged. |
| Shared HFA value layout (1013) | Common call, named parameter, cursor, return and `va_arg` lowering use the existing HFA queries through `abi_value_layout.h`. AArch64 keeps its whole-group FP/stack rule; RV64 fixed float pairs keep their ordinary integer-aggregate fallback without consuming the remaining FP register. AArch32 common return lowering uses the existing VFP query; AArch32 placement and trampoline helpers are unchanged. The fixed return table admits 4/8-byte lanes for AArch32 and 4/8-byte lanes for AArch64 fixed pairs and only 4-byte lanes for RV64, excluding half-HFA returns without restricting half arguments. |
| Shared scalar and pair layout (1014) | `abi_value_layout.h` shares scalar payload width and core-word count across common ABI lowering. AArch32 core pairs use even registers or an aligned stack pair without splitting; named RV32 pairs can straddle `a7` and the stack, and fully stacked scalar pairs keep 8-byte alignment. Anonymous pairs use the even-register or aligned-stack rule. Return emit/read share low/high core register order. Existing FP, aggregate, vector and half-HFA routing is unchanged. |
| Shared group and indirect result layout (1015) | Common lowering shares aggregate stack extent and alignment, the fixed AArch32 VFP group gate, and the hidden result pointer layout. AArch64 keeps its dedicated result register without reserving argument slot zero. Other targets keep the existing first argument slot rule, with fixed AArch32 8-byte integer unions still read from the caller buffer. Indirect variadic signatures and nested AArch32 group eligibility keep their existing checks. |
| Shared short-vector layout (1016) | Common call, parameter save and return lowering query the typed layout in `abi_value_layout.h`. AArch64 D and Q remain single lanes with distinct widths, and fixed AArch32 16-byte results keep the two D lanes. True-variadic AArch32 16-byte results keep four 32-bit core words in r0-r3. The existing AArch64 variadic exclusions, AArch32 argument placement, and non-Arm rules are unchanged. |
| AArch64 fixed HFA arguments (1276) | Fixed struct/union arguments of 1–4 `float`, `double` or `long double` lanes (arrays and nesting included, half excluded) use one SIMD register per lane, or the packed image on the stack. Nested callees keep the internal GPR/hidden-pointer convention; both stub emitters rebuild the object from the standard entry placement (`isa/aarch64/a64_tramp_hfa.h`). |
| AArch64 HFA results (1277) | 1–4 `float`, `double` or `long double` lanes return in `v0`–`v3`, variadic and nested callees included. Lowering keeps its internal record form and converts only after a call and at the epilogue (`ir/lowering/a64_hfa_ret.h`); a result over 16 bytes is built in the callee frame, not behind `x8`. Early returns must jump to the epilogue (`epilogue_converts_result`). |
| Large unions (1281) | A union over `ret_struct_max_regs_size` is MEMORY class in `abi_classify_arg`, so both sides of a call agree on the hidden return pointer. |
| x86-64 one-word FP records (1282) | A record of at most 8 bytes made only of `float`/`double` is SSE class (`zc_sysv_sse8`). Lowering keeps it as an integer word and converts at the boundaries: arguments, parameters, `va_arg`, results and nested-function stubs. Open: RISC-V nested functions with such records; RISC-V and AArch32 hard-float record calls are not checked against GCC. |
| Nested `long double` / `__float128` (1283) | x86-64 and AArch64 callers use the target quad ABI for nested callees (`zc_nested_quad_abi`); AArch64 stubs save and restore whole `q` argument registers. Open: AArch64 quad arguments past `v7` through a nested function pointer; RISC-V nested functions with `long double`. |
| AArch64 variadic HFA (864) | One post-layout classifier for calls/named params/`va_start`/`va_arg`. Sprint 1008 separates fixed struct pairs, variadic records and top-level complex eligibility. The fixed return path excludes half HFAs. Variadic records use ≤4 FP lanes in consecutive V regs if whole group fits, else exhaust FP window + contiguous aligned stack object, no GP consumption; callee reconstructs from raw bits (full Q lane for binary128). Sprint 1006 preserves ordinary binary128 record bytes in `va_arg`; only a top-level complex quad value uses the internal double-payload conversion. No C-library `va_list` forwarding. |
| AArch64 indirect variadic fallback (876) | Variadic TypeInfo fallback only for indirect calls without a resolved entry; direct builtins (`__builtin_floorf`) keep fixed ABI into libc calls. |
| AArch64 compare immediate (1053) | Compute the ADD/SUB/CMP immediate magnitude without signed overflow. Both emitters accept the same 12-bit magnitude with an optional shift of 12; an unencodable constant such as `0x8000000000000000ULL` stays in a register. A zero compare remains CMP, not CMN, to preserve the carry flag. |
| Flat FP record shape check (1051) | RV32 single-float and named variadic two-float structs and AArch64 fixed two-double structs share the exact contiguous-field, alignment and width check. RV32 call lowering consumes the already-classified lane layout. Recursive eligibility, target placement, register exhaustion and return behavior are unchanged. |
| AArch64 fixed two-double struct (1050) | An ordinary `struct { double x, y; }` uses consecutive D argument registers when both fit, or a contiguous 16-byte stack object that exhausts the remaining FP argument registers. The two raw return lanes use D0/D1. The compiler preserves its ordinary two-word record form away from the ABI boundary. |
| Two-float-leaf structs (885/886) | AArch64 fixed (1004/1005): arguments and returns share one HFA descriptor for exactly two contiguous binary32 leaves → separate S regs, group-or-stack, no GP slot; callee spills pair params; return converts packed word ↔ S0/S1 at boundary only. RV64 LP64D (1007): one two-binary32 lane descriptor for fixed arguments and returns; two FA regs if both fit, else packed XLEN word in next A reg/stack (remaining FA stays free); return FA0/FA1, no FP conversion. Unions excluded (RV64). |
| Half-HFA returns (Joint 2 exclusion) | Not part of the shared fixed binary32-pair descriptor or its GCC interop matrix; the plan records inconsistent GCC behavior. |
| Nested trampoline context (898) | Text stub naming a local context object records the dependency explicitly for IPO/LTO (assembler references are not raw/IR relocations); contexts stay local, placement unchanged. |
| AArch32 bf16/half competitors (742/744) | `__bf16` = one-S-lane VFP group shape like `_Float16`; `_Complex _Float16` is a 4-byte core-word competitor. Vector sizes 4/32, `_Float128` (four S lanes or four stack words), `__int128` are group competitors. Residual: `_Complex _Float16` arithmetic construction still produces wrong local values. |
| AArch32 nested groups (750) | Nested callees use VFP group placement in caller, callee save, both trampoline twins (re-marshal at 4-byte word level incl. capture/goto words, padding, hidden sret word); nested HFA params reattach members; by-ref FP captures save as GPR pointers, not S lanes; classification shared from `tramp_stub.h`; registration counts group plan words against stub cap. |
| AArch32 aligned unnamed units (1045) | The caller and `va_arg` share the base-PCS two-word rule for aligned 8-byte non-HFA records and vectors. The pair never splits; padding moves and address-form loads stay local. Narrower alignment, wider records, fixed VFP, and RV32 routes are unchanged. |
| AArch32 aligned named records (1047) | `va_start` uses the base-PCS two-word rule for 8-byte, 8-aligned non-HFA records or unions in ordinary variadic signatures. It skips the same core or stack hole as the caller and parameter saves, leaving the first unnamed word at the right cursor. Capturing conventions and the other record layouts stay unchanged. |
| Unnamed vectors (577/717) | 8-byte: AArch32/RV32 aligned variadic pair placement, `va_arg` returns slot address; x86-64 XMM or overflow stack. 16-byte `va_arg`: AArch64/RV64 two GP chunks each spilling independently, materialized to stack object, address returned; `va_start` counts named 16-byte vector in real stream (x86-64 one XMM or 16-aligned two-slot stack; AArch64/RV64 two GP chunks; 32-bit one hidden-pointer slot). |

## Prologue & epilogue

- **Selective CSR spilling**: both twins consult
  `c->regalloc.used_callee_saved_gpr_mask`; functions clobbering no
  callee-saved registers emit zero CSR stores/loads.
- **Fallthrough jump elimination**: `OP_JMP` whose target label
  immediately follows (past dead/nop) emits no branch, both twins.
- **x86-64 red zone**: leaf functions (`!has_calls`) needing ≤128 bytes
  use the red zone; no `subq $N, %rsp`.
- **Inline epilogues**: early returns in functions without
  static-local mirror blocks inline `leave; ret` / `ret`.
- **Frameless leaves with parameter promotion** (x86-64/AArch64/RISC-V):
  leaf, no locals beyond params, no `&param`, no param mutation →
  incoming argument registers promoted to vregs (`OP_PARAM_LOAD`), no
  FP setup, frame, or param spills; compute straight to return register.
  Limits: ≤3 integer args x86-64 (rdi/rsi/rdx, avoiding reserved rcx),
  ≤8 on AArch64/RISC-V. (RV32/AArch32 aggregates >1 word bypass this —
  see 604 above.)
- **Frame-pointer omission** (`-fomit-frame-pointer`, default `-O1`+;
  `-fno-` forces keep): fully static frames (not frameless, no VLA)
  address slots from SP. Decided once per function in `lowering/core.c`
  (`omit_frame_pointer`, `frame_delta` in `LoweringState`). IR slots
  stay FP-relative; every emission site (5 ISAs, CSR/param/variadic)
  rebases via `zero_cc_frame_base_reg(c)` / `zero_cc_frame_disp(c, off)`
  (SP base, `off + frame_delta`). Geometry: x86-64 `sub rsp, X`,
  `frame_delta = X-8` (-8 red-zone leaf); epilogue `add rsp, X` in both
  `emit_epilogue` and `emit_leave` (the real hook — omitting it leaks
  the frame). AArch64 `str x30, [sp, #-16]!` + `sub sp, #aligned`,
  `frame_delta = aligned`; `aligned > 4095` epilogue via x16 (SP is not
  a valid ADD-extended Rd). RISC-V `addi sp, -(aligned+16)`, ra at
  `aligned+8`; FP kept when `aligned+16 > 2047`. The FP register is not
  yet handed to regalloc — the win is prologue cost, not pressure.
- **`_Alignas(N>16)` realign** (95/96/194): max local alignment N
  (power of two ≤4096; no VLA/variadic/frame-address) → frame rounded
  to N, SP realigned at entry, omit-FP geometry (`frame_delta = frame`,
  SP base), all 5 targets both twins. Per-ISA prefixes: x86-64
  `push rbp; mov rbp,rsp; and $-N,%rsp; sub $frame,%rsp` (signed mask —
  GNU as rejects positive 64-bit `andq` immediate), epilogue `leave`.
  AArch64 masks through x16 (SP cannot be a logical-op destination),
  epilogue FP-mode restore; mask must be the 64-bit logical-immediate
  form (`and x16,x16,#-N`; the 32-bit literal zero-extends and destroys
  SP's upper half). AArch32 `push {r11,lr}; bic sp,sp,#(N-1)` (movw/movt
  r12 for large masks), large-offset scratch fallbacks both twins,
  `.arch armv7ve` + `.fpu vfpv3-d16` atop `.s` files. RISC-V
  `andi sp,sp,-N`, but N=4096 must use `li t0,-N; and sp,sp,t0`
  (`andi sp,sp,0` zeroes SP); RV32 ra slot at +4 to match
  `riscv32_emit_leave`. Encoding traps: RISC-V `sub` funct7 `0x20` (not
  1 = `mul`), `and` f3 7 f7 0; `rv64_R(...,f3,f7)` takes f7 last.
- **Large displacements** (>4KB frames): AArch64 SP-relative offsets
  stay in ADD/SUB immediate form (SP is not a legal Rm — reg 31 is XZR,
  the SP silently vanishes); >4095 uses scaled immediate (`LSL #12`) or
  split; only non-SP bases use mov+register-add. Same latent bug fixed
  in load/store fallback. RISC-V 12-bit immediates: load/store,
  param-save, CSR-restore fall back to scratch base
  (`li t0,off; add t0,base,t0; ld/st 0(t0)`) past ±2047. binutils 2.41
  computes RISC-V `lla dst, .Lrodata+off` wrong — `-S` rodata loads emit
  `lla t0, .Lrodata` + offset add (AArch64 `adrp`+off verified fine).
- **Shrink-wrapped guards**: AArch64 selected integer leaves at
  -O2/-O3 keep x30 live without spill, combining entry area + locals in
  one SP adjustment; selection is a scalar allowlist over final IR;
  calls/helpers/asm/debug/forced-FP/hardening/stack params/large or
  realigned frames keep ordinary prologues (782). x86-64 SysV at
  -O2/-O3 may put a signed-`int` test + constant 64-bit return before
  the frame (first slice `x < 0`, straight-line call arm reloads the
  unchanged argument; slow arm keeps old layout); FP/debug/profile/
  sanitizer/stack-protector/non-SysV/unproved flow keep the prologue
  (774).
- Verifiers: `tools/verify/prologue_epilogue_verifier.py` (CSR
  omission, frameless, red zone, omit-FP shapes + CSR symmetry, 5 ISAs);
  `tools/verify/extension_verifier.py` (statement expressions, case
  ranges, designated ranges, `offsetof`).

**Win64 save area (1363).** The x86-64 backend value `callee_save_frame_reserve`
(48) covers the SysV set. Win64 functions, including `ms_abi` on Linux, save
seven GPRs down to slot 56: every place that starts allocating locals, spills or
temporaries must use `zc_csr_save_bytes(c, ms_fn)`. The parse-time reserve needs
the flag from the function, because the convention is only swapped at lowering.

## Parallel argument setup

Argument sources may sit in registers that are also ABI destinations.
x86-64 text: indirect callee address → `%r11` first; push integer arg
sources in reverse, pop into `%rdi,%rsi,%rdx,%rcx,%r8,%r9`; `call`.
JIT/MC: callee → `scratch_reg2` (`%r11`) before touching arg registers,
push/pop or moves, `emit_call_reg`. (AArch64 raw staging: 676 above.)

## Symbol & function address resolution (`OP_MOV_GLOBAL`)

Function address: text path emits `leaq sym(%rip), %reg` (data globals
emit `movq var(%rip), %reg` — value load). ELF path resolves relocs
against `.data` globals, `.text` functions, extern variables
(`ELF_STT_NOTYPE`); named `section("...")` objects/functions are copied
into dedicated sections (PROGBITS, NOBITS if all BSS-like, EXECINSTR for
functions) with symbols there — relocations are symbol-based, dead
copies remain (107/108; see
[frontend-and-types](./frontend-and-types.md)). `.symtab` local/global
partitioning builds `sym_remap[]` and rewrites every `.rela.text`
`ELF64_R_INFO`. JIT resolves globals, then functions
(`code_buf.data + code_offset`), then `zero_cc_resolve_symbol`
(stdio globals, `dlsym`). Data relocs (pointer initializers) patch
after the data memcpy, before the RX transition: kind 1 → data page,
kind 0 → rodata (see [global-data-relocs](./global-data-relocs.md)).

## Branch & compare semantics

- `OP_JE`/`OP_JNE` carry a condition temp (0/1), not flags: x86-64
  `test reg,reg` + `je`/`jne` — jump when temp zero/non-zero. "Jump if
  TRUE" = `ir_emit_jne`; `lower_stmt_if` JE targets else; switch
  dispatch uses `ir_emit_jne`.
- ARM scalar FP `OP_COND_SET` (990): AArch32 and AArch64 use MI/LS
  for C `<`/`<=` after FP compare in raw and text. Unordered sets
  NZCV to `0011`, which satisfies signed-integer LT/LE but not MI/LS.
  GT/GE/EQ/NE are unchanged. Integer predicates and AArch32 CMP64
  keep their existing paths. `test/isa_qemu/163_arm_nan_relational.c`
  checks values and branches against GCC; raw/text parity alone could
  not catch the old bug because both paths made the same mistake.
- `OP_CMP_ZERO` `-S` emission is ISA-specific: x86-64 `testq %r,%r`,
  AArch64 `cmp r,#0`, RISC-V `mv t0,r` (cond-set reads `t0`, same
  convention as `emit_cmp_asm`'s `sub t0,a,b`).

## x86-64 loop-header alignment (Sprint 1411)

At -O2+ both x86-64 emitters pad a backedge-target label to a
16-byte boundary: raw long-NOP sled (`lowering/mc/control.c`), text
`.p2align 4` (`asm_emitter.c`), shared backedge detection in
`lowering/loop_align.h`. The label offset records after the pad, so
nonlocal landings and `&&label` still point at the first real
instruction; `.text` section alignment is already 16, so the pad
survives linking, and is inert NOPs where a layout does not preserve
it. Other ISAs and -O0/-O1 unchanged. Evidence:
[perf measurements](./perf-measurements.md).

## Width extension & x86 ModRM traps

`OP_SEXT8/16/32`, `OP_ZEXT8/16/32` (appended at enum end) emit via
`emit_extend`/`emit_extend_asm`. x86-64: `sext32`=`movsxd`,
`zext32`=32-bit self-`mov` (no `MOVZX r64,r/m32`), `sext16`=`movsx
r32,r/m16` (`0F BF`, not byte `0F BE`) + `movsxd`, `sext8`=`0F BE` +
`movsxd`, `zext16/8`=`movzx r64`. Text twins stay GAS-legal:
`movzbl/movzwl` have no 64-bit-dest syntax — 32-bit dest forms plus
follow-up `movl`. AArch64: `sxtb/sxth/sxtw`, `uxtb/uxth/uxtw`; signed
narrow extends need X-form dest or bits 63:32 zero (562). RISC-V:
`slli`+`srai` / `andi` / `slli/srli 32`; `slli` must carry `rs1 = src`.

- **Byte-register trap**: legacy ModRM 0–7 is not 1:1 with register
  index for 8-bit r/m operands (`%bl`=`0F B6 C3`, `%dh`=`0F B6 C6`,
  `%sil`=`40 0F B6 C6`). In ZeroCC numbering (4=rsp, 5=rbp, 6=rsi,
  7=rdi), regs 4–7 need REX X, 8–15 REX B with rm = reg&7. Every
  byte-register operand goes through the mapping table in
  `x86_emit_extend`; unmapped encodings silently read the wrong byte.
- **`setcc` dest is r/m**, reg field 000: `x86_modrm(c,3,0,dst&7)` with
  REX B (not R) for dst ≥ 8. Text path must target the destination's
  low byte — hardcoded `setcc %al` clobbers live RAX.
- **Cross-register extend**: source in r/m, dest in reg field, both
  twins; ignoring/swapping `src` extended the wrong register when
  dst ≠ src or dst ≥ 8 (in-place extends hid it until mem2reg).
- Rule: verify ModRM reg/rm against the manual per opcode; test with a
  register ≥ 8 as operand.

## SIMD/vector emission basics

Packed opcodes (`OP_VLOAD/VSTORE/VADDPS/...`): x86-64 SSE/AVX
`xmm0`–`xmm15`, `movups`, `addps` family; AArch64 NEON `v0`–`v31`
(`q` for 128-bit moves), `ldr/str q`, `fadd v.4s` family; RISC-V RVV
`v0`–`v31` with `vsetivli` configuration, `vle32.v/vse32.v`, scalar FP
in `fa/ft` registers. RVV reduction hadd (564): `vredsum.vs`/
`vfredusum.vs` add seed lane 0 — seed must be a zeroed register (both
twins zero reserved scratch `v31`, dest `v16`; both in
`reserved_vec_mask`, unallocatable), never the accumulator.

### SIMD milestones & rules

Vector registers are decoupled from scalar FP: `REG_CLASS_VEC` is
caller-saved across calls (`spans_call` → spill), scratch regs 14/15
reserved, 16-byte-aligned 2-slot spill slots (179). Packed-vector
opcodes (`ir_opcode_is_simd`) and scalar-FP opcodes (`ir_opcode_is_float`)
are strictly separated so scalar temps never alias/spill as vectors.
Vector-returning calls copy 16-byte result chunks from stack buffers
into return registers `(VREG_0, VREG_2)` (`lowering/stmt.c`). Builtins
(`__builtin_zerocc_v*`, `lowering/builtins/builtins.c`) map to hardware
vector IR on 64-bit targets, scalar fallback on 32-bit/other ISAs —
the same fallback pattern at every width below.

| Milestone | Coverage |
| --- | --- |
| 179 raw NEON/RVV | AArch64 `ldr/str q` with scaled-12, unscaled-9, or x16-scratch offsets. RVV `vsetivli` e32/e64 m1 configs; `vfadd/sub/mul/div.vv`, `vadd/sub.vv`, `vmul.vv`, `vand/vor/vxor.vv`, `vmv.v.v`; text path accumulates offsets in `t5` (GNU as rejects vector-memory displacements). |
| 197 bitwise | `OP_VANDPS/VORPS/VXORPS` raw emitters all ISAs (x86 `andps/orps/xorps` with operand swap/move when dst≠src1; NEON `and/orr/eor v.16b`; RVV `vand/vor/vxor.vv`), wired in `lowering/mc/mc.c`. |
| 199 AVX/AVX2 256-bit | `-mavx/-mavx2` (+`__AVX__/__AVX2__`); vec width 8×f32/4×f64, max 32B. VEX via `x86_vex` (`x86_64_common.h`): 2-byte when map=1 and X=B=1, else 3-byte; `v_reg` inverted in bits [6:3], L=1 for ymm. 14 backend ops (load/store/add/sub/mul/div ps+pd/and/or/xor/zeroupper), both twins. Virtual `<immintrin.h>/<avxintrin.h>/<avx2intrin.h>` types+intrinsics; scalar-emulation fallback off-AVX. Auto-vectorizer width 8/4, remainder peeling; induction classification accepts `OP_SEXT/ZEXT*`; temp mapping uses full 16-bit temp space. |
| 200 AVX-512F | `-mavx512f` implies AVX/AVX2; width 16×f32/8×f64, max 64B. EVEX via `x86_evex`: inverted R/X/B/R′, mm, W, vvvv, pp; z, L′L=10, b=0, V′=1, aaa=000 default. 32 ZMM regs, compressed disp8×64. 13 backend ops both twins; `<immintrin.h>` 512-bit types/intrinsics; 16/8-lane scalar fallback. Vectorizer width 16/8 with peeling. High registers 16–30 reachable since the AVX-512 high-register work (latent until lowerings allocate them). |
| 201 opmask | `__mmask8/16/32/64`, `_kand/kor/kxor/knot_mask*`, mask↔scalar conversions; `kmovw/kmovb` GPR↔k1 (`OP_KMOVW_TO_K1/FROM_K1`; GAS AT&T needs 32-bit regs). Write-masking `{k1}` (aaa=001, z=0) / zeroing `{k1}{z}` (z=1) on masked load/store/arith/compare intrinsics; lane-predicated scalar fallback off-AVX-512. |
| 202 BW/DQ integer | `-mavx512bw/-mavx512dq` imply AVX/AVX2/F. 15 integer opcodes: padd/sub/mull d/q (F/DQ), pand/por/pxor/pandn d, padd/sub b/w + pmullw (BW); `cond` 0 unmasked / 1 `{k1}` / 2 `{k1}{z}`. `OP_V512_CMP_MASK` vpcmpd/ud/q/uq into opmask, out via kmov. Full intrinsic set incl. mask/maskz forms; scalar fallback. Vectorizer maps i32 loops to the d-forms under `has_avx512f`. |
| 341/345 header fills | 75 more integer intrinsics (min/max/abs/blend/lzcnt/permutexvar[2var], mask forms) as portable vector-C in `virtual_headers_avx512_fill.h` — C fallbacks, not EVEX opcodes. BF16: 128/256-bit `cvtneps_pbh`, `cvtne2ps_pbh`, `dpbf16_ps`, `cvtpbh_ps` (plain/mask/maskz), `_mm512_cvtpbh_ps`, `__m128bh`, scalar sbh converts in `virtual_headers_avx512_bf16vl.h`; AVX-NE-CONVERT forms not covered. `VDPBF16PS` accumulates odd pair first, then even (512-bit fallback order fixed). |
| 205 mask file | Dedicated k0–k7: `kmovw` (reg↔mask, mask↔mask), `kandw/korw/kxorw/knotw/kortestw` both twins; 10 opcodes incl. `OP_V512_BLENDPS/PD` (`vblendmps/pd` via write-masking: mask bit 1 → src2 lane). `kortestw`: ZF = (a\|b)==0, CF = (a\|b)==0xFFFF. Mask/blend intrinsics + scalar fallback. |
| 196 vendor headers | Virtual headers in `virtual_headers.h`: `<immintrin.h>` SSE–SSE4.1/FMA types, packed FP/int arith, load/store/set, hadd/hsub/abs/fmadd/min/max; `<arm_neon.h>` (see 567). |
| 567 NEON tranche | `<arm_neon.h>` audited vs ACLE: 138 → 1,695 entries (all ten D types, complete q families every lane type, widen/narrow/long, shuffles, table lookup, popcount/clz/rbit, dot, pairwise/across reductions, combine/get/create, all reinterpret pairs, saturating rounding converts). Header inlines over generic vector IR — both AArch64 twins execute; cross-platform emulation elsewhere; aarch32 NEON execution not separately gated. Exclusions: float16/poly, struct-returning forms (`vld2/3/4`, `vst*`, D zip/uzp/trn, `vld1q_x2`…), fixed-point `vcvtq_n_*`; reciprocal estimates are exact reciprocals. Route-arounds since fixed in 569 (sibling tail calls with aggregate returns/params refused; unsigned `OP_V128_CMP` in all emitters). Gate: `test/neon_qemu/neon_tranche.c` -O0..-O3 qemu-aarch64 vs gcc oracle. |

Scalar float/int conversion (`emit_fp_cvtsf[_asm]`, `emit_fp_cvtsi[_asm]`):
x86-64 `cvtsi2sd`/`cvttsd2si`; AArch64 `scvtf`/`fcvtzs`; RV64
`fcvt.d.w`/`fcvt.w.d rtz`. `-S` data emission (`emit_asm_data_sections`):
`.rodata` for strings/FP constants; `.data` with `.globl`, alignment,
labels, initialized bytes, `.quad` relocations (`target_kind` 0/1).

## `-S` in-place ALU coverage (40)

`OP_ADD_IMM/SUB_IMM/INC/DEC/NOT/LNOT` have text emitters on all
backends (`emit_add_imm_asm` etc.) — previously `# UNKNOWN` comments,
silently wrong `-S` while MC was fine. x86-64 `addq/subq/incq/decq/notq`,
LNOT = `testq`+`sete`+`movzbq`; AArch64 `add/sub #imm`, `mvn`;
RISC-V `addi`, `xori -1`. In-place NOT copies when dst≠src, mirroring
MC. (`OP_SUB_INC/ADD_INC` in older docs never existed.)

## RISC-V raw emitter & relocation rules (41)

- Immediate fields: B-type imm[11]→bit 7 (`(u&0x800)>>4`), imm[4:1]→
  bits 11:8 (`(u&0x1E)<<7`); J-type imm[10:1] mask `0x7FE`, imm[19:12]
  mask `0xFF000`; S-type imm[11:5] mask `0xFE0`.
- Calls (Sprint 1607): a relocated call is `auipc ra`+`jalr ra` with
  `R_RISCV_CALL_PLT` (19), external or not yet emitted. A call back to code
  already emitted is patched at codegen: `jal` within +/-1 MiB, otherwise
  `auipc`+`jalr` (`riscv_emit_call_offset`). A call is therefore 4 or 8
  bytes, so a branch over one is patched after emission, never a constant.
  Generic 4-byte call-reloc patching is skipped on RISC-V. Jumps inside one
  function are still `jal` (+/-1 MiB). Gate: `tools/verify/riscv_call_reach.py`
  (run by `make test-driver`).
- PC-relative addressing: `auipc`+`addi` pair with local label at the
  auipc; `R_RISCV_PCREL_HI20` (23) at `patch-4` with addend,
  `R_RISCV_PCREL_LO12_I` (24) at patch targeting the local label with
  addend 0 (GNU ld fatally rejects section-symbol + addend). Data
  pointers: `R_RISCV_64`/`R_RISCV_32`, `R_AARCH64_ABS64` (257).
- Encodings: `div` f3=4 f7=1, `mod` f3=6 f7=1, deref `ld` f3=3 / `lw`
  f3=2, `seqz`=`sltiu dst,dst,1`, `snez`=`sltu dst,zero,dst`,
  `lnot`=`sltiu dst,src,1`, `jle` swaps operands (`bge src2,src1`).
  FP double opcodes in the emitter table; `load_fp_rodata` addresses
  via integer `t0`, never the FP dest (mapped to x0). Variadic FP args
  pass in integer GPRs (spill + reload). `cmp_is_fp` tracks compare
  class; live ranges extend across comparisons until materialization;
  `OP_CMP_ZERO` records `cmp_src2 = 0`. `emit_extend` `slli` f3=1;
  param save stores a0–a7 at `-offset(s0)`; 64-bit load is `ld`.
- **Compare/branch fusion** (491/525/528): post-regalloc
  CMP+COND_SET+JE/JNE fuses to JCOND; RISC-V materializes one inverted
  branch over a patched `jal`. Signed codes 0–5 and unsigned 6–9 fuse
  (invert within the unsigned set; x86 FP compares remapped to 6–9 stay
  excluded by register-class check; integer CMP clears
  `aarch64_last_cmp_fp`); AArch32 maps 6–9 to CC/LS/HI/CS; text twin
  prints the unsigned mnemonic directly. 64-bit compares on 32-bit
  targets never fuse (pair path materializes the predicate). Fusion and
  the 492 immediate fold are `-O1`+ only (`-O0` keeps faithful shape);
  the fold additionally requires `cfg_temp_def_observes_use` (def
  dominates use, no other reachable def — join uses observe the other
  path's definition). x86 `emit_jcond` table: JLE/JGE were swapped
  pre-491 (unreachable); correct `0x8C/0x8E/0x8F/0x8D/0x84/0x85`.

## Immediate-form ALU/CMP (492, widened 538)

Slots `emit_alu_imm/cmp_imm[_asm]` + predicate
`alu_imm_encodable(c, op, imm)`: the target-agnostic post-regalloc fold
(reaching-use + def-observes-use proofs) folds exactly when the backend
accepts the constant, so a backend without immediate forms never sees
immediate-form IR (`temp_src2 == TEMP_NONE`, value in `imm64`; see
[ir-and-regalloc](./ir-and-regalloc.md)). Dispatch checks encoding
before register-register hooks, both twins. Forms: x86-64
`add/sub/and/or/xor/cmp $imm32` (0x83/0x81 sign-extended),
`shl/shr/sar $imm8` (0xC1; 0xD1 for count 1); AArch64 imm12
add/sub/cmp (optional `<<12`, negative via opposite form, `adds/subs
xzr` cmp), logical bitmask immediates (rotated-run encoder),
`lsl/lsr/asr` via ubfm/sbfm; RISC-V imm12 `addi/andi/ori/xori`,
`slli/srli/srai` (shamt ≤31 on rv32), **no CMP fold** (compares record
register operands for cond_set/jcond); AArch32 ARM-mode modified
immediates (imm8 rotated even) add/sub/and/orr/eor/cmp + shift-immediate
`mov`, Thumb-2 excluded by predicate.

## AArch32 backend & AAPCS32

Callee-saved r4–r11 (r11 = FP), lr; args r0–r3, returns r0 or (r0,r1);
stack args 4-byte slots. 64-bit scalars decompose lo/hi
(`ir_emit_load64`, member loads/stores); mul64 cross-terms via `lr`
MLA + `umull` (lr avoids collision when dest aliases scratch pairs);
variable 64-bit shifts via `zc_shl64/shr64/sar64` (pair r0:r1, count
r2). **Shift rule (964)**: pair-lower a shift only when the VALUE is
64-bit — a `long long` count alone is a 32-bit op (result = promoted
left operand); pair-lowering it left the high word unallocated for
low-word-only consumers (raw segfault, text `mov ??, r1`);
`zc_lower_binop64` declines such shifts. The scalar path truncates the
count to its low word and clears the pair flag before returning
(Sprint 971); widening then extends the 32-bit shift, and anonymous
variadic arguments consume one word on AArch32 and RV32. Split-TU
GCC<->ZeroCC coverage for that result (fixed, variadic sentinel,
stack pad, widen) is gated in CI ilp32 by
`test/abi_interop/ilp32/shift_ll_count/run.sh` (Sprint 993, 56/56).
Joint 1 inventory (994): `abi32.{h,c}` placement layer exists;
AArch32 pair/VFP helpers shared by caller/callee/va/trampoline, but
`abi32_assign` is consumed only by mc/text FP paths, `abi32_ret` has
no callers, and RISC-V32 placement is still inline per site — see
`docs/joint_hardening_plan.md` Joint 1 table; 995 matrix, then
996/997 extraction per ISA.
Pointers/long are 4 bytes on AArch32/RV32 (`type_set_target_metrics`).
Sprint 1216 makes `va_list` the native one-word cursor: the unused
incoming GP registers are saved directly below the incoming stack
arguments, and `va_start` uses the callee's actual named placement.
`va_arg` advances through the contiguous words at ABI alignment;
`va_copy` copies the cursor independently. The raw and text prologues
reserve the same window, and LP64 layouts do not change. RV32 variadic
signatures pass a named complex double by GP reference when the full
pair does not fit the available FP registers. The split-TU CI test
checks both compiler directions, the raw and text emitters, and real
musl `vasprintf`. `vsnprintf_core` unpacks `ll`/`j` as 64-bit on ILP32.
ELF32 `EM_ARM` (40), `e_flags = 0x05000000` (EABI5); `movw/movt`
in-instruction addends (REL-compliant); relocs `R_ARM_CALL/JUMP24`,
`MOVW_ABS_NC`, `MOVT_ABS`, `ABS32`.

Raw-emitter verification tools: `tools/riscv_enc_check.py` (I/S/B/J/U
round-trip fuzz incl. 21-bit J range, independent reference cross-check,
no compressed instructions / aligned targets in raw `.o`),
`tools/reloc_pair_check.py` (every PCREL_LO12 preceded by matching
HI20; catches section-symbol-addend and shndx errors),
`tools/analysis/vtable_check.py` (vtable vs header + call-site audit;
the Sprint-89 "221/221 slots" figure predates the 731-field grouped
vtable — recount before quoting).

## Cross-ISA `OP_SYSCALL` (89)

`__zerocc_syscall(nr, a1..a6)` both twins, all five targets:
x86-64 `rax=nr`, rdi/rsi/rdx/r10/r8/r9, `syscall`, preserves rcx/r11;
AArch64 `x8=nr`, x0–x5, `svc #0`, saves/restores 13 GPRs on a 112-byte
16-aligned frame; AArch32 `r7=nr`, r0–r5, `swi #0`; RISC-V `a7=nr`,
a0–a5, `ecall`, word-sized slots on RV32. Gate:
`test/isa_qemu/13_syscall.c` under `make test-isa-qemu`.

## Trampoline stubs (93; cross-ISA 97, 189)

Fixed scalar capturing callbacks (Sprint 1034) re-place the public arguments
using the native ILP32 streams before adding hidden captures. AArch32 uses
its VFP word planner for backfill and aligned spills. RV32 uses fa0-fa7,
then whole or split integer/stack words; the fixed nested caller and callee
use the same fallback. Both stubs forward the hidden result pointer first
and align the final call stack.

Variadic capturing callbacks (Sprint 1035) do not repack public arguments:
Linux ARMv7-A and RV32 stubs load the context into `ip`/`r12` or `t2` and
branch without changing SP, the return address or any argument lane. The
body saves the static chain in the frame and binds each capture mirror,
without counting captures in `va_start` or moving the hidden result pointer.
Direct calls pass an activation-local context in the same register. Fixed
stubs and the existing address-taken callback lifetime are unchanged.

Indirect calls through nested function pointers, all five targets.
Each capturing nested function gets a static context object
(`__zf<N>_<name>_ctx`, 32B/capture slot 64-bit, 16B 32-bit) populated
at address-taking: by-value copies words; by-reference stores the
pointer via `zc_sym_addr` (never `zc_sym_load` — that stores the
pointee value); multi-level stores the intermediate mirror pointer;
oversized context stores its own address. Aggregate captures are
by-reference (579). The stub (user signature, no hidden param; shared
unit model `tramp_stub.h`) rebuilds the full ABI stream — register-slot
and caller-stack-unit namespaces are separate (`ue_reg[]`/`ue_stk[]`) —
loads captures then user args, aligns stack (16B; 8B AArch32) with a
pre-push pad, calls the real function whose `ret` returns to the
original caller. VLA-member struct params/captures occupy 2 GPR units
(pointer + runtime size) (100). Text twin `tramp_asm.c` (569): nested
bodies defined under mangled `__zf<idx>_<name>` labels; one unit builder
mirrors MC geometry, only ctx materialization differs (assembler
relocations). Residual: nonlocal-goto pair params double-counted by MC
builders (text kept bug-compatible).

Stub encoding invariants (QEMU-found): x86-64 `movaps` store is
`0F 29` (load `0F 28`); XMM save offsets past disp8 need disp32 REX
forms; XMM frame loads `movdqu`/`movsd` (`F2 0F 6E` is not a 16B load);
entry stack args `[rbp+16+8m]`; `call rel32` PC = next instruction.
AArch64 LDUR/STUR imm9 family ≠ scaled-12 LDR/STR family — mixing
silently loads the wrong register; offsets >255 via `sub x10,x29,#off`;
`bl` PC = own address, no LR push, first stack arg `[x29+16]`;
single-register push/pop, not stp/ldp. AArch32: `push {r11,lr}`, GPRs
at `[r11-4..-16]`, VFP d0–d7 `[r11-24..-80]`, stack args
`[r11+8+4m]`, ctx via movw/movt into lr (preserved on entry). RISC-V:
`jal` PC = own address; `addi sp,sp,-D` after `mv s0,sp` or entry
saves overwrite caller stack; D>2047 via `li t0`; RV32 lw/sw +
`fcvt.w.d`, RV64 ld/sd + `fcvt.l.d`. Direct nested calls on RISC-V must
use the `R_RISCV_JAL` relocation, not early-patch: nested functions are
emitted after the enclosing function, so `text_offset` is still 0 and
early-patching jumps to offset 0 (infinite recursion).

## GNU `__int128` (109)

64-bit targets: value = GPR pair (`REG_CLASS_GPR128`, lo in
`assigned_reg`, hi in `assigned_reg_hi`), ops decompose to 64-bit
primitives. AArch64/RISC-V64 allocate real pairs from callee-saved pools
(x19–x28 / s2–s11); spills use two contiguous 8-byte slots. Large-frame
address scratch never collides with value/spill scratch: AArch64 x16
(IP0) reserved, GPR128 spill scratch pairs (x8,x17)/(x15,x18), x15
reserved; RISC-V t5 (x30) reserved, out of allocatable pool and syscall
clobber masks. Arithmetic: x86-64 add/adc, sub/sbb, mulq cross products,
negation `not;add $1;not;adc $0`; AArch64 adds/adc, subs/sbc, umulh,
negs/sbc; RISC-V carry/borrow via sltu, mul/mulhu.

- **Div/mod**: not inlined, not libgcc — ZeroCC-owned
  `zero_rt/core/int128.c` (`zc_udiv128/umod128/sdiv128/smod128`),
  64-bit halves only, C99 truncation, `INT128_MIN/-1` handled; operands
  pass as four halves, result recombined via `MK128`; helper registered
  for AOT, JIT resolves via dlsym. Checked overflow with a 128-bit
  operand/result (GNU builtins, C23 `ckd_*`, x86-64 SysV) calls
  `zc_checked_overflow128`: independent operand signedness, exact
  sign/magnitude in ≤8 32-bit words, wrapped result written, no signed
  overflow; ships in `zero_rt.a` + bundled `libzerort.a` (884).
- **Return**: lo in VREG_0, hi in VREG_2 (rdx/x1/a1); post-call copy
  windows protect both as hardware intervals. **Arguments** (110): two
  consecutive integer-arg units, may straddle register window/stack,
  stack pair in argument order; caller width-normalizes
  (ZEXT64_128/SEXT64_128/TRUNC128_64), records two entries (`HI128`
  splits hi); callee reuses the 16-byte struct chunk pattern; 128-bit
  params disable frameless promotion. Parser: 128-bit base names
  excluded from the K&R bare-name scan and mapped via
  `zc_name_int128_kind` (not default int64). Function-pointer types
  carry `TYPE_KIND_INT128` compatibility; the inliner preserves the
  high half (`param_is_128[8]`, width normalization,
  `last_expr_is_128`, `MOV128` return; 128-bit scalar returns
  inlining-eligible).
- **32-bit targets** (716): no GPR128 pair emitters (AArch32 slots NULL;
  RV32 must not inherit RV64 encodings) — address-form: temp holds the
  address of a 16-byte object, `wide32.c` `zc_w32_i128_*` helpers work
  on four words (16-bit-limb multiply, shifts, compares, negation,
  assign/compound, member/array/deref, truncation, correctly rounded
  float/double conversion with jam sticky bits). By-value ABI (765):
  no GCC type to match — internal convention, one hidden-pointer unit
  per argument, hidden sret return; narrow/FP conversions via wide32
  helpers; `va_arg` reads the hidden-pointer word (64-bit materializes
  both chunks with MK128); AArch32 group/trampoline counts one core
  word. FP→`__int128` (769): full range via `zc_fp_bits_to_i128`
  (truncating, saturates out-of-range, NaN→0) at every conversion site
  through `zc_emit_fp_to_i128`; compound assignment with FP RHS follows
  usual conversions. Div/mod (809): `zc_divmod128_w32` address-form,
  same truncation/`INT128_MIN/-1`/div-by-zero (quotient all-ones,
  remainder dividend) semantics. Vector lane div/mod (879): lane
  addresses to the same helper, result written in-lane; brace init
  copies four words/lane; broadcasts extend to address form first.
  Residual: RV32 has no 128-bit pair pool.
- Text-AOT fixes (151b): x86 `mul128_mixed` opcode `0xF7` not `0xFF`
  (`jmp *%reg`); call FP spill reloads check `phys_reg == -1` in all
  three text emitters; RISC-V text cmp is a no-op recording operands in
  `cmp_src1/2`, cond-set/branch emit slt/sltu/beq/bne/blt/bge directly
  (the old sub+mv sequence clobbered operands when spilled).
- Gate: `make test-isa128` (counts quoted in older entries — 96/96,
  144/144, 168/168 — are from different dates; recount before quoting).

## RV32 64-bit arithmetic (`REG_CLASS_GPR64`, 170)

`long long` = (lo,hi) 32-bit pair, mirroring GPR128 allocation
(adjacent callee-saved s1, s2–s11; 8-byte spill slot lo/hi at +0/+4;
`TR_POOL_COUNT = 8*256`). Scratch: t0/t5 carry/shift, t2 reserved
unallocatable (third multiply/scratch). Ops: ADD64/SUB64 with sltu
carry/borrow, MUL64 cross terms, bitwise/NEG64, SHL/SHR/SAR64 3-way
branch (<32, 32–63, ≥64) alias-safe, CMP64 predicates, MOV64_IMM,
LOAD64/STORE64 alias-safe ordering. Frontend intercepts binops,
assignments, initializers, identifier loads; constants normalized via
`zc_operand_to64`. Design: [rv32-i64-roadmap](./rv32-i64-roadmap.md).

## GNU `__float128` (112)

16-byte/16-aligned type on the `long double` object model: value rides
the 64-bit double model in the low 8 bytes, top 8 bytes zeroed for a
deterministic object; **true binary128 arithmetic is not implemented**
(deliberate v1 — FP pipeline and register ABI are 64-bit throughout).
Values exactly representable in double match true binary128. Type
plumbing: `zero_cc_type_float128()` (tag TYPE_DOUBLE, size/align 16,
`is_float128` mirrored through TypeInfo/JIT bridges/layout/store
paths); name recognized in all type-specifier/cast/return/parameter/
member positions (K&R-shape exclusion as for `__int128`). ABI: FP
register stream like `double` (xmm/d/fa), callee reads low 8 bytes;
containing structs follow struct ABI. Found by this work: raw MC
`OP_CALL` FP args past a fixed 64-entry side table passed garbage —
now falls back to in-stream `OP_CALL_ARG` reload temps, `call_idx`
advances unconditionally.

## GPU boundary (`zero_gpu` repository)

GPU compilation is a separate project, not a ZeroCC backend: PTX
(infinite virtual registers, driver allocates) and SPIR-V (pure SSA)
have no physical regalloc/stack frames; GPUs need typed address spaces
(`__global/__shared/__constant/__private`), SIMT warp execution with
barriers, and non-ELF outputs — forcing them through the CPU pipeline
means bypassing regalloc, frames, and the linker. `zero_gpu` emits
`.spv`/`.ptx`, exports C header arrays or embedded binaries, and
ZeroCC compiles/links those into the host binary (`--zerocc-link`).

## Target refactoring roadmap (status notes)

Original motivation: 80+ `if (c->isa == ...)` checks across lowering,
asm emitter, regalloc, linker. Phases: (1) `TargetTraits`/`TargetConfig`
struct (ptr/word size, stack align, red zone, flags register, ret/sret
registers, `sret_consumes_arg0`, ELF machine/class, DWARF reloc types)
replacing scattered ternaries; (2) table-driven regalloc config
(`ISARegInfo`: counts, allocatable/callee-saved masks, scratch
reservations as data); (3) ABI lowering hooks
(`classify_arg`/`classify_return`) out of `lowering/call.c`/`varargs.c`;
(4) `TargetLinkerOps` (machine, flags, text base, `apply_reloc`,
`write_plt_entry`) so `linker.c` is a universal ELF engine; (5)
baremetal support (`TargetOS`, LMA/VMA linker scripts,
`zero_rt_baremetal.a` crt0/vector table, reduced register sets).
Decoupled ABI/traits and modular linker/ASM hooks landed in 214/217
(below); treat remaining phase text as direction, not current state —
e.g. AArch32 is long since a full backend, not "in progress".

### SVE/SVE2 (203; tranches 578/580)

Flags `-msve/-msve2` (+`__ARM_FEATURE_SVE[2]`). `-msve` prints one
`-Wsve-fallback` warning per process (silence `-Wno-sve-fallback`);
note the warning text predates the 315 hardware P-register path —
`tools/verify/sve_qemu.sh` builds each test twice (emulation default,
`-msve` hardware) at VL 128/256/512 under qemu-user. Predicate model
(315, `-msve` only): `svbool_t` is a 64-byte frame slot; definitions
build in P1 (compares P2), store via `OP_SVE_PSTORE`, consumers reload
via `OP_SVE_PLOAD`, P0 stays all-true for internal transfers;
`Instr.cond` carries predicate numbers (low nibble governing, high
result). Without `-msve`, `svbool_t` is a 64-bit lane mask and
emulation computes per lane in a fixed 512-bit model (also the
x86-64/JIT fallback). `OP_SVE_CNT` dest is `REG_CLASS_GPR`.

`<arm_sve.h>`: 97 → 812 (578) → 1,540 names (580), validated against
clang 23's surface: cnt/ptrue (+`_pat`, runtime pattern resolved
scalarly), full svwhile family (gt/ge/hi/hs as NOT of le/lt/ls/lo under
all-true P0, no SVE2 dependency), ld1/st1, sel, dup forms, predicated
add/sub/mul/div + and/orr/eor/bic in `_z/_m/_x` and scalar `_n` at every
width, full compare family (lt/le swap to gt/ge), predicate logic,
reductions (s64 sum via `uaddv` — no `saddv.d`), 90 reinterpret pairs,
SVE2 sqadd/sqsub; 580 adds shifts (≥width saturates), max/min (+`nm`
NaN-returns-number; plain float propagates NaN, ±0 by bit AND/OR in
emulation), mla/mls/mad/msb (mad/msb `_m` inactive lanes keep op1 via
governing-predicate select), abs/neg, cls/clz/cnt, mulh, rev. Opcodes
`OP_SVE_BIC/SEL/UMAXV/UMINV/SHIFT/MINMAX/MLA/UNARY/MULH/REV` wired
through class/name/signature tables, verifier, live ranges, both
AArch64 twins; predicated binary ops copy Zn→Zd first (destructive
forms). Exclusions: ext/splice/compact, extending/truncating/ldff1/
ldnt/stnt/gather/scatter memory, conversions + SVE2 dot/saturating/
pairwise/widening/narrowing, f16/bf16/poly, struct-returning
`svld2/3/4`/`svst2/3/4`, SME. Divergences: float max/min reduction NaN
semantics hardware vs emulation; 32-bit `svwhile*` overflow wrap not
emulated; float mla-family emulation unfused (double rounding) vs
hardware fmla; emulation `svrev`/`svcnt*` consistent within the 512-bit
model.

### RVV 1.0 (204; tranche 582)

Flags `-mrvv`, `-march=rv64gcv/rv32gcv` (`__riscv_v_intrinsic`
1000000, `__riscv_vector` 1). `-mzvfhmin`/`-march=..._zvfhmin` opts
into Zvfhmin converts without implying V (693); `-march=` parsing is
token-wise (base letters, then whole `_`/`+` tokens — plain `rv64gc`
no longer enables RVV by substring); text output using converts needs
`-march=...+zvfhmin`, system-link pipeline picks the march from flags.
Header 102 → 601 names (582). Slot model: m1 = 16B, m2/m4/m8 =
32/64/128B, mf2/mf4/mf8 = 8/4/2B (≥1 lane at VLEN 128). `vsetvli` LMUL
encoded for real both twins; group ops run as m1 hardware chunks after
resetting vtype to the full m1 slot (ambient group vsetvli would make
chunk loads unaligned group ops); fractional/masked/widening/narrowing
lower to scalar lane IR everywhere. Mask slots packed bits on RVV
targets, byte-per-lane in emulation. `OP_RVV_VSETVLI` carries
`IR_OPF_KWRITE` so DCE/LICM keep configs with dead results. Excluded:
masked/group strided+indexed, widening MAC, segment ld/st, f16/bf16,
mask logical/popcount. Header covers vsetvl, unit/strided/indexed
ld/st, arith/bitwise/compare/reduction/broadcast/extract families;
scalar/lane simulation fallback off-RVV (incl. gather/scatter).
Generic fixed 128-bit builtins require an RV64 vector opt-in to use the
backend's hardware emitters. On RV64GC, the generic unaligned copy
loads every byte before storing any; copies preserve value semantics even
when source bytes alias the destination. The `a0`/`a1` fixed-vector
return and explicit RVV/Zvfhmin paths are unchanged (1207).
Invariants: store opcodes treat `temp_dest` as vector USE, not def;
default `vsetivli` insertion before vector ops, bypassed under
`c->rvv_dynamic_vl`; scalar converts NaN-box (`fcvt.s.d` before
`vfmv.v.f`, `fcvt.d.s` on extract). The esz=2 `vfmv.v.f` narrowing
goes through the backend FP scratch f15/fa5 (`fp_scratch_reg1`,
excluded from allocation), never in place on the source register —
in-place narrowing clobbered a live f64 source (1394, outside
PR #2); both emitters, gate rejects same-register fcvt pairs.
Sprint 1418 invariants: indexed gather/scatter `OP_RVV_VLUXEI/VSUXEI`
imm is the esz code (explicit-intrinsic contract), bit 4 marks
element indices the emitter scales to byte offsets with `vsll.vi`
on reserved v31 (the auto-vectorizer previously passed elem_size
bytes = vluxei64 under e32, SIGILL, and never scaled indices);
`OP_VXORPS` zero idiom (dst==src1==src2) and scalable-accumulator
`OP_V128_HADD` (imm bit 4) run at VLMAX (`vsetvli t5, zero`), not
the 4-lane default / ambient tail vl, so upper lanes are zeroed /
reduced at VLEN > 128; `OP_V128_LOAD/STORE_STRIDED` imm64 is
element size in bytes and maps to the esz code (vlse8/vlse16 for
byte/short, not e32 lanes). Header family gaps remain (outside the
1418 claim touch): shifts, vmin/vmax, vcpop/vfirst, vid, vrgather,
vslide, vfcvt, vredmin/max/and/or/xor, vsadd, vaadd, vmulh, vnot/
vneg, vfsqrt/vfabs/vfneg, vfmin/vfmax, vx/vf operand forms,
vdivu/vrem, vmv_s_x/vfmv_s_f.

## Adding a new ISA — 10-phase checklist

1. **Target/CLI**: `ISA_<NAME>` enum (`isa_backend.h`), ELF machine IDs
   (`elf_emitter.h`, `elf_writer.h`), `--target` parsing, bitness,
   relocations, runtime lib name, target macros (`main.c`), registry
   dispatch (`backend_registry.c`).
2. **ABI/regpool**: register count, arg/return/FP/SP registers
   (`TargetRegDesc`), callee/caller-saved sets, scratch reservations,
   type sizes (`types/registry.h`), alignment/bitfield/literal rules.
3. **MC encoder + vtable**: `src/zero_cc/isa/<name>/` encoders +
   `ZeroCCISABackend` callbacks (prologue/epilogue/mov/load/store/
   binop/cmp/branch/call/ret/atomics) in the matching capability
   groups; Makefile objects.
4. **Text emitter**: `<name>_asm.c`, register names; verify with cross
   assembler.
5. **ELF objects**: header fields/flags, relocation types; validate
   with `readelf -h -r -s`.
6. **Own linker**: accept `EM_<NAME>` in `elf_reader.c`; text/data
   bases, relocation dispatch with overflow checks (`linker.c` or
   `targets/<name>.c`).
7. **Runtime**: Linux syscalls (`zero_rt/rt_os.h`, `linux/os.c`) or
   baremetal crt0/vector table/UART; build `zero_rt_<name>.a`.
8. **Dynamic loading** (hosted): library search paths,
   `zc_apply_reloc_<name>` (JUMP_SLOT/GLOB_DAT/RELATIVE) in
   `zero_rt/dlfcn/dynlink.c`.
9. **DWARF**: pointer size, register-number map, CFI unwinding
   (`dwarf.c`).
10. **Gates**: musl-cross setup (`setup_musl_cross.sh`), QEMU
    differential battery (`make test-isa-qemu`), -O0..-O3 across JIT,
    AOT+system linker, AOT+own linker.

## Decoupled traits, linker ops, ASM hooks (214/217)

- `TargetRegDesc` (`target_traits.h`): `num_fp_regs`,
  `fp_scratch_reg1/2`, `initial_used_callee_saved_mask` per target —
  replaces hardcoded scratch macros and CSR masks (e.g. AArch32 r8–r10
  frame-scratch reservation; r9 added 602).
- `zero_cc_abi_type_uses_sret(c, type)` (`abi_classify.h`) replaces
  hardcoded size checks, querying `classify_return` per target;
  incoming sret save via `traits->sret_consumes_arg0`/`sret_gpr`.
  (214's threshold list — 16B x86-64/AArch64/RV64, 8B RV32, 4B AArch32 —
  conflicts with the AArch32 16B struct limit / 8B aggregate threshold
  above; verify against `classify_return` before quoting the 4B figure.)
- `emit_variadic_setup` hook: `va_start` stream init extracted from
  `lowering/varargs.c` (`generic_` and `aarch32_` implementations).
- `TargetLinkerOps` hooks `reserve_thunks` / `precollect_pcrel`
  (`linker_reloc.h`): x86-64 far-rel32 thunk reservation + PIE
  `.rela.dyn` sizing, RISC-V PCREL_HI20 pre-collection; no hardcoded
  `L->machine` branches in layout/dispatch.
- ASM hooks `emit_load/store_sized_asm`, `emit_test_zero_asm`,
  `emit_cmp_regs_asm` on all five targets; `asm_emitter.c` delegates to
  `BE(c)->emit_*_asm`. Extension vtable structs live in
  `isa_backend_simd128.h`/`_simd256.h`/`_avx512.h`/`_sve.h`/`_rvv.h`/
  `_int128.h`; dereferencing an extension member requires its header
  (369). `OP_LNOT` text case mirrors MC: record zero-test state, emit
  `emit_test_zero_asm` (non-RISC-V), `emit_cond_set_asm(CC_EQ)` — no
  x86 text on other targets, no stale compare state (473; no frontend
  path emits OP_LNOT today). RV32/RV64 raw narrow loads are `lbu`/`lhu`
  per the IR zero-extension contract; signed reads use explicit
  `OP_SEXT8/16` (484).

## Thumb-2 (`-mthumb`, 275)

Thumb is an encoding choice, not a Cortex-M profile: the output still uses VFP
and ARMv7 instructions. See [target-model](./target-model.md) for what runs where.

`-mthumb`/`-marm`, auto-detected on cortex-m/armv7-m/armv6-m/armv7e-m/
thumb (`c->is_thumb`). Text: `.syntax unified`, `.thumb`, `.thumb_func`
per function; ELF function symbols carry bit 0. Thumb-2 prologue
`push {r11,lr}`, epilogue `pop {r11,pc}`/`bx lr`, Cortex-M ISR returns;
IT blocks for conditional ops; MC encoders emit 16/32-bit Thumb-2 by
`is_thumb`. Relocs `R_ARM_THM_CALL` (10), `THM_MOVW_ABS_NC` (47),
`THM_MOVT_ABS` (48), `THM_JUMP24` (30); `linker_stub_arm` emits `blx`
for ARM→Thumb interworking when `main_vma & 1`. Gate:
`tools/verify/baremetal_test.py` (entry `0x8000001`, Flash LMA, RAM
VMA, MMIO UART).

Sprint 1407 (hosted Thumb): most shared AArch32 emitters build A32
instruction words. In Thumb mode `arm32_emit_u32` translates each word
(`aarch32_emit_as_thumb`; unknown forms are a hard compile error, and a
new emitter must never write raw A32 words to the text buffer). Rules the
translation depends on: conditional non-branches become `IT` blocks;
conditional branches are placeholders patched by label (never hard-code a
branch offset); moves must not use 16-bit `MOVS` (flags stay live across
them); `BFC` on a copy replaces `BIC` into SP; text is only halfword
aligned, so direct branches to emitted code compute Thumb offsets;
`&&label` values have bit 0 clear and computed goto uses `MOV pc`;
`R_ARM_THM_CALL` placeholders carry addend -4. The `thumb` column of
`tools/verify/isa_qemu_diff.py` is the run gate.

## RV32 soft-float runtime (276)

These are runtime routines only. The compiler does not call them for plain
`float`/`double` arithmetic and cannot generate `ilp32` code.

`zero_rt/core/soft_float.c`: full binary32/binary64 libgcc surface
(add/sub/mul/div/neg, extend/trunc, fix/float si/di signed+unsigned,
comparisons incl. unord), round-to-nearest-even with guard/round/
sticky, restoring division (27/56-bit) avoiding 64-bit div helpers.
Built into `zero_rt_riscv32.a` and `zero_rt_baremetal_rv32.a`. Gate:
2,512 vectors (subnormals, NaNs, infinities, zeroes) native +
qemu-riscv32.

## AVX-512 gate & coverage extensions (277/278+)

Gate `make test-avx512` (`tools/verify/avx512_diff.py`): QEMU TCG has
no AVX-512, so it diffs `objdump -d` of the raw EVEX object against
GNU-as assembly of the `-S` output (EVEX lines only), rejects `(bad)`
decodes, enforces a mnemonic coverage floor (72 required at 277; 183
distinct EVEX/mask mnemonics observed at 286, 96/96 runs = 24 tests ×
4 -O levels — floor and observed count are different numbers). On a
host with real AVX-512F it also executes vs gcc-15. Hosts without
AVX512-FP16 skip FP16 execution; encoding diff still runs.

Coverage beyond 200–205, all with bit-exact scalar/C fallback off-AVX-512
unless noted hardware-only:

| Area | Rules |
| --- | --- |
| Min/max, permute (277/278) | vpmin/max s/u d/q, vpermd/vpermps (`vvvv`=index, `rm`=data), vmin/max ps/pd. Fallback `zc_simd_emul_minmax32` (sign-mask trick), permute index &15. |
| Unary (278) | vpconflictd/q, vpexpandd/q (reg=dst), vpcompressd/q (reg=src) via `x86_emit_v512_unop[_asm]`; masked/zeroing forms; dynamic lane indexing via runtime temps. |
| VL masked int | `OP_V128/256_MASK_PINT`: padd/psub/pmull, pand/por/pxor/pandn, min/max/abs epi32/64 (52 intrinsics) + epi8/16 under BW+VL (imm bits 0x40/0x80; kmovw/kmovd by lane count). ALU+element size pack in `imm`, mask mode in `cond` (1 merge, 2 zeroing). `vpmullq` needs DQ. |
| VL compares/blends | `OP_V128/256_CMP_MASK` vpcmpd/q/ud/uq → k1, kmovw out; gated forms AND masks in C. `OP_V128/256_BLEND` vpblendmd/q. |
| VL masked ld/st | `OP_V128/256_MASK_LOAD/STORE`: vmovups/upd or vmovdqu32/64 {k1}/{k1}{z}; disp8 scales by vector width; stores side-effecting in DCE/ADCE/GVN/loop passes. |
| VL FP + broadcast (286) | `OP_V128/256_MASK_{ADD,SUB,MUL,DIV}PS/PD`, `OP_V128/256_*_BCAST`; L′L 00/01; `emit_vl_mask_arith`/`emit_vl_bcast_arith`; `{1to4/8/2}` decorators. |
| Shifts/convert/reduce | Hardware-only `OP_V512_PS{LL,RL,RA}V{D,Q}` (count ≥ width → 0/sign-fill), CVTDQ2PS/CVTPS2DQ/CVTTPS2DQ, SQRTPS/PD, PABSD/Q via table-driven `hwops512` lowering; header selects builtin under `__AVX512F__`, C lane loop otherwise. Immediate shifts = broadcast count. `_mm512_reduce_*` pure header halving tree (GCC order). |
| SysV vector ABI | `__m128` XMM0-5/return XMM0; `__m256` whole YMM (same stream)/YMM0 under `-mavx`; `__m512` whole ZMM/ZMM0 under `-mavx512f`. Width codes `ZC_FPSLOT_V128/V256/V512` in `call_fp_spills` bits 24+; callee `OP_PARAM_SAVE_FP` cond 2/3/4. Per-function `fn_dirty_upper`: `vzeroupper` before calls passing no YMM/ZMM arg and at epilogue unless returning YMM0/ZMM0; calls past the 2048-entry side table left alone. |
| VNNI/VPOPCNTDQ | `OP_V512_DPBUSD[S]/DPWSSD[S]` accumulating (dst preloaded from acc in every mask mode); popcntd/q unary. Real instructions only under `__AVX512VNNI__`/`__AVX512VPOPCNTDQ__`, else C loop. Driver parses `-m[no-]avx512{vnni,vpopcntdq,vbmi,vbmi2,bf16,fp16}` into `avx512_ext`. |
| VBMI/VBMI2 | Hardware-only vpermb, vpmultishiftqb (src1=index/control, src2=data); vexpandb/w, vcompressb/w (reg=src), vpermi2b (accumulating). `OP_KMOVW_TO_K1` width in `imm` (kmovw/d/q) selected by element size. Residual: vpermt2b — `_mm512_mask_permutex2var_epi8` keeps a C blend. |
| BF16 | vdpbf16ps accumulate, vcvtne2ps2bf16 (src1→high, src2→low), vcvtneps2bf16 (zmm in, ymm out, upper zeroed). `__m512bh` modelled as 32×int16. IFMA (661): `-mavx512ifma`, unmasked `_mm512_madd52lo_epu64` only (`vpmadd52luq` both twins); high-half/mask/VL out of tranche; fixture executes only on IFMA hosts. |
| FP16 packed | `OP_V512_{ADD,SUB,MUL,DIV,MIN,MAX,SQRT}PH`, FMADD231PH (accumulator) via MAP5/MAP6 EVEX (`x86_evex_ex` 3-bit map); halves as int16 patterns (`__m512h`). Conversions cvtps2phx/cvtph2psx/cvtw2ph/cvtph2w/cvttph2w; mask forms are per-lane merges; fallback saturates to 0x8000 like hardware. `vcmpph` = `OP_V512_CMP_MASK` cmp_type 6, kmovd out; 10 common predicates in hardware, rest software. |
| FP16 scalar | `_Float16` conversions via `zc_emit_cvth2d/cvtd2h`, `OP_CVTSI2SD/CVTTSD2SI` imm==1; x86-64 vcvtph2ps+cvtss2sd widen, AArch64 native FCVT, narrowing/AArch32/RISC-V via `__truncdfhf2`/`__extendhfdf2` (single-rounding, sNaN preserved). `OP_PARAM_SAVE_FP` cond 5 = low 16 bits to 2-byte slot (pextrw/str h/vmov+strh/fmv.x+sh). `_sh` ops: header C fallback on lane 0; EVEX scalar forms `OP_V512_*SH` L′L=0 (bits 127:16 from src1), FMA132SH accumulator, cvt ss/sd↔sh, vcmpsh cmp_type 7 (predicates 0-7/13/14), vcomish + GPR converts via lane 0 + r11; embedded rounding `_rnd` rc 0-3 in `cond` bits, EVEX.b=1 L′L=rc, SAE-only forms forward to plain op, round forms only under `__AVX512FP16__`. Complex: vfmaddcph/vfcmaddcph/vfmulcph/vfcmulcph, lane = complex pair, conjugate second operand for fc*/cmul; dst-aliasing-source computes in reserved zmm31 (allocates zmm0-15 only) because hardware #UDs; fallback double math, single rounding. |
| SVE predicate fixes (313–317) | Emitters honor pd/pg (P0–P7), MC and text cmp agree on pg (lowering still passes 0); predicate-logic builtins compute `pg & (a OP b)` via P1/P2/P3→P4 AND/ORR/EOR/NOT before STR, no new opcode; LD1H/ST1H words and cmp size-bit encodings corrected. |

Residuals as recorded: gather/scatter with k-masks and rounding
`{sae}` (outside the FP16 `_rnd` forms) not implemented; the old
"zmm16–31 unreachable" note is superseded by the high-register work —
lowerings rarely allocate regs 16–30, so it stays latent. Call side
tables (`call_fp_spills`, counts, ranges) are filled in call order and
consumed by OP_CALL index: any pass inserting/removing/duplicating a
call must keep them in step (`loop_idiom` does).

**AArch64 short-vector records (Sprint 1413).** A record of one to four 8-byte or
16-byte vectors is a homogeneous aggregate (`a64_var_hfa.h`): one SIMD register per
member. Vector leaves never group with scalar floating leaves. Nested-function stubs
rebuild the object and still apply the even-register pair rule to 16-byte records.
In variadic functions a plain 8- or 16-byte vector, named or not, takes one SIMD
register the same way (Sprint 1415).
Nested-function stubs treat a plain vector as a one-member aggregate, reading it from the
SIMD register and handing the nested function its internal GPR image (Sprint 1416).

## Large by-value argument as the only argument (Sprint 1533)

The x86-64 machine-code emitter (`mc/call.c`) pushes a by-value record over
256 bytes (more than 32 chunks) as a stack range that has no `OP_CALL_ARG` of
its own. The range count must therefore raise `n_stack` whether or not the call
has other arguments; before 1533 a lone large record was never pushed and the
callee read garbage at every `-O` level (`-S` output was correct). Guard:
`test/jit/abi_large_struct_only_stack_arg.c`.

## Built-in `<elf.h>` (Sprint 1537)

The built-in `<elf.h>` is the vendored musl header with comments removed,
embedded from `core/virtual_headers_elf.def`. Regenerate it with
`tools/toolchain/gen_virtual_elf_h.py` (`--check` reports a stale copy); do not
edit the `.def` by hand. Guard: `test/jit/elf_h_constants.c`.

## Built-in `<setjmp.h>` signal-mask pair (Sprint 1542)

`setjmp`/`longjmp` stay `__builtin_setjmp`. `sigsetjmp` maps to libc's
`__sigsetjmp` (glibc and musl) and `siglongjmp` is libc's, so the signal mask
is saved and restored by libc. `ir/lowering/builtins/jump.c` marks any caller of
a libc returns-twice name like a `__builtin_setjmp` function, which keeps
automatics and call-spanning temps on the stack. Guard:
`test/jit/sigsetjmp_mask.c`.

## Related concepts

[Root index](./index.md) · [RV32 i64 roadmap](./rv32-i64-roadmap.md) ·
[System V AMD64 ABI](./abi-sysv-x86_64.md) ·
[IR & regalloc](./ir-and-regalloc.md) ·
[Optimization passes](./optimization-passes.md)

## Thread clone (`__zerocc_clone`)
Every Linux backend, AArch32 included (1398), moves the five arguments into
the kernel's registers, issues `clone`, and in the child calls `fn(arg)` from
the new stack and exits. The raw syscall emitter cannot stand in for it.
Known gap: AArch32 `-mthumb -c` objects are broken independently of this.

## Atomic compound assignment & CAS (539; complex 569/574)

Narrow read-modify-write and CAS (1392): the emitters return the old
value zero-extended, and lowering re-extends it to the object's type
(also for 32-bit words on RV64, where `lr.w`/`amo.w` sign-extend) and
normalizes the compare value to match. x86-64, AArch64 and AArch32 use
byte/half instructions; RISC-V base A has none, so `ir_emit_atomic_*`
loops a word CAS over the containing aligned word
(`zc_atomic_riscv_subword`). AArch32 loops copy operands in order,
reload overwritten ones from the pushed frame and leave r12 intact.
x86-64 bitwise fetch ops snapshot through a saved scratch when the
destination also holds the address or operand.

`++`/`--` on any scalar `_Atomic` lvalue lowers as compound add/subtract
by one (`zc_incdec_atomic`, 1396). x86-64 `xadd`/`xchg` work on a copy so
the IR's source register survives. On AArch32 and
RV32, width-8 operations call zero_rt `__zc_atomic64_{rmw,cas}` (1402,
`wide32.c`): `__kuser_cmpxchg64` on ARM Linux, which is atomic against
gcc-built code, and the lock pool on RV32 and bare metal. Plain reads
and assignments of those objects use the same helpers (1406).

Scalar `_Atomic` compound assignment (all ops) is a hardware RMW on all
five targets, both twins (`zc_assign_atomic_compound`, intercepted at
the top of `lower_expr_assign`): integer/pointer `+=`/`-=` (non-`_Bool`,
non-RISC-V-narrow) is `OP_ATOMIC_XADD` on a copied delta; everything
else is an IR CAS loop (load, compute, `OP_ATOMIC_CMPXCHG`, retry),
seq_cst. Coverage: integer/`_Bool`/enum/pointer/float/double LHS,
widths 1/2/4/8, global/member/deref/index/local, address evaluated
once, pointer scaling, narrow masking+extension, `_Bool` normalization
(excluded from fetch-add), float/double bitcast through a fixed 16-byte
frame slot (never alloca), RISC-V sub-word via masked containing-word
CAS. Exclusions: 64-bit atomics on 32-bit targets (plain lowering),
bitfield/decimal/long-double/float128/struct LHS, scalar LHS with
complex RHS.

Complex: `_Atomic _Complex float` compound is a width-8 whole-object
CAS loop on 64-bit targets (x86-64 `lock cmpxchgq`, AArch64 ldxr/stxr
loop, RV64 lr.d/sc.d; address/RHS evaluate once, each retry recomputes
from actual old bits, result is the LHS address) (569).
`_Complex double`/`long double` compound is atomic on 64-bit targets
(574, closing the 569/539 remainder): double via width-16
`OP_ATOMIC_CMPXCHG` (GPR128 temps, expected temp in `imm64`,
`emit_atomic_cmpxchg128` hooks) — x86-64 `lock cmpxchg16b` with fixed
rdx:rax/rcx:rbx saved/restored around it (retry temps may live in
rbx/rcx; VREG intervals alone don't stop the allocator there);
AArch64 `ldaxp`/`stlxp` (baseline, `casp` is LSE) with actual
normalized to x8/x11 so no stack traffic sits between the exclusive
pair (an intervening `ldp` clears the monitor). RV64 double and long
double everywhere use the zero_rt hashed spinlock pool (64 locks,
exchange-acquire/store-release). Whole-object alignment (524) must
apply on the global-declaration type path or cmpxchg16b faults.
AArch64 scalar CAS is seq-cst `ldaxr`/`stlxr` both twins. Plain
reads/assignment and `__atomic_load_n/store_n/exchange_n`/CAS on
16/32-byte complex pointees route whole-object through the same
mechanism (579; lock-pool CAS compares value halves only). 32-bit
targets keep plain lowering. Semantic passes skip argument-count
validation for the four libatomic stub names (581).

Generic atomics: x86-64 128-bit integer `__atomic_load/store` operate
on all 16 bytes (889): SysV checks CPU/OS AVX support for VEX.128
`vmovdqa` (object aligned, buffer may not be) with seq-cst fences; CX16
without usable AVX uses locked `cmpxchg16b` (load needs writable
memory, as libatomic); no-CX16 SysV fallback is the ZeroCC lock pool
(no cross-runtime atomicity with libatomic's locks); Win64 keeps inline
CX16. 32/64-byte struct/vector load/store/exchange/CAS lower to
byte-buffer calls into one zero_rt instance on x86-64 SysV, AArch64,
RV32/RV64, C11 wrappers preserving address-form results (909);
AArch32/Win64 retain the source diagnostic (908); direct `_Atomic`
aggregate assignment/read, `_n` aggregate ops, other widths, non-ELF
delivery are outside that slice. AArch64 raw `OP_MFENCE` encodes
`dmb ish` (`0xd5033bbf`).

CAS backend invariants:

- Expected operand rides in `imm64`, outside generic spill reloads;
  spilled expected reloads into a preserved reserved register: RAX
  (x86-64, addr/desired aliases guarded to r10/r11), x17 (AArch64,
  guards x15/x18, status w16), r8 (AArch32), t4 (RISC-V, guard t6,
  status t5). Live-range analysis reserves RAX at
  `OP_ATOMIC_CMPXCHG[_BOOL]` (implicit read/write, like div/mod).
- AArch64 size field encodes width (1/2-byte ops were silently word
  ops); or/and/xor are ldaxr/op/stlxr retry loops; alias guards copy
  dst-aliased operands to distinct reserved registers (ldxr into dst
  clobbers operands sharing it; status must not hold a guarded operand
  across retry).
- AArch32 MC atomics are ldrex/strex retry loops with `dmb ish`,
  widths 1/2/4, ARM and Thumb-2; private working set
  {r0,r1,r2,r3,r9,r12} pushed (r9/r12 are allocatable), operands copied
  in, result moved to dst after pops. Word CAS (922 ARM, 939 Thumb GNU
  text): sources already overwritten by a working-register move are
  copied from their saved slot; observed value/boolean result replaces
  the destination slot before restore (boolean decided against the
  original expected; Thumb uses `ite eq`); DMBs and retry retained;
  narrow/wide/raw paths unchanged by 939. (The older note that Thumb
  execution was broken pre-existing predates the 939 Thumb GNU-text CI
  check running both word fixtures -O0..-O3 vs a GCC Thumb control —
  recheck before quoting either.)
- Text twin is the `emit_atomic_asm` hook dispatched before
  `OP_VLA_ALLOC`. Float/double atomic builtins bitcast through a frame
  slot and stamp the result type tag explicitly.
- Gate: `test/jit/atomic_compound_rmw.c` (value shapes + exact
  contention totals 8×200k `long long +=` = 1,600,000; 8×50k member
  int/uchar/double), `atomic_complex_compound_rmw.c`,
  `test/isa_qemu/70_atomic_complex128.c`, `155/156_a32_word_cas*.c`.

Scratch discipline (569, AArch32): far-offset addressing holds the
offset in the destination register both twins — r12 is `scratch_reg1`
where a spilled operand may sit, so helpers must not use r12/r9 as
hidden scratch for an operand that can live there. Indirect call target
lives in r12 across argument setup; spilled-argument reloads use lr
(prologue-saved), not r12. Large-offset (>4095) stores preserve their offset scratch with push/pop (Sprint 999: the scratch held the other half of a spilled 64-bit pair, corrupting its high word in call-dense frames; regression `test/isa_qemu/165_a32_call_dense_pair.c`). `__builtin_*_overflow` with `__int128` uses the exact wide helper (`zc_checked_overflow128`) on every ISA (Sprint 1001; was x86-64 only, garbage elsewhere; ILP32 marshals by word copy). ILP32 `_Atomic long long` locals: the declaration parser consumes the full specifier sequence after `_Atomic` (Sprint 1000; before, the local silently got 32-bit `long`), and 64-bit atomic inc/dec pair load/add/stores instead of width-8 `OP_ATOMIC_XADD` (no pair result; rv32 has no amo.d). `-S` call emission uses AAPCS-VFP back-fill
placement (`cur_call_meta` kinds/offsets, `abi32_assign`, `flds s<n>`
from the low 4 bytes); legacy sequential d0..d7 only for untagged FP
streams. RV32/RV64 text prologue saves ra/s0 via a temporary base when
the frame exceeds 12-bit offsets, installing the new s0 after both
saves (924).

## ARMv6-M (Joint 15g)

`armv6m_lower.c` expands supported A32 ALU, single load/store and push/pop
words, plus register shifts, extends and BX/BLX, into ARMv6-M halfwords.
Since Sprint 1640 the AArch32 word sink routes through it when
`tgt.is_v6m` is set (`is_thumb` stays off, so the A32 emitter paths are used). Conditional words branch over
an expansion instead of using IT. Scratch registers are saved on the
stack; when a Thumb instruction implicitly sets flags, APSR is restored
unless the A32 operation itself changes them. Two limits bind the caller:
ARMv6-M faults on unaligned accesses (ARMv7 allows them), and no access may
target memory below SP, where the scratch saves live. Direct branches use
fixed-size slots built on BL, so they clobber LR and need a saved LR.
PC-relative relocations, frame glue, divide and the runtime are
separate integration work.

`make test-armv6m-lower` uses ARM binutils and QEMU user mode to compare
registers, NZCVQ, SP and memory against native A32 instruction semantics. This checks
individual instruction sequences, not compiler output or bare-metal boot.

Wiring: every ARMv6-M function keeps a frame because branch slots use BL.
Symbol addresses load from an inline literal word with `R_ARM_ABS32`; calls
use `R_ARM_THM_CALL`. SDIV, UDIV, UMULL and SMULL become calls to
`__aeabi_idiv`, `__aeabi_uidiv` and `__aeabi_lmul` with other registers and
flags preserved, and the `zc_*` 64-bit helper calls are renamed to their
libgcc equivalents. A word with no lowering is a compile error. `make
test-armv6m-exec` runs compiled programs and a mixed GCC link on an emulated
Cortex-M0.

Backend wiring and operation checks (generated by `tools/verify/backend_matrix.py --write`; do not edit by hand):

<!-- zc-backend-matrix:start -->
Vtable groups wired (not feature support). The `rvv` group can hold shared helpers; a wired group or inherited pointer does not establish that an RVV operation works.

| Backend | core | simd128 | simd256 | avx512 | sve | rvv | int128 |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| x86-64 | yes | yes | yes | yes | — | yes | yes |
| aarch64 | yes | yes | — | — | yes | yes | yes |
| aarch32 | yes | yes | — | — | — | — | yes |
| riscv64 | yes | yes | — | — | — | yes | yes |
| riscv32 | yes | yes | — | — | — | yes | yes |

Operation-level pilot (checks, not run results):

| Profile | Operation | Mode | Required slot | Flag | Evidence checks |
| :--- | :--- | :--- | :--- | :--- | :--- |
| linux-riscv64 | rvv-vsetvli | raw | `rvv.emit_rvv_vsetvli` | `-mrvv` | Structural: Initialized backend probe on host (Built host probe)<br>Codegen: RV64 binary disassembly and emitted assembly (RISC-V binutils)<br>Execution: Linux QEMU user mode, VLEN 128 (QEMU RVV 1.0 and RV64 cross static linker) |
| linux-riscv64 | rvv-vsetvli | text | `rvv.emit_rvv_vsetvli_asm` | `-mrvv` | Structural: Initialized backend probe on host (Built host probe)<br>Codegen: RV64 binary disassembly and emitted assembly (RISC-V binutils)<br>Execution: Linux QEMU user mode, VLEN 128 (QEMU RVV 1.0 and an RVV-capable GNU assembler/static linker) |
<!-- zc-backend-matrix:end -->
- AArch32 argument placement (Sprint 1435): non-VFP composites go by value in core/stack words, including unions, over-aligned records and unnamed arguments. Doubleword alignment comes from the members (`zc_a32_dword_aligned`), not from an aligned attribute on the type. Variadic signatures follow the same rule for named composites (`zc_a32_variadic_record`, 1436), and for 16-byte vectors (1437).

## Register-returned aggregate member access

When a small aggregate returned in two integer registers is spilled for
member access, the second word is placed four bytes after the first on
ILP32 and eight bytes after it on LP64. Results already returned by
address or materialized from floating-point registers do not use this
spill.

## RV32 hosted linking and float ABI (Sprint 1543)

The RV32 backend emits `ilp32d`, so every libc it links must be `ilp32d` too.
A soft-float `ilp32` musl links and returns wrong `float`/`double` results.

- `zc_rv32_musl_prefix` (`driver/driver_sysroot.h`) finds the prefix and
  rejects one whose `lib/crt1.o` is not hard-float. The system-link path passes
  `-mabi=ilp32d`.
- With no `riscv32-linux-gnu-gcc` and no bundled sysroot, `zerocc -o` uses that
  prefix like a sysroot (headers, `crt1.o`, `libc.a`, `libm.a`) with the
  built-in linker, plus `zero_rt_riscv32_support.a` for the `zc_*` helpers.
  Objects that define `_start` skip `crt1.o`. `-nostdlib`, `--sysroot`, linker
  scripts and `-fsanitize=` builds keep the previous behaviour.
- The built-in linker rejects RISC-V inputs whose float ABIs differ.
- `setup_musl_cross.sh --arch riscv32` refuses anything but `-mabi=ilp32d`.

Guard: `tools/verify/rv32_musl_link.py`.
