---
type: Specification
title: System V AMD64 ABI & Struct Calling Conventions (sret)
description: Complete x86-64 System V ABI rules implemented in ZeroCC, including register assignment, by-value struct arguments, and hidden pointer (sret) returns for >16 byte structs.
resource: abi/sysv-x86_64
tags: [abi, x86_64, sret, structs, calling-convention, funcptr]
timestamp: 2027-01-02T00:53:00Z
generated: antigravity-agent
verified: engineering-lead
status: active
---

# System V AMD64 ABI & Struct Calling Conventions (`sret`)

ZeroCC implements the System V AMD64 ABI for x86-64 in JIT and AOT, verified by bidirectional GCC linking (`make test-abi-interop`, Sprint 158 — self-differential testing cannot catch a convention both sides share).

**Sprint 865 nested pool:** opt-in Linux x86-64 SysV AOT nested callback entry pool (`ZC_X86_TRAMP_POOL=1`). Callback is an ordinary code pointer backed by immutable entries, one writable frame-pointer cell per active binding; capacity eight per nested body, ninth traps before returning a pointer; lifetime ends on ordinary return from owner. See [prototype notes](../nested_function_contexts.md) for supported modes/GCC interop.

## 1. Scalar & small-struct conventions

| Class | Registers (in order) | Overflow |
| --- | --- | --- |
| Integer/pointer (≤6) | `%rdi %rsi %rdx %rcx %r8 %r9` | caller stack, pushed right-to-left; callee `16(%rbp)`, `24(%rbp)`, … |
| Floating-point (≤8) | `%xmm0`–`%xmm7` | caller stack |
| Return | `%rax`/`%rdx` (int pair), `%xmm0`/`%xmm1` (SSE), `ST0[:ST1]` (x87) | `sret` hidden pointer (§2) |

- **FP-arg load ordering (OP_CALL):** FP loads (frame slot → `%xmm0..7`, `LoweringState.call_fp_spills[]`) must precede pushes of 7th+ integer args (and odd-count pad): pushes shift `%rsp`, so a later frame-relative load reads wrong bytes and silently mispasses every float (repro: ≥7 int args + float, `test/jit/varargs_float.c`). Both MC (`OP_CALL`, `lowering/mc/mc.c`) and `-S` (`x86_emit_call_asm`, "Handle FP args first") follow this.
- **Variadic `%al` (115m):** set `%al` = FP-register-arg count before `call`; glibc callees save XMM0–7 only if nonzero. MC: `emit_variadic_al_setup`; `-S`: `x86_emit_call_asm` (missing `-S` form printed `0.000000` for `printf("%f", sin(1.0))`).

