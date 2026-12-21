---
type: Concept
title: RV32 64-bit Integer (long long) Support Roadmap
description: Four-phase architectural roadmap for 64-bit integer arithmetic, ABI calling conventions, libgcc div/rem, and sanitizer integration on 32-bit RISC-V (rv32).
resource: backend/rv32-i64-roadmap
tags: [riscv32, rv32, i64, long-long, gpr-pair, abi, roadmap, sanitizer]
timestamp: 2026-12-21T18:40:41Z
generated: antigravity-agent
verified: engineering-lead
status: active
---

# RV32 64-bit Integer (`long long`) Support Roadmap

> **Archived roadmap: all four phases complete (Sprints 170–174), variadic parity 262.**
> This page is now a summary of the landed design, not an open plan. Current
> ILP32 placement work lives in Sprints 901–903/923 (below) and
> [isa-backends](./isa-backends.md)/[frontend-and-types](./frontend-and-types.md).

On RV32 (`--target riscv32`, ILP32, XLEN=32) each `long long` is a `(lo,hi)`
32-bit pair. Pair representation and `OP_*64` opcodes are target-confined;
64-bit ISAs use single-register `OP_ADD` etc. Historically 64-bit ops truncated
to 32 bits (see [sanitizer-roadmap](./sanitizer-roadmap.md) §4d).

## Landed phases

| Phase | Sprint | Landed design | Verification (historical) |
| --- | --- | --- | --- |
| 1 core arithmetic | 170/171 | `OP_*64` on `REG_CLASS_GPR64`: ADD/SUB/MUL/NEG, AND/OR/XOR/NOT, SHL/SHR/SAR, CMP64 predicates, MOV/MOV_IMM/LOAD/STORE64, ZEXT/SEXT32_64, TRUNC64_32. Pairs via `gpr128_alloc_pair` (`s1..s11`); `TR_POOL_COUNT=8*256`. Scratch `t0/t5`; `t2` unallocatable (ADD64 carry, MUL64 cross). ADD: `carry=sltu(sum_lo,alo)`; SUB borrow `sltu(alo,blo)` (borrow fix); MUL `dhi=mulhu(alo,blo)+alo*bhi+ahi*blo`; shifts branch cnt `<32/32–63/≥64`, read operands before clobber; STORE lo@addr, hi@addr+4 | `test/jit/rv32_i64.c`, raw + `-S`, `qemu-riscv32-static`, no ABI dependency (32-bit exit code) |
| 2 ABI/IO | 172 | ILP32 psABI even-odd pairs `a0:a1`..`a6:a7`; odd start skips a register; <2 regs left ⇒ whole value 8B-aligned stack (`stack_idx=(stack_idx+1)&~1`), never split. Return `(a0,a1)` = `VREG_0/VREG_2` (a1 pre-colored phys 11), paired by `OP_MK64`/`OP_HI64`. No param promotion for i64; frame lo@`stack_offset`, hi@`stack_offset-4`; stack args `16+4*stack_idx`. Variadic `printf %lld` aligned. `long`=32-bit vs `long long`=64-bit scoped in registry/type/parser/decl/binop. `riscv_emit_mul64_asm` uses `mulhu` not `mulh` | `test/jit/rv32_abi.c` -O0..-O3 raw+`-S` QEMU; then isa_qemu 63/63, san 644/644, test 229/229, test-opt 128/128 |
| 3 div/rem | 173 | `OP_DIV64/MOD64/UDIV64/UMOD64` → libgcc `__divdi3/__moddi3/__udivdi3/__umoddi3` (`/ % /= %=`). Staging `(a_lo,a_hi,b_lo,b_hi)→a0..a3` via scratch `t0,t2,t5`, `jal`+`R_RISCV_CALL_PLT` / `call`, result `(a0,a1)→(dlo,dhi)`. `live_range.h` treats as calls; GVN memory barrier; driver extracts RV32 `libgcc.a` shim from musl prefix | `rv32_i64.c` §11 incl. negatives, `/1`, `x/x`, max-uint, compound assign; -O0..-O3 raw+asm QEMU |
| 4 sanitizer | 174 | Lifted rv32 width-8 `OP_OVF_TRAP` skip; checks in `zc_lower_binop64`/compound assign for `+ - * / % << >>`. Backend `emit_ovf_trap64{,_asm}`. ADD/SUB sign-bit of hi halves; MUL fast path both fit s32 else check P2/P3 vs `Res_hi>>31` (`mulhu/mulhsu/mulh`); div/rem-zero `(lo\|hi)==0`; shift `0≤cnt<64`. `OP_OVF_TRAP` operands are USES in liveness; spill reloads `dhi→t0`, div `(dlo,dhi)→(t1,t3)`, shift `dlo→t0` | `san_sweep.py` `CROSS_WIDE_ISAS` += riscv32, raw+asm, `san_trap_cross_wide.c` -O0..-O3 QEMU |
| Variadic parity | 262 | Spill `a0..a7` to 32B save area (raw+asm); `riscv32_emit_variadic_setup` 32-bit offsets/pointers; 8B types even-pair/8B-stack alignment in `varargs.c`; `VA_LIST_LAYOUT_RV32` size 20 align 4; 8/16-bit sign-ext shifts 24/16; `rv32_start` CRT0 `sw` | `test/jit/rv32_varargs.c` -O0..-O3 raw+text QEMU |

### Bugs fixed en route (do not reintroduce)

- **GPR64 spill displacement:** slot bottom `-off` (`off=spill_base+(slot+1)*8`); hi at `-off+4`, not `-off-4` (below frame, clobbered by `__udivdi3` prologue). Both emitters.
- **Regalloc steal:** `REG_CLASS_GPR64` handover must transfer `assigned_reg_hi` (was GPR128-only, thief got `-1`).
- **Shift-count spill:** 32-bit `src2` must not be overwritten by `phys_src2=g64_s2lo`.

## Later ILP32 placement (901–903, 923) — current pointers

These refine, and in fixed-prototype cases override, the generic even-odd
summary above; see the linked pages for the operative rules:

- **901** ([frontend](./frontend-and-types.md)): scalar-base file-scope
  function-pointer typedefs preserve fixed/variadic prototype; fixed RV32
  indirect call uses next integer registers incl. split at `a7`; only
  anonymous variadic pairs use variadic alignment. `test/abi_interop/riscv32/typedef_call/`.
- **902** ([isa-backends](./isa-backends.md)): RV32 capturing adapters — named
  `long long` consumes successive entry words (second word `a2` after an `int`,
  or stack word 0 when first starts at `a7`). `test/abi_interop/riscv32/capturing_i64_pair/`.
- **903/923** ([isa-backends](./isa-backends.md)): AArch32 fixed i64 param saves
  + trampoline planner share `abi32_a32_take_i64_pair` (even core pair or
  aligned stack pair, never split; 903 capturing tails). Outgoing/RV32/variadic/VFP/aggregate unchanged.
- **873:** both ILP32 targets split runtime 64-bit bit-builtin inputs into two
  native words (clz/ctz select word, popcount/parity combine, `bswap64`
  reverses each word then exchanges); LP64/constant-folded unchanged.

## Related Concepts
- Return to [Root Index](./index.md)
- See [Multi-ISA Backends (x86-64, AArch64, RISC-V)](./isa-backends.md)
- See [Target-Side Sanitizer (zero_san) Roadmap](./sanitizer-roadmap.md)
- See [Zero_RT & Freestanding Runtime](./zero-rt.md)
