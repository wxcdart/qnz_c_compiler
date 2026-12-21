---
type: Concept
title: Target-Side Sanitizer (zero_san) Design & Roadmap
description: Analysis and phased roadmap for the implemented target-side safety-check feature (zero_san) — v1 codegen-first signed-integer-overflow checks (`OP_OVF_TRAP`, both x86-64 emitters) SHIPPED in Sprint 116; cross-ISA extension shipped Sprints 163/166/174; div/zero/rem/zero/shift-count traps shipped Sprint 166; `-fsanitize-trap` reporting shipped Sprint 167; `-fsanitize=leak` freestanding atexit report shipped Sprint 169; full UBSan (null/vla-bound/ptr-overflow/bool) shipped across all 5 ISAs in Sprint 266; Target-Side AddressSanitizer (ASan) shipped across all 5 ISAs in Sprints 256/268/271. Bounds checking and LSan-grade reachability remain scoped out.
resource: sanitizer/roadmap
tags: [sanitizer, zero_san, codegen, ubsan, overflow, bounds, asan, lsan, leak, roadmap, design, safety]
timestamp: 2026-12-21T17:48:08Z
generated: antigravity-agent
verified: engineering-lead
status: active
---

# Target-Side Sanitizer (`zero_san`) — Design & Roadmap

> **Status: Phase 1 IMPLEMENTED (Sprint 116, x86-64, both emitters, `-fsanitize=undefined`); cross-ISA extension (aarch64 / riscv64 / riscv32 width-4) SHIPPED in Sprint 163, §4c; div-by-zero / rem-by-zero / shift-count checks (all **5 ISAs**) SHIPPED in Sprint 166 follow-on, §4e; `-fsanitize-trap` runtime diagnostics SHIPPED in Sprint 167, §4f; OVF-check live-operand clobber (the `f64loop` -O2/-O3 cross-ISA miscompile) FIXED in Sprint 168, §4g; `-fsanitize=leak` freestanding atexit leak report SHIPPED in Sprint 169, §4h; RV32 width-8 64-bit signed-overflow & UB checks SHIPPED in Sprint 174, §4i; Full UndefinedBehaviorSanitizer (UBSan) null pointer, vla bound, ptr overflow, and bool checks SHIPPED in Sprint 266, §4k.**
> Sections below preserve the traced invariants and cost analysis; **§4-as-built** records the
> shipped mechanism and the traps found while landing it. Phase 2 (bounds) remains parked;
> LSan-grade reachability remains out of scope per §8. ASan is shipped across all 5 ISAs
> (§4j Sprint 256 x86-64, §4l Sprint 268 AArch64/RISC-V 64, §4m Sprint 271 AArch32).

## 4-as-built. Phase 1 as shipped (Sprint 116)