- **Record arguments never split (Sprint 1301, psABI 3.2.3):** a 9-16B struct/union whose two eightbytes do not both fit the remaining GP/SSE registers goes wholly to the caller stack and takes no register; later arguments still may. `zc_sysv_record_spills` (`ir/lowering/sysv_eightbyte.h`) is asked by caller, callee entry, `va_start`; `va_arg` applies it at run time. `__int128` follows the same rule with a 16-byte aligned stack slot (Sprint 1302).
- **Nested-function stubs (Sprint 1303):** a stub both receives and passes on each by-value record and 16B vector, placing it with `zc_x86_tramp_place` (`isa/tramp_stub.h`) for the entry and the final layout: per-eightbyte GP/SSE bank, whole record to the stack when it does not fit, records over 16B always on the stack. Raw and text emitters share it.
- **Nested-function frames (Sprint 1304):** a function whose nested functions capture or receive goto pairs makes no tail call; a nested function's parent is the body being parsed (`tramp_pool_parse_owner`), not the previous function entry; inside a nested function a capturing target is not devirtualized into an inlined body. Test `187_nested_frame_and_siblings.c`.
- **Complex members (Sprint 1305):** a scalar `_Complex` struct member has no `base`; `abi_view.h` reads its element class from the member tag, so the `ZeroCCType` and `TypeInfo` views agree. Test `s37_complex_member`.
- **8-byte vectors (Sprint 1306):** SSE class, named or unnamed, arguments and returns (`zc_sysv_sse8`); a vector of `double` keeps its previous placement. A struct member of this type is not yet classified SSE. Test `s38_vec8`.
- **`long double` typedef parameters (Sprint 1307):** the parameter parser keeps `is_long_double` from the resolved typedef, on x86-64 only (other ISAs keep the double model until nested-function `long double` parameters work). Test `s39_ldouble_typedef`.
- **`_Complex double` (Sprint 1308):** with one XMM register left it goes wholly to the stack (`zc_sysv_cx_spills`), at caller, callee entry, `va_start`, `va_arg` and nested stubs. Test `s40_cdouble_tail`.
- **Padding-only eightbyte (Sprint 1309):** an over-aligned record whose second eightbyte has no member takes one register for it (`zc_sysv_tail_empty`); on the stack it keeps both slots. Test `s41_padded_tail`.
- **Misaligned members (Sprint 1310):** a 9-16 byte record with a member off its natural alignment is MEMORY class (`zc_abi_sysv_unaligned_record`): stack argument, hidden-pointer return. At most 8 bytes is still open. Test `s42_packed_memory`.
- **Vector records (Sprint 1312):** a 16-byte struct or union whose high eightbyte holds only a vector's upper half and whose low one holds no integer is SSE+SSEUP and placed exactly like the vector (`zc_abi_vector_class`): one XMM register, 16B-aligned stack slot past XMM7, `va_arg` through the vector walk. Test `s43_vector_record`.
- **Vector leaves (Sprint 1314):** a vector member is its own leaf in `abi_view.h`, never an integer. A union with a float array or double pair is SSE, SSE (two XMM registers), with a `long` INTEGER, SSE; an 8-byte vector is SSE. Test `s44_vector_union`.
- **Shared placement (Sprint 1315):** `zc_sysv_place_value` (`sysv_place.h`) places a named record or 16-byte vector for nested stubs and `va_start`, including over-aligned stack slots. Test `s45_va_start_record`.
- **Memory-class values (Sprint 1319):** a call result and a compound literal of a record of at most 16 bytes that is kept in memory (x87 or misaligned members) are both address-form (`zc_abi_record_in_memory`). Test `test/jit/memory_record_literal_arg.c`.
- **Callee entry (Sprint 1317):** records and 16-byte vectors over 8 bytes are saved through `zc_sysv_save_param` (`sysv_param.h`), which reads the same placement.

### Float model at the boundary (115m)

Internal model (all five ISAs): scalar `float`/`double` held as double-width 64-bit FP patterns; psABI non-variadic `float` is 32-bit in register low half. Convert only at boundary:

| Site | Rule |
| --- | --- |
| Caller, non-variadic `float` | spill via `ir_emit_vstoress` (narrowing); 8-byte `vloadsd` puts pattern in low half. Variadic floats promote to `double`, stay `vstoresd` |
| Callee `float` param | `OP_VSTORESS_RAW` raw 4-byte low-half store (`emit_param_save_fp`, `is_single`), both emitters |
| Return | callee `OP_CVTTSD2SS` before `ret`; caller `OP_CVTSS2SD`. Probe: `sinf(1.0F)` → `0.841471` exact AOT/JIT/`-S` vs gcc-14 |
| `float _Complex` | **one** FP reg (x86-64/AArch64/RV64): real low 32, imag high 32 of low 64 = memory layout. Caller `vstoress` at slot offsets 0/4; callee one `vstoresd` save. Return: store halves, raw 8-byte `ir_emit_vloadsd` into `VREG_F0` (memory round-trip, as GCC); caller one `vstoresd`. RV32: two regs |
| `_Complex` (general) | two consecutive FP slots (real, imag). Complex→scalar extraction (C99 6.3.1.7) only if declaration names a non-complex param there; no-prototype `void f();` keeps complex (6.5.2.2; c-torture `20010605-2`) |
| `__float128` | **one** `%xmm` (SSE+SSEUP), not two regs (earlier two-reg form read garbage vs gcc/libgcc). Caller: both words in one 16B FP slot (`ZC_FPSLOT_V128`), loaded whole; stack quads 16B-aligned two slots. Callee: one 16B `OP_PARAM_SAVE_FP` (width 2); stack params align index even first. Return: whole-reg `vload`/`vstore` `VREG_F0`. Variadic: one FP arg in `%al`; `va_arg` mirrors `__m128` walk. Gate `test/abi_interop/s22_float128*.c` |
| `_Float16` | gcc ABI: next SSE reg (shared stream, counted in `%al`), binary16 in low 16 bits; return `xmm0`; callee `pextrw` to 2B slot; `va_arg` from FP save area. MS-ABI/nested keep internal GPR convention |

- **Effective signature (99):** marshalling converts int↔FP / extracts complex real part against *declared* param types. Direct: `ZeroCCFunction::param_types`; indirect: callee `TypeInfo` pointee prototype (`fn_params`, [frontend](./frontend-and-types.md)); NULL/empty = no conversion (old-style/K&R/implicit). Wrong signature passes `int 33` in `%edi` for `double` in `%xmm0` (`930702-1`).
- **Mirror subscript (99):** `N[(int*)y]` lowers `*(y + N*sizeof(int*))` — integer base scaled by pointee size, never the pointer; element type from pointer pointee (check both operands) (`pr22061-1`).
- **VLA param stride (99):** `T a[...][N]` stride = entry-evaluated innermost dim (`ZeroCCSym.vla_slot_off`) × leaf size, for params (`is_param`) only. VLA locals keep `-stack_offset+16` slot convention; mixing regressed `20221006-1`.
- **VLA struct by value (100):** runtime size ⇒ no size-based rules; two GPR units: (1) object pointer, (2) runtime size. Callee: pointer → frame slot, size → `vla_slot_off`; trampoline counts 2 units. `va_arg` reads same two GP units, returns pointer (assignment `memcpy`s). Member access loads pointer from slot, addresses pointer-relative — slot holds pointer, not object.

### Struct arguments by value (`lowering/call.c`)

| Size | x86-64 SysV | AArch64/RISC-V psABI |
| --- | --- | --- |
| ≤8B | 1 reg of unit class (GPR, or XMM if float/double member) | same class rule |
| 9–16B | per-8B-unit merge (158): each unit classified alone — FP-containing unit SSE (XMM, then shared stack FP stream), integral unit GPR. `{double,double}` → `%xmm0/%xmm1`; `{ll,ll}` → `%rdi/%rsi` unchanged | two-GPR rule |
| >16B | **MEMORY arg**: caller stack at order position, 8B-aligned, `ceil(size/8)` slots, no register consumed, later positions counted without it. ≤32 chunks per-chunk slots; larger (128KB `pr23135`) block-copy to 8B-aligned frame buffer, push span (`call_range_counts/offs/pos[call_idx]`, both emitters) not 16K `OP_CALL_ARG`s. Callee chunk `ch` from `16+8*stack_idx+8*ch(%rbp)` | **hidden pointer** (64): caller copies to fresh 16B-aligned buffer (`zc_emit_mem_copy`), passes one GP pointer; callee copies to local storage **after all param saves** (and variadic spill) — immediate copy corrupts unsaved arg regs (`20030914-2`). `va_arg` >16B yields hidden pointer (address-form) |