- **Flag:** `-fsanitize=undefined` (GCC-compatible name; parsed in `driver_opts.h`, propagated to
  `ZeroCCCompiler.sanitize_overflow` in both the JIT and AOT paths of `main.c`). Only the
  signed-integer-overflow check is implemented under it (GCC's full UBSan is not claimed).
- **Emission:** `lowering/binop.c` (`zc_maybe_emit_ovf_trap`), immediately after
  `ir_emit_add/sub/mul` for `TK_PLUS`/`TK_MINUS`/`TK_STAR`, x86-64 only (lowering guard +
  defensive guard in the shared raw-emitter loop + AOT-asm skip). **Check width = the usual-
  arithmetic-conversion result width** (wider operand wins; equal widths require both signed):
  `int + long` checks 64-bit, not 32-bit — checking at the narrower operand's width false-traps
  on valid code (caught in review before it shipped). Pointers/arrays excluded; widths the
  register model can't express (bit-fields, sub-byte, `__int128`) are skipped, not mis-checked.
- **Trap:** `ud2` (SIGILL), fully inline in **both** emitters — `lowering/mc/mc.c` (raw bytes,
  `jno +2; ud2` for width 8 via the CPU OF flag; sign-extension round-trip via scratch regs for
  width 4) and `asm_emitter.c` (text asm with self-contained `.Lovf_N` labels). This resolved
  §7 open decision 1 in a third way: no `__zerocsan_trap` builtin and no `zero_san.a` — the trap
  is a bare instruction, which is strictly more portable (JIT + host AOT + `--zerocc-link`)
  and costs one check site instead of a call. Report is op-level only (decision 4: no DWARF).
- **Emitter post-pass exclusions:** both emitters' generic width-extension + spill store-back
  post-passes skip `OP_OVF_TRAP` (its `width` is check metadata, not a value mark — with 8 the
  post-pass's `width & 7` mask yields 0 and the extend emitters' 16-bit default truncated the
  64-bit sum; the ALU op's own store-back already persisted the value). The extend emitters on
  all **5 target ISAs** were hardened so `width >= 8 || width == 0` is a no-op/move instead of falling
  through to a narrow path.
- **Pass interaction (verified, not assumed):** `opt_run_passes` runs on the IR after lowering,
  so the adjacency contract depends on pass conservatism — confirmed structurally (OP_OVF_TRAP
  is in none of the LICM/CSE/GVN pure-op whitelists; DCE shares the checked op's dest liveness)
  *and* empirically (`san_trap_loop.c` traps at -O0..-O3, JIT + AOT).
- **Gate:** `make test-san` (decision 3: yes — `tools/san_sweep.py` over `test/san/`: `san_ok_*`
  = valid code must exit 0 with the flag at -O0..-O3 in JIT + AOT *and* behave identically
  without it; `san_trap_*` = real overflow must SIGILL at every level; `san_ok_cross_smoke.c`
  compiled raw-AOT for aarch64/riscv64/riscv32 and run under qemu guards "no x86 check bytes
  leak into other ISAs"). c-torture + `make test-opt` with the flag OFF stay the conformance
  backstop; the sweep is the flag-ON soundness gate.
- **Pre-existing issues found while landing (separate follow-ups, not zero_san bugs):**
  1. RISC-V (both) miscompile of `int * long` mixed-width multiply: the sign-extension copy
     clobbers the long operand's register (computes `i * i`). **Fixed in Sprint 117** —
     the IR was correct all along; the allocator had no notion that an ABI argument is
     live in its slot register from function entry, so a slot could be handed to another
     interval and the `OP_PARAM_LOAD` materialization clobbered the live value. ABI
     parameter pre-coloring (`LiveInterval.fixed_reg`, see `ir-and-regalloc.md` →
     Register Allocation Rules) closes it on all **5 target ISAs**; pinned by `test/jit/wide_param_regs.c`
     and the `mul_il` case now restored in this file's cross-ISA smoke.
  2. ~~`(unsigned long)0xFFFFFFFFFFFFFFF0UL + (-100)` yields 140~~ — **retracted, not a bug**
     (the correct 2^64−116 is what zerocc computes, verified byte-discriminating against gcc;
     the original "repro" could only observe the low 8 bits, identical for both candidates).
  3. A 32-bit `mov %reg32,%reg32` **zero-extends** (writes clear bits 32–63) — the width-4
     "sign" post-extension must be `movslq`/MOVSXD, never `movl` (a c-torture 1-bit-bitfield
     test, `execute/pr49123.c`, regressed for one iteration when the post-pass's `width & 7`
     zero-extend-flag strip was mistaken for a bug and the mask removed).

### 4b-as-built. Phase 1 extended to `++`/`--` and compound assignment (Sprint 161)

Sprint 116 shipped the check for the *binary* `+ - *` only. Sprint 161 extends the **same**
`OP_OVF_TRAP` mechanism to the two other forms C spells for the identical arithmetic, so a
program that overflows via `x++`, `x--`, `x += y`, `x -= y`, or `x *= y` traps exactly when the
binary form would:

- **Shared width rule, one source of truth:** the UAC check-width logic is factored out of
  `zc_maybe_emit_ovf_trap` into `zc_ovf_uac_width(lw,lu,rw,ru)` (+ `zc_emit_ovf_trap`,
  `zc_node_is_pointer`) in `lowering/binop.c`. Three entry points now call it:
  - `zc_maybe_emit_ovf_trap(c,arena,node,res)` — a **binary op OR a compound assignment**
    (both carry the lvalue in `node->left` and the RHS in `node->right`, so the UAC is
    identical). The compound form is emitted at every integer `+= -= *=` lowering site
    (`lowering/assign/assign.c`: plain local, global, pointer-deref, member — via
    `member_apply_compound`, which now takes the `node` — and array-element).
  - `zc_maybe_emit_ovf_trap_incdec(c,arena,node,res)` — the **`++`/`--`** form; the op is
    `lvalue + 1` (or `- 1`), the literal `1` is a signed `int`, so the check width is the
    lvalue's *promoted* width when it is signed. Emitted at every integer inc/dec site
    (`lowering/unop.c`: local, global, and the non-ident lvalue path — array element,
    `*p`, `s.f`, `p->f`).
- **What is deliberately NOT checked (consistent with Sprint 116):** unsigned lvalues
  (defined wrap); **pointer** `++`/`--` and pointer compound (no signed-overflow semantics);
  bit-fields, sub-byte, and `__int128` (widths the register model can't express); the
  float-RHS compound path (the C math is floating-point — a later truncation to int is a
  different, unimplemented UBSan category); and a **decayed** array used in pointer
  arithmetic (e.g. `arr + 1` — reads as unsigned-8/pointer via `zero_cc_expr_int_info`, and
  pointer arithmetic has no signed-overflow semantics). An **array-element** lvalue is the
  opposite case and IS checked: `arr[i]`, `a[i][j]`, and `p[i]` all carry the *element*
  `TypeInfo`, so `zero_cc_expr_int_info` resolves them to the element's width + signedness
  and an element overflow traps (`san_trap_arr_elem` pins int/long/`a[i][j]`/`p[i]`).
  Narrow lvalues (`short`/`char`) promote to `int` and are checked at width 4, so a
  store-back wrap (e.g. `short s=32000; s+=100;`) is correctly *not* a trap.
- **Verified:** 9 new `test/san/` cases (`san_ok_incdec`, `san_ok_cassign`;
  `san_trap_{,long_}incdec`, `san_trap_cassign{,_sub}`, `san_trap_long_cassign{,_mul}`, and
  `san_trap_arr_elem`) trap/SIGILL and pass at
  `-O0..-O3` in JIT + AOT; `make test-san` green (0 FAIL). Soundness backstop unchanged — the
  flag is OFF in c-torture/test-opt, so those gates' output is byte-identical to pre-161.

### 4c. Sprint 163 — cross-ISA `OP_OVF_TRAP` (aarch64, riscv64, riscv32) — AS BUILT

Today the check is x86-64 only: the lowering guard (`c->isa != ISA_X86_64` at the two
`lowering/binop.c` entry points) is the single gate, `OP_OVF_TRAP` is lowered only by the x86
MC emitter (`lowering/mc/mc.c`, CPU OF flag) and the AOT asm emitter (`asm_emitter.c`), and
`san_ok_cross_smoke.c` only proves valid code does not false-trap elsewhere. Original plan (branch
`sprint-163-san-cross-isa`; as-built notes follow it):

1. **Drop the x86-only guard** (lowering + defensive guard in the shared raw-emitter loop + AOT-asm skip).
2. **aarch64 + riscv64, compare-based (no OF flag), MC + AOT-asm:** add — result out of signed
   range relative to operands (`(a^r)&(b^r) < 0`, or `adds`/`b.vc` on aarch64 where the flags exist);
   sub — `(a^b)&(a^r) < 0`; mul — `smulh` vs sign of low half (aarch64/riscv64 `mulh`), or
   division bound for width 4 via widening to 64-bit and a sign-extension round-trip. Width 4 on
   64-bit ISAs: compute in 64-bit and compare against `sext32(res)` (mirror of the x86 width-4 path).
   Trap = `brk #0` (aarch64) / `ebreak` (riscv) -> SIGTRAP; the sweep must accept the per-ISA signal.
3. **riscv32:** width 4 first (native compare-based lowering). Width 8 is a lo/hi GPR pair — follow-up,
   reusing the GPR128 (lo,hi) machinery; until then width-8 sites on rv32 are *skipped, not mis-checked*
   (same rule as bit-fields/`__int128`).
4. **Gate:** extend the cross-ISA qemu smoke from "no false trap" to also assert real traps fire under
   `qemu-*-static` (new `san_trap_cross_*` cases: add/sub/mul/incdec/cassign at widths 4 and 8, run at
   -O0..-O3 on aarch64/riscv64/riscv32-w4). Adjacency/pass-interaction invariants of §4-as-built carry
   over unchanged (OP_OVF_TRAP is in no pure-op whitelist).
5. **Pitfalls to pin:** emitter post-pass width-mask exclusion (`width & 7`) on every new emitter;
   scratch-register clobber on spilled operands; sign-extension copy must not clobber the other operand.

**As built (Sprint 163):**

- **No x86-only gate remains.** `zc_emit_ovf_trap(c, arena, a, b, op, ...)` keeps the operand-less
  x86 form; non-x86 ISAs carry both operand temps plus `imm = ZC_OVF_OP_{ADD,SUB,MUL}`
  (`isa_backend.h`) in `OP_OVF_TRAP`. All compound-assign (24) and inc/dec (3) sites pass operands.
  New vtable hooks `emit_ovf_trap` / `emit_ovf_trap_asm` (NULL on x86-64, which stays inline in the
  shared emitters); `lowering/mc/mc.c` / `asm_emitter.c` dispatch to them for non-x86.
- **aarch64** (`aarch64.c`, `aarch64_asm.c`): width 4 = `sxtw`/`cmp`/`b.eq`/`brk #0`; width-8 add/sub =
  `eor/eor/and/asr/cbz/brk` (register-based `cbz` rather than flag-based `b.pl` — found empirically
  under qemu); width-8 mul = `smulh`/`asr`/`cmp`/`b.eq`. Self-contained `.Lovf_N` labels via
  `c->ir_next_label`. Trap = `brk #0` -> **SIGTRAP (rc 133)**.
- **riscv64 / riscv32** (`riscv64.c`, `riscv_asm.c`): RV64 width 4 = `slli/srai/beq/unimp`; RV32 width 4
  and RV64 width 8 = operand formula (`mulh`/`xor`/`and`/`srai`/`bge`/`unimp`). Trap = `unimp` ->
  **SIGILL (rc 132)**.
- **Pre-existing trap-encoding bugs fixed on the way:** the aarch64 `emit_trap` encoding is now the real
  `brk #0` (0xD4200000); the riscv `emit_trap` was `0x00002007` — a *float load* that SIGSEGV'd —
  now `0xC0001073` (`unimp`).
- **Known false-negative (safe direction, never false traps):** riscv32 **width 8**. See §4d.
- **Gate:** `tools/san_sweep.py` gained a cross-trap section: `san_trap_cross_int.c` (32-bit) on
  aarch64/riscv64/riscv32 and `san_trap_cross_wide.c` (64-bit) on aarch64/riscv64, each at -O0..-O3
  under `qemu-*-static`, asserting the per-ISA signal (`CROSS_TRAP_RC`; accepts shell `128+sig` or
  Popen `-sig`). `make test-san`: 213 ok / 0 FAIL (23 cross). riscv32 needs `ZC_RV32_MUSL` when run from
  a worktree without the in-tree musl-cross libs.

### 4d. Sprint 164 — the "riscv raw-path width-4" gap was an RV64 immediate-loader miscompile; rv32 width-8 is blocked on rv32 i64

- **riscv64 raw path, width-4 `++`/`--`/compound (FIXED):** not a sanitizer bug. `riscv64_emit_mov_imm_32`
  materialized 32-bit constants with `lui`+`addi`; for `hi == 0x80000` (values `0x7FFFF800..0x7FFFFFFF`,
  e.g. `INT_MAX`) `lui` yields `0xFFFFFFFF80000000` and the positive `addi` remainder never carries
  into bits 32-63, so `INT_MAX` loaded as `0xFFFFFFFF7FFFFFFF`. The 32-bit sign-extension round-trip then
  saw a fitting sum and (correctly, for that wrong value) did not trap. Fix: `addiw` (opcode 0x1B) after
  `lui` on RV64 (RV32 keeps `addi`). This was a **general RV64 miscompile** of any int constant in that
  range (the text path uses the assembler's `li`, which is why only the raw path was affected). Pinned by
  `test/isa_qemu/16_imm32_edges.c` (all **5 ISAs**, vs musl reference) and `san_trap_cross_{incdec,cassign}.c`
  (all 3 cross ISAs, -O0..-O3).
- **riscv32 width-8 (still skipped, and correctly so):** zerocc historically had **no 64-bit integer lowering on
  riscv32**. `long long` is `sizeof 8` but was added/compared in a single 32-bit register (observed:
  `LLONG_MAX + 1` prints `286027642044416` vs gcc's `-9223372036854775808`; a 64-bit constant was
  truncated by `riscv64_emit_mov_imm`'s RV32 path). A width-8 overflow check on rv32 would therefore
  check a truncated value and be meaningless. The lowering skip (`ISA_RISCV32 && w == 8`) stays until
  the 4-phase rv32 64-bit implementation reaches Phase 4 (see [rv32-i64-roadmap.md](./rv32-i64-roadmap.md)).

### 4e. Sprint 166 follow-on — div-by-zero, rem-by-zero, shift-count checks (all 5 ISAs)

The v1 check covered signed `+ - *` (incl. compound/inc-dec) only. This follow-on extends the same
`OP_OVF_TRAP` mechanism to the other two UB classes that share the per-op trap design:
**division/remainder by zero** and **out-of-range shift counts** (C 6.5.8p5: count < 0 or ≥ the
shifted operand's bit width). Op codes `ZC_OVF_OP_{DIV_ZERO,REM_ZERO,SHIFT_COUNT}` = 3/4/5 in
`isa_backend.h`; lowering entry points `zc_maybe_emit_{div_zero,rem_zero,shift_count}_trap` in
`lowering/binop.c` (same UAC width rule — signed only, widths 4/8 only; unsigned div/mod/shift
are defined and unchecked, as with unsigned arithmetic).

**Pre-op placement (the load-bearing decision).** The check is emitted **before** the guarded op
(`ir_emit_div/mod/shl/shr/sar`), not after — because on x86-64 `idiv` by zero raises **#DE (SIGFPE)
at the instruction itself**, so a post-check is unreachable. (aarch64 `sdiv`/riscv `div` by zero are
*defined* results, so a post-check would work there, but pre-op is uniform and strictly earlier.)
The checked temp (divisor/count) rides in `temp_dest` with `temp_src1 = TEMP_NONE` on **all** ISAs
(the x86 branch of `zc_emit_ovf_trap` now carries the op code in `.imm` instead of dropping it — the
original v1 x86 form predates these ops); the emitter tests `temp_dest`'s register. Liveness is safe
without extra use-marking: the temp's interval is [first def, last use] and its last real use is the
guarded op immediately after the trap, so the divisor/count is still in its register at the check
(a post-shift placement was tried and fails on x86 — after the shift the count temp is dead and its
register is reused, so the check read a stale value).

**Per-ISA emission (skip-when-ok, each guard = one branch + one trap):**
- **x86-64** (`asm_emitter.c` + `lowering/mc/mc.c`): div/rem = `test %r,%r; jnz skip; ud2`;
  shift = `cmp $0,%r; jge L; ud2; L: cmp $W,%r; jl L2; ud2; L2:` where **W = width*8 bits**
  (4/8-byte width → bound 32/64, *not* 4/8). The MC path encodes the compares as `0x83` (imm8),
  never `0x81` (imm32) — `0x81` with one immediate byte eats three instruction bytes.
- **aarch64** (`aarch64.c`/`aarch64_asm.c`): div/rem = `cbnz res,+4; brk #0`; shift =
  `cmp res,#0; b.ge +4; brk; cmp res,#W; b.lt +4; brk`. The `cmp Xn,#imm` encoding is
  **0xF100001F | imm<<10 | Rn<<5** (Rn in bits 9:5, Rd=XZR) — the tempting 0xF1000000|Rn is
  `subs Rn_field-as-Rd, XZR, #imm`, which zeros the checked register (found empirically: a
  false-trap + corrupted shift in the cross smoke).
- **riscv64/riscv32** (`riscv64.c` raw + `riscv_asm.c` text, RV32 reuses both): div/rem =
  `bne res,zero,+8; unimp`; shift = `li t0,W; bge res,zero,+8; unimp; blt res,t0,+8; unimp`
  (t0 = compiler scratch, never allocated). **Both new-op blocks run before the
  `width < 8 && is64` round-trip early-return** — that early-return is ADD/SUB/MUL-only and would
  otherwise swallow the width-4 div/shift checks on RV64 (checking "does the divisor fit in 32
  bits" instead of "is it zero").
- **riscv32 width 8:** still skipped at lowering (rv32 i64 gap, §4d) — 32-bit div/shift checks
  work natively.

**Invariants pinned by the new gate corpus** (8 new `test/san/` files, all in `make test-san`):
`san_ok_divshift.c` (non-zero divisors incl. −1, counts 0..30/0..62 — counts 4..30 in particular
false-trapped while the bound was the byte width), `san_trap_{divzero,remzero,shiftcount,
shiftcount_neg,shiftcount64}.c` (runtime zeros/counts via volatile loads so no pass can fold them
away; negative count and width-8 bound get their own cases), and cross-ISA
`san_trap_cross_{divzero,shift}.c` (32-bit, all 3 ISAs × -O0..-O3 × raw+text under qemu;
`san_ok_cross_smoke.c` gained 32-bit div/rem/shift cases so the cross smoke exercises the new
emitters' skip path). `tools/san_sweep.py`'s cross-trap list extended accordingly.

**Pre-existing bug found and fixed on the way (not a sanitizer defect):** the **raw** AArch64
div/mod emitters were hardcoded to `udiv` (0x9AC00800) — every *signed* division on raw-AOT
aarch64 was miscompiled (e.g. `−100 / −7` → 1 instead of 14); the text path already selected
`sdiv` via `c->lowering.div_is_unsigned`. `aarch64_emit_div/emit_mod` now select the encoding from
that flag (`sdiv` = 0x9AC00C00); the dead `emit_idiv` helper got the correct sdiv encoding too.
Surfaced by the new `div32(-100,-7)` smoke case. (The original cross smoke had no division, which
is why it was never caught.)

**Known pre-existing issue (documented here, FIXED in Sprint 168 — §4g):** `san_ok_cross_smoke.c`'s `f64loop` case
failed at **-O2/-O3 on all cross ISAs** (returned 7; `f64loop(10) != 123450L`) — reproduced on
the pre-change file, so unrelated to this work. The sweep ran the ok-smoke at -O1 only (the
cross-trap files cover -O0..-O3), which is why the gate stayed green. Root cause: the OVF check
emitters clobbered their operand registers (assumed dead); -O2 LICM hoists a loop-invariant
addend out of the loop and the check destroyed it every iteration.

**Type-tag verifier (I2) extended for the new ops:** `ir.c` now prints `OVF_TRAP rN [ovf=K]` in
`-dump-ir`; `tools/verify/type_tag_verifier.py` I2 accepts `[ovf=3/4/5]` as a **pre-op** check —
it must sit immediately before its guarded DIV/MOD/SHL/SHR/SAR and check that op's src2, and the
`[ovf=5]` count tag may be a signed int *narrower* than the check width (int count on a long
shift). `[ovf=0/1/2]` keep the original post-ALU rule.

**Not yet started (roadmap items, unchanged):** the Phase 3 at-exit leak report in
`zero_rt/heap.c` (§4.3). (`-fsanitize-trap` diagnostics landed in the Sprint 167 follow-on —
§4f.)

ZeroCC today has **host-side** sanitizers only — `make asan` builds the *compiler* with
`-fsanitize=address,undefined`, which finds bugs in ZeroCC's own C, not in compiled programs.
It also has **target-side** instrumentation: `zerocc -fsanitize=undefined prog.c` (and the
`-fsanitize=address`, `-fsanitize=null`, `-fsanitize=vla-bound`, `-fsanitize=pointer-overflow`,
`-fsanitize=bool`, and `-fsanitize-trap` variants) emits `OP_OVF_TRAP`/`OP_ASAN_CHECK` checks
in both JIT and AOT paths across all 5 ISAs (see §4-as-built through §4m). This page
documents the design, the shipped mechanism, and the remaining scoped-out work.

### 4f. Sprint 167 — `-fsanitize-trap` runtime diagnostics (op + width + value report)

§4-as-built's open decision 4 ("no diagnostic at all in v1; a reporting hook would need the
runtime shim this design deliberately avoided") is now resolved **in the minimal-shim form**:
with `-fsanitize-trap` (which also implies the `-fsanitize=undefined` checks), every trap site
calls a small runtime reporter **before** the bare trap, so the user sees what fired:

```
zerocc: runtime error: signed integer overflow: 3000000000 cannot be represented in an 'int'
zerocc: runtime error: division by zero
zerocc: runtime error: negative shift exponent: -1
zerocc: runtime error: shift exponent 33 is too large for 32-bit type 'int'
```

followed by the per-ISA trap signal (SIGILL/`ud2`, SIGTRAP/`brk #0`) as the process death —
**GCC/Clang `-fsanitize-trap` semantics: report first, trap second.**

**The shim.** `__zerocsan_report(unsigned op, unsigned width, long value)` — op is the same
`ZC_OVF_OP_*` code that already rides `OP_OVF_TRAP.imm` (kept in sync by comment, 0..5);
`value` is the raw checked register (the overflow result; the count for shifts — contracted to
the check width when printed; the zero divisor for div/rem is passed but not printed, UBSan
parity). Site info is op-level only (no DWARF — decision 4 stands on the *file:line* axis; the
op+width+value report is the v1 scope).

**Runtime follows link mode (the §2 table, finally exercised):**
- **JIT `--run`:** the driver links a host-compiled copy
  (`zero_rt/jit/san_report_host.c` → `jit_san_report.o`, the `JIT_INT128_OBJ` pattern) and the
  JIT's abs-call relocation resolves it via `zero_cc_resolve_symbol`/`dlsym` at load.
- **AOT `-o` / `--zerocc-link`:** `san.o` is a member of all five `zero_rt_<isa>.a` fallback
  archives (already on the system/cross link line) — pulled in only when the report call is
  present, so flag-OFF builds are byte-identical in content.

**Stdio-free emission (the load-bearing constraint).** The reporter formats into a local
buffer and writes raw to fd 2 — **zero_rt's own `stdio.o` must never be pulled into
host-linked builds**: it defines `stdout`/`stderr`/`stdin` as data objects, and on
whole-archive-musl cross links (and any libc that materializes them) a pulled-in `stdio.o`
multiple-defines against the system libc (observed: the first implementation used
`fprintf`/`stderr` and every cross-ISA link failed). Hence:
- zero_rt-side copy (`zero_rt/core/san_report.c`) emits via `zeroc_rt_write(2, ...)` (the only
  member pulled in is `os.o`, all `zeroc_rt_*`-prefixed, no libc collisions);
- the host-side copy (`zero_rt/jit/san_report_host.c`) uses the host libc `write(2)`;
- both share the formatters via `zero_rt/core/san_fmt.h` (static inline; messages byte-identical).

**Trap-site emission (all **5 ISAs** × MC + text).** The report block sits **past the skip
branch** and immediately before the bare trap, so the fast path is byte-identical to the
no-report codegen: `…skip-branch; [mov value→arg; op/width→args; call __zerocsan_report];
<trap>`. The value move comes first (the checked register may *be* an ABI arg register, which
the op/width moves write). Raw-MC skip branches get their target patched to span block+trap
(x86 `rel8` backpatch with a range check; aarch64 `imm19` 2→6; riscv `imm13` 8→24). The text
paths get it for free (labels span the block).

**Frameless-function fix (found by the first test run).** A frameless/red-zone function with a
report call violates the call ABI: at the call site RSP is entry-RSP (8 mod 16), so
`call`-ing into a glibc function that stores 16-aligned (`movaps` against `rbp-0x80`)
**segfaults** — and the callee would clobber the red-zone locals. Fix in `lowering/core.c`:
the leaf scan now treats `OP_OVF_TRAP && c->sanitize_report` as a call (`is_leaf = false`),
which disables frameless/red-zone emission and gives the function a real (possibly 8-byte)
frame with 16-byte call alignment on every ISA. The no-report flag and flag-OFF builds are
untouched (the report call is an emitter-level artifact the IR scan couldn't see).

**Bugs caught while landing (all pinned by the sweep):** (1) x86 value-move ModRM had
reg/rm swapped (`mov rdi,rdx` instead of `mov rdx,rdi` — the count register read garbage);
(2) x86 `REX.W + B8/rd` is a 10-byte `movabs imm64`, not a 32-bit move — the no-REX
`BF/BE imm32` forms are the zero-extending 32-bit moves (the byte-move
`mov dil,ib` leaves bits 8–31 stale and the report's `%u` reads garbage); (3) the riscv raw
shift check used branch funct3 1 where **1 = BNE** (BLT is 4) — `bne count,32` never traps at
count 33; the text path's `blt` mnemonic was correct, which is why the raw/text split matters.

**Known pre-existing gap surfaced (not a Sprint 167 defect):** rv32 `long`-width
(`= 32-bit`-dividing) div/rem checks are missing — zerocc's rv32 `long` div lowers as an
unmarked 32-bit `DIV` with no `OP_OVF_TRAP` at all (the `int`-width case is checked). Same
class as the rv32 i64 gap (§4d): the rv32 width-8 div/shift checks wait on rv32 i64 lowering.

**rv32 static-musl link fix (forced by the raw-AOT zero_rt link):** `-fsanitize-trap`/sanitized
rv32 raw-AOT binaries pull `zero_rt_riscv32.a(int128.o)` into the static-musl link (for the
`zc_*128` helpers, and via musl vfprintf's dormant `U __divdi3` symbol-table entry, which only
becomes a real archive pull when some archive defines it). `int128.o` historically defined the
libgcc-ABI 64-bit div/mod wrappers, so both members got pulled and `__udivdi3`/`__umoddi3`
multiple-defined against the committed rv32 libgcc shim → 13 rv32 build-fails. Fix: the shim
(`tools/setup_musl_cross.sh`) now defines all four of `__{u,}divdi3`/`__{u,}moddi3` (the single
provider on the rv32 system link line), and `int128.c` guards the four wrappers out on rv32
(`#if !(defined(__riscv_xlen) && __riscv_xlen == 32)`); 64-bit targets keep them (harmless —
64-bit div/mod is native there and nothing references the names).

**Gate:** `tools/san_sweep.py` now runs every `san_trap_*` file with `-fsanitize-trap` in JIT
and AOT at -O0..-O3, asserting **both** the per-ISA trap signal **and** the
`zerocc: runtime error:` message on stderr; every `san_ok_*` must stay report-free and exit 0;
the cross battery adds `-fsanitize-trap` raw-AOT runs of `san_trap_cross_{int,divzero}.c` under
qemu on all 3 ISAs with the message assertion. `make test-san`: 608 ok / 0 FAIL (80 cross).

### 4g. Sprint 168 — the OVF check must not clobber live operands (the `f64loop` -O2/-O3 cross-ISA miscompile)

The compare-based overflow check on aarch64/riscv64/riscv32 computed its temporaries **inside
the operand registers** — the aarch64 ADD check literally read
`eor b, b, res` ("`b` (dead) is the scratch"), and riscv read `xor b, b, res` — on the
assumption that `a`/`b` (OVF_TRAP's `temp_src1`/`temp_src2`) were dead after the checked op.
They are not: those temps are ordinary live values. The assumption was invisible until **-O2
LICM hoisted a loop-invariant operand out of a loop**: `f64loop` (`long s = 0; for (...) s = s + 12345L;`)
returned **3440441** instead of 123450 at -O2/-O3 on aarch64/riscv64 (the hoisted `movz x2,
#12345` got re-XORed by the check each iteration) and **61725** (exactly half — 5 effective
iterations) on riscv32. x86-64 was immune: its check reads the CPU flags of the preceding
op into the reserved r10/r11 scratch, never touching operands. The bug is in the *emitters*,
not the optimizer — LICM doing its job exposed an emitter that assumed dead operands.

**The fix (all four non-x86 check sites: raw + text × aarch64 + riscv):** the check
temporaries now live in registers that LRA **never allocates to temps** — `x16`/`x17` (IP0/IP1)
on aarch64, `t3`/`t4` (28/29) on riscv — and are guaranteed distinct from `{res, a, b}`:

- ADD: `eor t, a, res; eor t2, b, res; and t, t, t2` (sign-bit test as before)
- SUB: `eor t, res, a; eor t2, a, b; and t, t, t2`
- MUL: `smulh/mulh t, a, b; asr/srai t2, res, sh; cmp/beq t, t2`
- width<8 round-trip: `sxtw/slli t, res; cmp/beq res, t`

`{res, a, b}` can only be allocated regs or `scratch_reg1/2` (x9/x10, t0/t1) when a
source/dest was **spill-reloaded** into scratch just before the trap site — which is why the
check scratch is the *other* reserved set (x16/x17, t3/t4), not the spill scratch. The same
distinctness rule moved the riscv shift-count bound from `t0` to `t4`: a spilled count sits in
t0, and `li t0, W` would have destroyed it (a latent false-positive in the same class).
The report block (Sprint 167) needed no change: it sits on the fatal path (traps immediately
after), where clobbering caller-saved regs before `brk`/`unimp`/`ud2` is harmless.

**Gate hardening:** `san_ok_cross_smoke.c` gained `f64loop_sub`/`f64loop_mul` (loop-based
sub/mul check computations under hoisting), `test/san/san_ok_hoisted_invariant.c` pins the
pattern host-side (JIT + AOT, all levels), and the sweep's cross battery now runs the ok-smoke
at **-O0..-O3** (not -O1 only, which had hidden this). `make test-san`: 644 ok / 0 FAIL
(98 cross).

---

### 4h. Sprint 169 — `-fsanitize=leak`: freestanding atexit leak report (no codegen)

The §4.3 workstream, shipped as designed: **no codegen at all** — the zero_rt heap's own
header bookkeeping is the detector. At exit, every block whose header still lacks the free
bit was still allocated; no per-`malloc` instrumentation, no reachability analysis (LSan-grade
stays out of scope).

**Mechanism (all in `zero_rt/`, compiled per-ISA by zerocc into the `zero_rt_<isa>.a`
fallback archives like every other runtime member):**

- `heap.c` gains the report: `zeroc_rt_leak_report_set(1)` registers an `atexit` handler
  that walks the arena (the same first-fit header walk the allocator uses), counts/prints
  live non-ignored blocks to fd 2 (stdio-free, `san_fmt_*` + `zeroc_rt_write(2, ...)` — same
  discipline as the Sprint 167 OVF report), and requests **exit code 23** (LSan's convention)
  via `zeroc_rt_set_exit_override(23)`. `exit()` (in `exit.c`) applies the override **only
  when the program itself would exit 0** — a real failure status is never masked.
- Intentional resident buffers: `zeroc_rt_leak_ignore(ptr)` (declared in zerocc's virtual
  `<stdlib.h>`, analogue of `__lsan_ignore_object`; up to 64 roots).
- **Enablement is link-time, not runtime**: the flag cannot be read inside the freestanding
  image, so the driver passes the requested entry wrapper to the own linker (`entry_wrapper`
  parameter of `zero_cc_link_exec[_pie]`). With `-fsanitize=leak`, the linker force-extracts
  the `zero_rt` member defining `zeroc_leak_main_wrapper` (a variant of
  `zeroc_main_wrapper` that calls `zeroc_rt_leak_report_set(1)` before `exit(main())`) and
  patches the `_start` stub to call it instead of `zeroc_main_wrapper`/`main`. No wrapper in
  the image → falls back to the normal auto-detection (flag silently a no-op).
- **Freestanding-only by construction**: host-linked and `--run` builds never link the
  zero_rt heap, so the flag is a no-op there (the driver prints a `note:` — use host
  LSan/Valgrind); `--zerocc-link --no-zerocc-rt` likewise notes and proceeds.

**Trap found while landing it — latent own-linker BSS overlap:** the first ignore test
segfaulted at exit: `exit()` jumped through a corrupted atexit pointer. The own linker's
section-merge loop advanced the output cursor for `SHT_PROGBITS` input sections but **not
for `SHT_NOBITS`** — every object's `.bss` got the same output offset, so objects with BSS
silently aliased each other's symbols. It was invisible for a year because only one
zero_rt object (`stdio.o`, 4 KB) ever had `.bss`; adding `g_leak_ignore[64]` to `heap.o`
made two BSS-bearing objects coexist (`g_leak_ignore` overwrote `g_atexit_fns[0]` with the
malloc'd pointer, which `exit()` then called). Fixed by advancing the cursor for NOBITS
merges too (address space without file content; the output `.bss` keeps `size = 0`,
`memsz` as its vsize). See `own-linker.md`.

**Gate:** `tools/verify/linker_tests.py` `case_leak_report()` — 5 ISAs (native + 4 qemu)
× 5 checks: leak → rc 23 + `zerocc: leak: 1 block(s), 64 byte(s)` line; all-freed → rc 0
silent; ignored block → rc 0 silent; leak + `return 7` → rc 7 (status kept) with report;
no-flag control → rc 0 silent. `make test-linker`: 49/49.

### 4i. Sprint 174 — Phase 4: RV32 64-bit integer sanitizer width-8 checks

With Phase 1 (pair arithmetic), Phase 2 (ABI calling conventions), and Phase 3 (libgcc div/rem) complete,
Sprint 174 implements Phase 4 of [rv32-i64-roadmap.md](./rv32-i64-roadmap.md): enabling width-8
`-fsanitize=undefined` / `OP_OVF_TRAP` on `--target riscv32`.

- **Bypass removed:** `c->isa == ISA_RISCV32 && w == 8` in `lowering/binop.c` is removed.
  Width-8 signed operations (`+`, `-`, `*`), compound assignments (`+=`, `-=`, `*=`, `/=`, `%=`, `<<=`, `>>=`),
  64-bit division/modulo by zero, and 64-bit shift bounds are now instrumented.
- **Backend interface:** `ZeroCCISABackend` extended with `emit_ovf_trap64` and `emit_ovf_trap64_asm` taking
  `(c, rlo, rhi, alo, ahi, blo, bhi, width, op)`. Implemented in `riscv64.c` (raw MC) and `riscv_asm.c` (text assembly).
- **Check algorithms:**
  - ADD64: $(A_{hi} \oplus Res_{hi}) \land (B_{hi} \oplus Res_{hi}) < 0$.
  - SUB64: $(Res_{hi} \oplus A_{hi}) \land (A_{hi} \oplus B_{hi}) < 0$.
  - MUL64: 32-bit fast-path if operands fit in signed 32-bit (`ahi == alo >> 31` and `bhi == blo >> 31`), else computes upper 64 bits $P_2, P_3$ via `mulhu`/`mulhsu`/`mulh`/`mul`/`sltu` using reserved scratch `t0, t2, t5`.
  - DIV/REM zero: `(rlo | rhi) == 0`.
  - Shift count: $0 \le count < 64$ using `li t5, 64; bge ...; blt ...`.
- **Liveness preservation:** `live_range.h` records `OP_OVF_TRAP`'s operands as uses (`is_def = false`), preserving
  all register allocations across the check. Spill reloads properly restore high halves into `t0`/`t1`/`t3`.
- **Gate:** `CROSS_WIDE_ISAS` in `tools/verify/san_sweep.py` extended with `"riscv32"`. `san_trap_cross_wide.c`
  traps with SIGILL (rc 132 / -4) across all optimization levels (`-O0..-O3`) in both raw and text paths under QEMU.

### 4j. Sprint 256 — Target AddressSanitizer (ASan) Shadow Memory & Redzones (`-fsanitize=address`)

Sprint 256 implements target-side AddressSanitizer (`-fsanitize=address`) for x86-64 in both JIT (`--run`) and AOT (`-S`, `-c`, `-o`) modes, bringing compiler-instrumented memory safety checks and stack redzones.

- **Driver & Options (`driver_opts.h`, `symbols.h`, `main.c`)**:
  - Flags: `-fsanitize=address` and `-fno-sanitize=address`.
  - Configures `comp->sanitize_address` in both JIT and AOT instances.
- **Shadow Memory Architecture (`zero_rt/core/asan.h`, `zero_rt/core/asan.c`, `zero_rt/jit/asan_host.c`)**:
  - Direct 8-to-1 byte scale mapping: `shadow_addr = (addr >> 3) + __asan_shadow_offset`.
  - 0: 8 unpoisoned bytes. 1..7: k unpoisoned bytes followed by redzone. Negative/0xF1..0xFF: poisoned redzones (stack left redzone 0xF1, stack right redzone 0xF3, freed heap 0xFD).
  - Pre-allocated 512 MB shadow memory mapping covering user addresses.
  - Runtime shims: `__asan_init()`, `__asan_poison_stack_var(addr, size, redzone_size)`, `__asan_unpoison_stack_frame(addr, total_size)`, `__asan_report_error(addr, size, is_write, ip)`, `__asan_check_memory_access(addr, size, is_write)`.
  - Host runtime twin for JIT (`zero_rt/jit/asan_host.c`) and freestanding/AOT twin (`zero_rt/core/asan.c`).
- **IR & Codegen Instrumentation (`lowering/mc/mc.c`, `asm_emitter.c`, `lowering/core.c`)**:
  - New opcode `OP_ASAN_CHECK` (`src/zero_cc/ir/ir.h`, `ir.c`) emitted for array indexing, pointer dereferences, and stores.
  - Optimizer preservation: classified as having side-effects in `opt_dce.c`, `opt_adce.c`, `opt_loop_delete.c`, `opt_loop.c`, and `opt_loop_unroll.c` to prevent check elimination at `-O2`/`-O3`.
  - Machine code lowering (`lowering/mc/mc.c`):
    - Dedicated scratch register model using only `%r10` and `%r11` (preserves all caller-saved registers during loop execution).
    - Checks `addr >> 3 + shadow_offset`; if non-zero, checks sub-byte remainder `(addr & 7) + size > shadow_byte`.
    - Supports JIT direct host pointers and AOT relocations (`R_X86_64_64` against `__asan_shadow_offset`).
    - Fatal path emits call to `__asan_report_error` followed by `ud2` / `_exit(1)`.
  - Stack redzone layout & unpoisoning (`lowering/core.c`):
    - Enforces frame pointer allocation (`omit_wanted = false`).
    - Padds stack buffers/arrays/structs with 32-byte redzones.
    - Emits `__asan_poison_stack_var` at function entry.
    - Emits inline machine code and assembly unpoisoning loops in the function epilogue before `leave`/`ret`.
- **Verification (`tools/verify/asan_tests.py`, `Makefile`)**:
  - Added `make test-target-asan` executing clean memory operations and buffer overflow trap tests across `-O0..-O3` in both JIT and AOT modes (16/16 green).

### 4k. Sprint 266 — Full UndefinedBehaviorSanitizer (UBSan) Soundness & Trapping Battery

Sprint 266 implements full GCC/Clang-compatible UBSan runtime checking and error reporting across all target ISAs:

- **Check Categories Added (`src/zero_cc/isa/isa_backend.h`)**:
  - `ZC_OVF_OP_NULL_PTR (6)`: null pointer dereference checking (`*p`, `p->field`, `*p = val`).
  - `ZC_OVF_OP_PTR_OVERFLOW (7)`: pointer arithmetic wrap-around checking (`ptr + offset`).
  - `ZC_OVF_OP_VLA_BOUND (8)`: non-positive runtime variable-length array bound evaluation (`size <= 0`).
  - `ZC_OVF_OP_BOOL_ENUM (9)`: invalid boolean value checking (`(unsigned)val > 1`).
- **Unified Diagnostic Reporting (`zero_rt/core/san_report.c`, `zero_rt/jit/san_report_host.c`)**:
  - Stdio-free formatting via `san_fmt.h` printing directly to stderr (`fd 2`) prior to hardware trap.
  - Generates standard GCC/Clang-compatible messages: `"zerocc: runtime error: null pointer dereference\n"`, `"zerocc: runtime error: variable length array bound evaluates to non-positive value\n"`, `"zerocc: runtime error: load of value <v> which is not a valid value for boolean type\n"`, and `"zerocc: runtime error: pointer index expression overflowed\n"`.
- **Driver Flags & Lowering**:
  - Extended driver with `-fsanitize=null`, `-fsanitize=vla-bound`, `-fsanitize=pointer-overflow`, `-fsanitize=bool`, and `-fno-sanitize=*` overrides.
  - `-fsanitize=undefined` and `-fsanitize-trap` enable all undefined behavior checks.
  - Guarded loop auto-vectorization (`opt_vectorize.c`) against vectorizing safety-instrumented loops.
- **Verification (`test/san/`, `tools/verify/san_sweep.py`)**:
  - Added `san_trap_null.c`, `san_trap_vla_bound.c`, `san_trap_bool.c`, and `san_ok_ubsan.c`.
  - `make test-san` passes with 612 ok, 0 FAIL (592 flagged runs).

---

## 1. What `zero_san` is (and isn't)

- **It is codegen-first, not a runtime.** The trap/handler runtime is trivial; the value and
  the cost are in a **compiler instrumentation pass**. Do not frame `zero_san` as "a runtime".
- **Layout** (mirrors `zero_rt/`, see [Zero_RT](./zero-rt.md)):
  - `zero_san/` at repo root (sibling of `zero_rt/`) — the runtime artifact, if any.
  - `src/zero_cc/san/` (or woven into `src/zero_cc/ir/` / `src/zero_cc/isa/`) — the codegen pass.
  - Shared ABI header `zero_san/san.h`, analogous to `zero_rt/rt_os.h`.
- **Do not** create `src/zero_san/` for the runtime; the runtime is a root-level archive like
  `zero_rt.a`.

## 2. Runtime follows link mode

The target runtime follows the link mode (the same split as [Zero_RT](./zero-rt.md)):

| Mode | Target runtime | `zero_san` trap target |
|---|---|---|
| JIT `--run` | host libc (via `zero_cc_resolve_symbol` / `dlsym`) | host function via a resolver shim |
| Host AOT `-o` | host glibc (system linker) | a tiny `zero_san.a` **or** a zerocc builtin |
| Freestanding `--zerocc-link` | `zero_rt.a` | a zerocc builtin (cleanest, works everywhere) |

**A zerocc builtin** (`__zerocsan_trap`, lowered to a trap/abort) is the recommended trap for
v1: one lowering, works in JIT + host AOT + freestanding, no separate `.a` to link.

**Caveats:** the JIT resolver's `dlsym(RTLD_DEFAULT)` is ambient-dependent; `zero_rt` (and thus
the freestanding path) sits on a thinner test track than the host path.

## 3. The check spectrum — where the cost actually is

| Check class | Mechanism | Cost | Class |
|---|---|---|---|
| **Signed integer overflow** | per-op codegen (`OP_OVF_TRAP`) | **Low** | v1 |
| **Alignment** | per-access (size in opcode) | Low, **but non-conformant to trap on x86** | excluded from v1 |
| **Type-based bounds** | thread array-length to codegen, all backends | **High**, and *inherently partial* (array-lvalues only, not pointers) | later / parked |
| **Leaks** | allocator + at-exit (in `zero_rt/heap.c`) | Low (freestanding), **no codegen** | later, separate |
| **ASan** | shadow memory + per-access ×3 + redzone allocator | **Major** | **shipped** — Sprints 256/268/271, all 5 ISAs (§4j/§4l/§4m) |
| **LSan-grade** | shadow memory + per-access tracing + DWARF emitter | **Major** | **out of scope** — no DWARF emitter yet; see §8 |

Two structural facts drive the costs:
- **The per-access surface is the wall.** There are ~49 memory-access emission sites in the
  x86-64 backend alone; a per-access sanitizer touches all of them, ×4 for the four target ISAs
  (`x86_64`, `aarch64`, `riscv64`, `riscv32` — see [ISA Backends](./isa-backends.md)).
- **LSan-grade requires ASan's shadow memory** (pointer provenance for the reachability scan),
  so "full LSan" and "full ASan" are the *same* infrastructure. They are not independently cheap.
- **Leaks are a different class** (allocator + at-exit, not per-instruction codegen) — see §4.3.

## 4. v1 design: signed-integer-overflow (corrected scope)

**Scope correction (re-review):** v1 is **signed-integer-overflow only**. The original
"overflow + alignment" scope is *shrunk* because a **trapping** alignment check is
**non-conformant on x86-64** (unaligned access is legal there, just slow — which is exactly why
GCC keeps UBSan's `alignment` check *opt-in*). Alignment is dropped from v1.

**Mechanism:**
- New `OP_OVF_TRAP` IR op carrying the result temp + width (reuse the existing
  [`Instr.width`](./ir-and-regalloc.md) field *on the check op*). Emitted at lowering
  **immediately after** a signed narrow `add`/`sub`/`mul`.
- **The arithmetic op itself must NOT be width-marked** — the width-extension pass would
  clobber the overflow (truncate to N bits) before the check could observe the raw wide result.
- **Two emitters (correction):** the check must be lowered in **both** the JIT byte-emitter
  (`x86_emit_*`, raw `me_emit_u8` bytes) **and** the AOT asm-emitter (`x86_emit_*_asm`, driven
  by `asm_emitter.c`). The earlier "one shared lowering covers both" assumption was **wrong**;
  these are two paths that can drift.
- **Trap:** a zerocc builtin `__zerocsan_trap` (print + abort).
- **Reuses** the `zc_ovf_*` primitives already proven by `__builtin_{add,sub,mul}_overflow` in [`src/zero_cc/ir/lowering/builtins/builtins.c`](../../src/zero_cc/ir/lowering/builtins/builtins.c).
- **Flag:** opt-in (`-fsanitize=undefined` for GCC parity, or `-fsafety-checks`); **not**
  default-on for users.
- **Report:** op-level only (no file:line — ZeroCC emits **no DWARF** today).

### 4.1 Soundness invariants (traced and confirmed)

The check is **sound** (fires iff a real signed overflow) because, at the point of the op:
1. **Every integer ALU op is REX.W 64-bit** (`addq`/`subq`/`imulq`), so the full 64-bit
   pre-truncation sum is in the destination register.
2. **The clean-value invariant holds at every value origin** — local/global loads, `*p`
   deref, subscript, and call returns are all sign/zero-extended via
   `zero_cc_emit_int_extend`; **arithmetic results are deliberately NOT re-extended** (raw wide
   sum). So the operands at the op are clean sign-extended N-bit values, and the result is the
   raw wide sum → comparing it against the N-bit **signed** range fires **iff** a real signed
   overflow occurred. (Unsigned overflow is defined wrap → no trap.)
3. **Conformance:** signed integer overflow is undefined behavior (C 6.5p2), so trapping on it
   is conformant.

**The empirical backstop:** run the [c-torture gate](./c-torture-gate.md) and `make test-opt`
**with the flag ON**. Any spurious abort on a *valid* test = an unsound check. This is both the
soundness proof and a persistent test-harness config. (Exotic value producers — complex/vector
lanes, VLA-sized temps — were not individually traced, but a missed path would surface as a loud
conformance failure, not a silent miscompile.)

### 4.3 Leaks are a separate, cheaper, non-codegen workstream

Leaks do **not** fit `OP_OVF_TRAP` (they're about allocation *lifetime*, not a single
instruction). `zero_rt/core/heap.c` is a 180-line single-arena allocator (one
`malloc`/`calloc`/`free`/`realloc`) and `zero_rt/core/exit.c` has a working `atexit` list +
exit wrapper, so a **crude "still-allocated-at-exit" detector** is cheap: tag live blocks,
report them at exit, with a root/ignore set for intentional resident buffers. It is
**freestanding-only** (the host path uses host libc → use host LSan/Valgrind; short-lived
`--run` tests don't care about leaks) and needs **no codegen**. LSan-grade (reachability) is
ASan-class and stays out of scope.

**SHIPPED in Sprint 169** — see §4h. As designed: no codegen, the allocator's own header
bookkeeping is the detector, freestanding-only, with the ignore set (`zeroc_rt_leak_ignore`,
analogue of `__lsan_ignore_object`).

## 5. Phased roadmap

| Phase | Scope | Cost | Value tag |
|---|---|---|---|
| **1 — v1** | Signed-int-overflow, x86-64, *both* emitters, opt-in, checks-on validation | Small-to-medium, low-risk (additive) | **Optional** — architecture de-risk + freestanding-debug niche |
| **2 — bounds** | Thread array-length to codegen, 3 backends, array-lvalue-only (partial) | Large, cross-cutting | Parked — only if v1 proves out *and* there's demand |
| **3 — leaks** | Crude at-exit report in `zero_rt/heap.c` + root/ignore set. No codegen | Low (runtime-only) | Later — once the freestanding path is a real deliverable |
| **ASan** | Shadow memory + per-access ×3 + redzone allocator + DWARF | Major, high-risk | **Shipped** — Sprints 256/268/271, all 5 ISAs (§4j/§4l/§4m) |
| **LSan-grade** | Shadow memory + per-access tracing + DWARF | Major, high-risk | **Out of scope** — re-enter only if the goal shifts to "production toolchain" |

## 6. Gating — when this actually starts

`zero_san` Phase 1 (signed-integer-overflow) shipped in **Sprint 116**; the remaining
prerequisites that were tracked before it shipped are now **complete**:

1. ✅ **Conformance `REJECT` burn-down (Completed in Sprint 89):** `REJECT` is now **0** and
   `MISCOMPILE` is **0** across the entire 3,940-test `c-torture` corpus (**3,676 `PASS`** as of
   Sprint 109; see [c-torture Conformance Gate](./c-torture-gate.md) — since raised to **3,740
   `PASS`** at Sprint 115l, still 0/0).
2. ✅ **Header-monolith modularization (Completed in Sprints 76–83):** `preprocessor.h`
   (`preprocessor.c` + `virtual_headers.h`), `definitions.h` (`decl_struct.c`, `decl_local.h`,
   `type_parser.h`), `compile_unit.h` (`compile_unit.c`), and
   `lowering/expr.c` (`lowering/{expr,call,builtins/builtins,assign/assign,binop}.c`) are now split
   into dedicated translation units (see [Architecture](./architecture-pipeline.md)).
3. ✅ **`SKIP-TARGET:int128`:** effectively closed — the cross-ISA `__int128` gate
   (`make test-isa128`) is green (144/144); residual c-torture `SKIP-TARGET` entries are
   explicit DejaGnu target/extension skips.

The companion "compile a real project" differential gate remains open in parallel (it is a
higher-value miscompile oracle than target-side sanitizers) but is no longer a hard blocker for
`zero_san` — Phase 1 is promoted to **Current Priorities #1** in
[`docs/development_plan.md`](../development_plan.md).

> **Re-evaluated (promoted):** `zero_san` Phase 1 (signed-integer-overflow) is now **Current Priorities #1** in [`docs/development_plan.md`](../development_plan.md), started under clause (a) above (architecture de-risking) — the real-project differential gate remains open in parallel and is no longer a hard blocker. The companion canary-stack work (`-fstack-protector`) is Current Priorities #2 and follows this page’s *runtime-follows-link-mode* pattern (cookie/`__stack_chk_fail` in `zero_rt` for the freestanding path).

## 7. Open decisions

1. ~~**Trap:** zerocc builtin vs a `zero_san.a`.~~ **Resolved (Sprint 116): neither** — a bare
   `ud2` inline in both emitters (see §4-as-built): no symbol, no archive, works everywhere.
2. ~~**Flag name:** `-fsanitize=undefined` vs a custom `-fsafety-checks`.~~ **Resolved:
   `-fsanitize=undefined`** (GCC drop-in; only the overflow check is implemented under it).
3. ~~**Persistent checks-on test config.**~~ **Resolved: yes** — `make test-san`
   (`tools/san_sweep.py`, `test/san/`), the flag-ON soundness gate; c-torture + test-opt stay
   the flag-OFF conformance backstop.
4. ~~**Report:** op-level for v1, defer DWARF.~~ **Resolved: op-level** (the trap is a bare
   `ud2` — no diagnostic at all in v1; a reporting hook would need the runtime shim this design
   deliberately avoided). **Extended (Sprint 167, §4f):** `-fsanitize-trap` brings the shim
   back in minimal form — `__zerocsan_report(op, width, value)` prints a UBSan-style line to
   stderr before the bare trap (report first, trap second, per-ISA signal kept). Site info
   stays op-level: no file:line until a DWARF emitter exists.

### 4l. Sprint 268 — Target-Side AddressSanitizer (ASan) Multi-ISA Raw Emitters (AArch64 & RISC-V 64)

Sprint 268 brings full Target-Side ASan (`-fsanitize=address`) support to AArch64 and RISC-V 64:
- **`OP_ASAN_CHECK` Raw & ASM Emitters**: Implemented in `aarch64.c`, `aarch64_asm.c`, `riscv64.c`, `riscv_asm.c`. Computes shadow address `(addr >> 3) + __asan_shadow_offset`, checks poisoned byte, and reports stack/global buffer overflows.
- **Stack Redzone Unpoisoning on Exit**: Implemented multi-ISA epilogue unpoisoning loops in `lowering/core.c` and `asm_emitter.c` for x86-64, AArch64, and RISC-V 64 with zero-shadow check guard (`cbz x17` on AArch64, `beqz t4` on RISC-V 64, `testq %r10, %r10` on x86-64) to safely skip non-poisoned functions.
- **Early `__asan_init` Entry Hook**: Emits `ir_emit_call(c, "__asan_init")` at `main` entry so shadow mapping is initialized deterministically before any stack unpoisoning occurs.
- **Verified**: Fully verified under QEMU on stack overflow (`asan_overflow.c`), global overflow (`asan_global_overflow.c`), and clean execution (`san_ok_no_overflow.c`). Passed full `san_sweep.py` battery (786 ok, 0 FAIL).

### 4m. Sprint 271 — Target-Side AddressSanitizer (ASan) AArch32 Multi-ISA Completion

Sprint 271 completes the 5-ISA target ASan matrix by adding AArch32 raw and assembly emitters:
- **AArch32 `OP_ASAN_CHECK` Emitter**: Implemented raw binary machine code and text assembly emission in `src/zero_cc/isa/aarch32/aarch32.c`. Computes shadow byte address `(addr >> 3) + __asan_shadow_offset`, loads shadow byte, and checks poisoned state `(addr & 7) >= val`.
- **AArch32 Epilogue Unpoisoning Loop**: Implemented stack frame unpoisoning epilogue loops in AArch32 with zero-shadow check guards in `lowering/core.c` and `asm_emitter.c`.
- **Runtime Normalization**: Normalized `zeroc_rt_mmap` signatures across 32-bit and 64-bit architectures in `zero_rt/rt_os.h`, `zero_rt/linux/os.c`, `zero_rt/baremetal/os.c`.
- **Verified**: Full 5-ISA ASan matrix (x86-64, AArch64, AArch32, RISC-V 64, RISC-V 32) passes 38/38 in `tools/verify/asan_tests.py`.

## 8. Why LSan-grade reachability is out of scope (cost decomposition)

**Target-Side AddressSanitizer (ASan) is shipped** across all 5 ISAs (x86-64 Sprint 256,
AArch64/RISC-V 64 Sprint 268, AArch32 Sprint 271 — see §4l/§4m), verified 38/38 in
`tools/verify/asan_tests.py`. ASan itself required per-access codegen (~49 memory-op sites
in x86-64 ×3 ISAs), shadow memory per-ISA, a redzone allocator, stack-frame redzone
instrumentation, and runtime shims — all implemented.

**LSan-grade reachability** (heap leak detection via object-graph tracing) remains out of scope.
It is a *separate, cheaper, non-codegen* workstream: leaks are about allocation *lifetime*, not a
single instruction, so they don't fit `OP_OVF_TRAP`. `zero_rt/core/heap.c` (a 180-line single-arena
allocator) plus `zeroc_rt_leak_ignore` / at-exit reporting cover the freestanding leak-report
use case (shipped Sprint 169, §4h). Full LSan reachability requires shadow memory + per-access
tracing ×5 ISAs + a DWARF emitter for useful reports — ZeroCC does not currently emit DWARF,
and the risk × opportunity cost is unfavorable: rewriting every memory op in five backends is
disproportionately likely to introduce the exact miscompiles this project exists to prevent.
Re-enter only if the goal shifts from "correct multi-ISA research compiler" to "production
toolchain for large codebases," where leak reachability becomes table stakes.

---

## 9. Related

- [Two-Pass IR & Register Allocation](./ir-and-regalloc.md) — `Instr`, the `width` field, temp-id budget.
- [Multi-ISA Backends](./isa-backends.md) — the JIT/AOT dual emitters; per-ISA cost of per-access work.
- [SysV AMD64 ABI](./abi-sysv-x86_64.md) — the call/return conventions the clean-value invariant rides on.
- [Zero_RT](./zero-rt.md) — the runtime model `zero_san` mirrors; the freestanding leak-detection home, and where bundled musl ASan (Sprints 912–914: stack/global, live heap bounds, freed-heap quarantine) is documented.
- [c-torture Conformance Gate](./c-torture-gate.md) — the soundness proof (run with checks ON).
- [Build & Verification](./build-and-verification.md) — the verification gates; the checks-on harness config.