- Unit classifiers `zc_struct_unit_is_fp`/`zc_typeinfo_unit_is_fp` (`lowering/internal.h`) applied symmetrically: caller loop, callee `OP_PARAM_SAVE_*`, struct return (SSE→XMM0/XMM1; SSEup→integral unit RAX/RDX by position + FP unit XMM0 — arguments only, see returns). Sprint 449: both recurse array/`_Complex`/nested struct/union, never unwrap pointers; must agree exactly (caller TypeInfo twin vs callee ZeroCCType twin; `{float f[3];}` split GPR/XMM).
- Multi-eightbyte: iterate all `num_chunks=(size+7)/8` chunks at `-(stack_offset-c*8)`.
- **9–16B chunk source (56):** struct local (`NODE_IDENT`) from stack slot; other values (compound literal, struct-returning call) chunk 1 from secondary reg `VREG_2` (`rdx`/`x1`/`a1`). Size from local `ZeroCCType` or arg `TypeInfo`. Sprint 706: 9–16B compound literal with FP/SSE unit is address-form (GPR pair cannot carry SSE eightbyte; consumers read backing object) — before: FP member 0.0, pointer read FP bits/segfault, returned literal duplicated unit 0. `test/jit/compound_literal_fp_struct.c`.
- **Copy tails (71):** every chunked copy handles `size%8` fully. `zc_emit_mem_copy` tail = 4+2+1 advancing both pointers (single tail lost bytes at 31/33/35/42/50). `zero_cc_emit_struct_copy_to_addr` source-aware: frame source byte-by-byte frame-relative, memory source byte reload (8B load overruns), register pair `zc_store_low_bytes`. 8B tail store scribbles adjacent slot (later var prints previous bytes).
- **`VREG_2` tails (71):** store exactly `size−8` bytes via `zc_store_low_bytes` (`ir/lowering/internal.h`): rem 1/2/4 narrow store; rem 3/5/6/7 spill to scratch slot, copy byte-by-byte (shift version hit LRA/move-elim collision: byte 2 stored as byte 0). No shift temps.
- **`va_arg` >16B (71, psABI):** exactly one dereference: GP slot → save-slot address → hidden pointer. Zero derefs = address, two = first 8 bytes.

### `__int128`, `long double`, misc

- **`__int128` args (110):** two consecutive int units (lo N, hi N+1), 9–16B pattern. Caller normalizes width (`ZEXT64_128`/`SEXT64_128`/`TRUNC128_64`), records two entries (`HI128` splits hi). Past 6-unit window: stack in order, may straddle (lo `%r9`, hi stack). Callee multi-chunk save (chunk0 `stack_offset`, chunk1 `stack_offset-8`); disables frameless promotion. `test/jit/int128_args.c`, `make test-isa128`.
- **One-word FP records (1282):** a struct or union of at most 8 bytes made only of `float`/`double` is SSE class and uses one XMM register for arguments, variadic arguments and results (`zc_sysv_sse8`). Gate `test/abi_interop/s33_small_fp_record*.c`.
- **`long double` (868, current):** 16B, 16B-aligned object, 10B x87 payload. Named+variadic args: aligned stack objects. Scalar return ST0, complex ST0:ST1. Aggregate copies preserve payload. Record with only x87 shape (incl. union of same-shape alternatives) returns ST0; mixed union containing `long double` uses hidden return pointer. Capturing callbacks leave x87 args on stack while inserting hidden int args. Linux `ms_abi`: extended args via pointers + hidden result pointer (GCC); native PE/Win64 unchanged. Gate `test/abi_interop/s32_long_double_precision*.c`.
- Historical (524–588, superseded by 868 where they conflict): internal double-width model, `is_long_double` marker; fixed/variadic LD + `_Complex long double` memory-class stack layout internal+external alike, complex return ST0:ST1, no frameless promotion, nested keep internal convention (526, `s29`); struct with LD member MEMORY class any size, boundary copies convert LD slots double↔80-bit recursively (nested/LD arrays/complex members), `{long double}` returns ST0, member `is_long_double` recorded at declaration, nested capture by reference (527/579, `s30`); unnamed LD varargs + `va_arg` overflow via `OP_FLD_M80REAL` (508), scalar return ST0, common type preserves marker (524, `s28`); literal `l`/`L` suffix preserved for x87 slot (570); signaling NaNs mapped by sign/exponent/payload at every m80 boundary, param conversion deferred until arg regs saved (573/588, `s31`). Direct non-MS x86-64 only; prototyped indirect LD pointers marshal same layout; other ISAs unchanged.
- **Aggregate pointer fields (807):** x87 detection/single-field return follow inline data only; pointer member base is pointee/return type, not stored data. Stopping at pointers terminates self-referential classification; pointer-only args/returns stay integer class.
- **Packed integer complex varargs (541):** LP64 ≤8B = one GP/overflow slot; `va_arg` stores packed slot once (second store at imag offset overwrites caller bytes). 32-bit reader/two-slot unchanged.
- **`__mulxc3` exception:** final link including `zero_rt` archive may resolve to ZeroCC-compiled impl (internal XMM convention) — call lowering uses it only when driver links `zero_rt`; `--no-zerocc-rt`/JIT/dlsym/`-c`/`-S` use host external ABI.

### Struct returns ≤16B

| Size | Registers |
| --- | --- |
| ≤8B | `%rax` (`VREG_0`); `%xmm0` if float/double member (158) |
| 9–16B all-integral | lo `%rax`, hi `%rdx` (`VREG_2`) |
| 9–16B SSE (both FP) | `%xmm0`/`%xmm1` |
| 9–16B SSEup (mixed) | FP unit `%xmm0`, integral unit **always `%rax`** (158; by-position RAX/RDX is the argument rule — RDX broke gcc interop, `pr92904`) |

9–16B call result with any SSE unit is materialized to a caller stack object (address-form; `ast_expr_is_struct_addr`) so assignment/argument/member consumers copy from memory; all-int keeps register pair. Callee local+global returns (`lowering/stmt.c`), materialization (`lowering/call.c`), assign copier fast path (`lowering/expr.c`, bypassed for SSE) all agree on RAX.

## 2. Large struct returns (>16B) via `sret`

`fn->ret_struct_sz > 16`:

| Side | Rule |
| --- | --- |
| Callee prologue | reserve 8B slot `-fn->sret_stack_offset(%rbp)`; save `%rdi` there (`ir_emit_param_save_int(0, …)`); user int params start `int_idx=1` (5 fit in regs) |
| Callee return | copy chunks to `[hidden_ptr+i*8]` (`lower_stmt_return`); tail `return other_call(...)` passes saved pointer as arg 0 or copies from temp; reload pointer to `VREG_0`/`%rax` before epilogue |
| Caller | 16B-aligned buffer `(ret_struct_sz+7)&~7` (`sret_buf_off`); `ir_emit_lea` address prepended `arg_temps[0]` (`is_fp[0]=0`); user ints shift to `%rsi`–`%r9` |
| Indirect (fn ptr, pointee size >16) | same buffer/shift; fn-ptr temp `is_fp[idx]=2`; target copied to `%r11` before push/pop fills `%rdi`–`%r9`, then `call *%r11` (both emitters) |
| Tail chunk copy | `rem=size-i*8<8`: narrow `ir_emit_load/store_32` (or 16/byte), never 8B `movq` (20B struct: 8B at offset 16 overwrites adjacent var) |

## 3. `OP_CALL` arg0/1 positions, variadics, stack args

- **`OP_CALL.imm` (158):** packs caller-stack positions of arg0 (low byte)/arg1 (next byte); `255`=register. Mandatory when MEMORY chunk can occupy arg0/1 (sret + 24B struct). `ir_emit_call` defaults `IR_CALL_ARG01_REG` (0xFFFF); main lowering packs real positions; every patching helper (VLA-struct `memcpy`, `__divdc3`/float-divide in `binop.c`, bitfield helpers, indirect path in `builtins.c`) must pack explicitly — `imm=0` treats arg0/1 as stack slot 0 (VLA-copy segfault). Args 2+: `OP_CALL_ARG.width`.
- **glibc `va_list` param is a pointer (158):** `struct{...}[1]` decays; `vprintf(fmt,ap)` passes 32B header address in one int reg, not 4-chunk memory arg. Shadow builder keeps hidden-pointer form: 208B buffer (32B header + 176B region), pointer through int stream. Memory-arg form corrupts RSP, segfaults next call. psABI also pointer.
- **`va_start` accounting (158):** named-param walk mirrors prologue: x86-64 >16B named struct = no register, `ceil(size/8)` stack slots (overflow base `16+8*stack_named` skips them); 9–16B per-class (FP unit advances FP stream). Old hidden-pointer count skipped first variadic reg (`va-arg-4`).
- **`va_arg` struct (158):** >16B variadic = overflow-area value, never register streams; return slot address, advance `ceil(size/8)`. 9–16B: each unit from own class stream (SSE `ap+16/ap+24`, GP `ap+0/ap+8`). psABI hidden-pointer reader kept AArch64/RISC-V. Pinned `test/abi_interop/s15`, `execute/{vprintf-1,stdarg-3,va-arg-4,va-arg-22,pr92904}`.
- **Stack args / dynamic SP:** odd `n_stack` ⇒ `subq $8,%rsp` pad; overflow pushed reverse; register args push/pop into `%rdi..%r9` (parallel-swap safe). Frame-pointer omission: slots `%rsp`-relative, `%rsp` shifts `extra_sp=pad+stack*8+reg*8`; reloads via `zero_cc_frame_disp_at(c,-off,extra_sp)` (`src/zero_cc/ir/ir.c`) or they collide with pushed args/pad.
- **Vector past register window:** no SSE/AVX/AVX-512 arg reg (window/FP-spill full; unholdable width keeps legacy chunks) ⇒ MEMORY-class like >16B struct: contiguous 8B stack slots in order, slot index rounded up to vector width (aligned load), no GP/FP reg. Frame realigns to widest outgoing stack arg (`max_outgoing_align`, `_Alignas` machinery); emitters pad outgoing area to frame alignment, not 16. Callee mirrors (`16+8*stack_idx`, same rounding, no `int_idx`).
- **Vector `va_arg`:** `__m128`: eight 16B xmm slots below 8B save area (`movups` xmm0–7, both paths); slot address `3*fp_end-2*fp_ptr`, advance one 8B FP slot, else 16B-aligned overflow (`vector_va_arg_test.c`). `__m256/__m512`: unnamed wide vectors memory-only, size-aligned, forced to aligned caller stack with/without `-mavx[512f]`; `va_arg` aligns overflow 32/64, bumps past value (`avx512_va_arg_wide_test.c`).

## 4. External `va_list` shadow (glibc x86-64, Sprint 69)

Private `va_list` (64B) ≠ glibc 16B struct. External variadic libc calls (`vprintf` family) get a 208B glibc-layout shadow (`lowering/expr.c`, `big_struct_ptr_conv`) when: arg struct tagged `va_list` size >16, callee is prototype/extern (zerocc callees keep native), target x86-64.

| Part | Layout |
| --- | --- |
| Header 32B | `gp_offset`, `fp_offset`, `overflow_arg_area`=zerocc overflow ptr, `reg_save_area`=176B region |
| Region 176B | glibc-order copy: 6 GP×8B + 8 FP×16B (low 8B double, high zeroed; slots 6–7 zero — glibc sizes for 8 XMMs). Reversed vs zerocc downward spill; FP at `gp_end-8l` |
| Origin | from `va_list` itself: `gp_end=*(ap+8)`, `save_abs=gp_end+48` — enables non-variadic wrapper forwarding (`__vprintf_chk`→`vprintf`) |
| Offsets | branch-free: `gp_offset=save_abs-gp_ptr` ∈[0,48], `fp_offset=48+2·(gp_end-fp_ptr)` ∈[48,176] (zero slots read 0.0 exhausted). Branch/clamp form miscompiled -O1+ (move-elim/LRA dropped restore); **do not reintroduce without -O1..-O3 retest** |

Limits/companions: glibc steps overflow by 16 vs zerocc 8B packing — overflow (>6 GP/FP) to extern unsupported. `stdio.h` declares vprintf family; `va_end(ap)` = `((void)(ap))` must evaluate arg (`va-arg-21`). ELF writer must not emit unreferenced prototype symbols (undefined symbol pulls archive members: musl `vfscanf` → missing soft-float on riscv32).

## 5. Microsoft x64 (`ABI_WIN64`/`ms_abi`, Sprint 253)

`__attribute__((ms_abi))` / `-mabi=ms|win64`; back via `sysv_abi` / `-mabi=sysv`.

| Rule | Detail |
| --- | --- |
| Slots 0–3 unified positional | 0:`%rcx`/`%xmm0`, 1:`%rdx`/`%xmm1`, 2:`%r8`/`%xmm2`, 3:`%r9`/`%xmm3`; position k consumes slot k, no separate int/FP packing |
| Shadow space | caller allocates 32B above return address before `call`; callee may spill `%rcx/%rdx/%r8/%r9` there |
| Callee-saved | `%rbx %rsi %rdi %rbp %r12`–`%r15`; regalloc adds `%rsi/%rdi` to preservation mask for `ms_abi` |
| Returns | scalar ≤64b and structs 1/2/4/8B in `%rax`; other structs hidden pointer in `%rcx` (slot 0), user args shift slots 1–3 |
| Struct args >8B | caller copies, passes pointer to copy in slot |

## Related Concepts
- Return to [Root Index](./index.md)
- See [Frontend, Type System & Semantic Analysis](./frontend-and-types.md)
- See [Multi-ISA Backends](./isa-backends.md)
- See [Build, Test & Verification Guide](./build-and-verification.md)

## Callee convention inside `ms_abi` functions (Sprint 1322)

`BE(c)->conv` is the Microsoft one while an `ms_abi` function is lowered and
emitted. Argument registers of a call come from `zc_call_conv` (`call_conv.h`),
chosen by the callee. `rsi` and `rdi` are saved by the prologue but never hold a
value across a call (`call_clobbered_gpr_mask`). Still open: `xmm6` to `xmm15`
are not preserved around System V calls. `__builtin_ms_va_start`/`_end`/`_copy`
and `__builtin_ms_va_list` (a `char *` cursor over the homed shadow space and
stack arguments, one 8-byte slot per argument) are supported since Sprint 1584.

- **Integer `_Complex` return capture (Sprint 1449)**: `lower_call_complex_ret` (`ir/lowering/complex_abi.c`) saves `VREG_0`/`VREG_2` before emitting `ir_emit_lea` for the stack materialization object so register allocation cannot clobber the return register on high-argument calls (`cint ret-L7` on AArch64, RV64, and AArch32).
- **AArch64 `_Complex double` HFA stack alignment (Sprint 1450)**: `zc_a64_hfa_classify` (`ir/lowering/a64_var_hfa.h`) uses `hfa.lane_bytes` (8 for `_Complex double`) rather than `type_align(type)` (16) for `stack_alignment_slots`, clearing all 20 `aarch64 cdouble` overflow rows (`fixed-D6..D9`, `fixed-F6..F9`, `ind-D7`, `vn-D7`).
- **AArch64 and RV64 `_Complex double` nested-stub overflow (Sprint 1451)**: `aarch64_tramp.c`, `riscv64_tramp.c`, and `tramp_asm.c` mirror AAPCS64 (`e_fp == 7`) and LP64D (`e_fp + 2 > 8` GPR/stack fallback) in pass 1, clearing all 4 `cdouble nest-D7` rows.
- **Joint 7 Slice 7.1 x86-64 W^X callback pool & internal stub linkage (Sprint 1614)**: Nested function bodies and trampoline stubs emit with `STB_LOCAL` internal linkage (`decl_local.c`, `tramp_asm.c`) to prevent multi-TU/DSO collisions and interposition; `ZC_X86_TRAMP_POOL=1` is enabled for `-shared` (`src/main.c`) and verified across static ELF, `-fPIE -pie`, `-fPIC -shared`, multi-TU, `--zerocc-link`, and 8-thread/edge cases via `make test-nested-pool` (`test/abi_interop/x86_wx_callback_pool/check.sh`).
