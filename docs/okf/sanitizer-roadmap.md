---
type: Concept
title: Target-Side Sanitizer (zero_san) Design & Roadmap
description: Analysis and phased roadmap for the implemented target-side safety-check feature (zero_san) — v1 codegen-first signed-integer-overflow checks (`OP_OVF_TRAP`, both x86-64 emitters) SHIPPED in Sprint 116; cross-ISA extension shipped Sprints 163/166/174; div/zero/rem/zero/shift-count traps shipped Sprint 166; `-fsanitize-trap` reporting shipped Sprint 167; `-fsanitize=leak` freestanding atexit report shipped Sprint 169; full UBSan (null/vla-bound/ptr-overflow/bool) shipped across all 5 ISAs in Sprint 266; Target-Side AddressSanitizer (ASan) shipped across all 5 ISAs in Sprints 256/268/271. Bounds checking and LSan-grade reachability remain scoped out.
resource: sanitizer/roadmap
tags: [sanitizer, zero_san, codegen, ubsan, overflow, bounds, asan, lsan, leak, roadmap, design, safety]
timestamp: 2026-12-21T18:40:22Z
generated: antigravity-agent
verified: engineering-lead
status: active
---

# Target-Side Sanitizer (`zero_san`) — Design & Roadmap

Target-side sanitizers are **shipped**, not planned: ASan on all 5 ISAs, bundled-musl
ASan (x86-64), UBSan via `OP_OVF_TRAP`, `-fsanitize-trap` reporting, and a freestanding
leak report. This is distinct from host-side `make asan`, which builds the *compiler*
with `-fsanitize=address,undefined` and finds bugs in ZeroCC's own C (see
[Build & Verification](./build-and-verification.md)). Bounds checking stays parked and
LSan-grade reachability stays out of scope (§6).

`zero_san` is **codegen-first, not a runtime**: the trap/report runtime is trivial; the
value and cost are in compiler instrumentation. There is no `zero_san/` directory or
`src/zero_cc/san/` (the original layout sketch was never built): codegen is woven into
`src/zero_cc/ir/lowering/` + `src/zero_cc/isa/`, and the runtime lives in `zero_rt/`
(`core/asan.{c,h}`, `core/san_report.c`, `core/san_fmt.h`, `jit/asan_host.c`,
`jit/san_report_host.c`; see [Zero_RT](./zero-rt.md)). Flags parse in
`src/zero_cc/driver/driver_opts.h` (`sanitize_overflow/report/leak/address`) and
propagate to both JIT and AOT compiler instances in `main.c`; all are opt-in, never
default-on, and flag-OFF output is byte-identical (report/ASan runtime members are
archive-pulled only when referenced).

| Flag | Coverage | ISAs |
|---|---|---|
| `-fsanitize=address` (+`-fno-…`) | ASan shadow + stack/global redzones (§1) | all 5 |
| `-fsanitize=address` (bundled musl AOT) | + live heap bounds, freed-heap quarantine (§1.1) | x86-64 only |
| `-fsanitize=undefined` | signed overflow, div/rem-zero, shift count, null, VLA bound, pointer overflow, bool (§2) | all 5 |
| `-fsanitize=null` / `vla-bound` / `pointer-overflow` / `bool` (+`-fno-sanitize=*`) | individual UBSan categories | all 5 |
| `-fsanitize-trap` | implies the undefined checks; report-then-trap (§2.2) | all 5 |
| `-fsanitize=leak` | freestanding at-exit leak report, no codegen (§2.3) | `--zerocc-link` only |

## 1. ASan — shipped, all 5 ISAs (Sprints 256/268/271)

- **Shadow:** direct 8-to-1 mapping, `shadow = (addr >> 3) + __asan_shadow_offset`.
  Byte `0` = 8 addressable bytes; `1..7` = that many addressable then redzone;
  `0xF1`/`0xF3` = stack left/right redzone, `0xFD` = freed heap
  (`zero_rt/core/asan.h`). `__asan_init` mmaps the shadow trying 16 TB, then 2 TB,
  then 512/256/128 MB fallbacks (the old "pre-allocated 512 MB" line understated this).
- **Instrumentation:** `OP_ASAN_CHECK` (`src/zero_cc/ir/ir.h`) on array indexing,
  pointer derefs, and stores. It is classified side-effecting (DCE/ADCE/loop-delete/
  loop/unroll, `ir_opcode_class.h`) so `-O2`/`-O3` cannot eliminate checks, and
  auto-vectorization is guarded against instrumented loops (`vec_analyze.c`).
  Fast path: load shadow byte; if non-zero, slow check `(addr & 7) + size > shadow`.
  Fatal path calls `__asan_report_error(addr, size, is_write, ip)` then traps.
- **Stack:** frame pointer forced (`omit_wanted = false`); buffers/arrays/structs get
  32-byte redzones, poisoned at entry via `__asan_poison_stack_var`, unpoisoned by an
  inline epilogue loop before `leave`/`ret` on every ISA, guarded by a zero-shadow
  check (`testq %r10,%r10` x86-64, `cbz x17` aarch64, `beqz t4` riscv64) so
  non-poisoned frames skip it. `__asan_init` is emitted at `main` entry (Sprint 268)
  so shadow exists before any epilogue unpoisoning. Globals get a 32-byte tail
  redzone in the driver asm path (`driver_asm.h`).
- **Emitters:** raw + text per ISA — x86-64 (`lowering/mc/`, `asm_emitter.c`; scratch
  restricted to `%r10`/`%r11` so caller-saved regs survive loops; AOT relocates
  `__asan_shadow_offset` via `R_X86_64_64`), aarch64/riscv64 (268), aarch32 (271,
  raw+asm in `isa/aarch32/aarch32.c`; check is `(addr & 7) >= val`). Riscv32 shares
  the riscv emitter. Runtime twins: freestanding `zero_rt/core/asan.c`, host/JIT
  `zero_rt/jit/asan_host.c`; `zeroc_rt_mmap` signatures were normalized across
  32/64-bit in 271 (`rt_os.h`, linux/baremetal `os.c`).
- **Gate:** `make test-target-asan` (`tools/verify/asan_tests.py`): clean vs
  stack/global overflow at `-O0..-O3`, JIT + AOT, plus qemu cross runs. Residual:
  the cross battery covers aarch64/aarch32/riscv64 only — **riscv32 ASan has an
  emitter but no qemu gate case** (the Sprint 271 "38/38, full 5-ISA matrix" count
  is as-at that sprint, not the current gate shape).

### 1.1 Bundled musl ASan (Sprints 912–914, x86-64 only)

Documented in full in [Zero_RT](./zero-rt.md); summary: bundled static AOT
(`--sysroot` path, gated `sanitize_address && ISA_X86_64 && sysroot_path` in
`driver_opts.h`) links `asan_musl.o` — the libc-backed ASan source, resolving
`mmap`/`write`/`_exit` from musl; startup/alloc/exit stay musl's (912: existing
stack/global checks, installed checks `-O0..-O3` with empty `PATH`). 913 selects a
heap wrapper only when linking with the flag: delegates to pinned musl, left/right
redzones, size/alignment kept, failed `realloc` leaves the original intact, untracked
libc pointers pass to musl's private free/realloc/size entry points, range checker
visits every shadow byte touched. 914 quarantines freed/moving-realloc'd storage
(FIFO, ≤64 blocks or 1 MiB of requests; oversized bypasses; shadow cleared before
release to musl; drain on allocation failure) so instrumented accesses report
`heap-use-after-free` **only while quarantined** — after eviction/reuse a stale
pointer is indistinguishable by address. Exclusions: no leak checking, no new
intercepted routines, no inspection inside uninstrumented musl code, no detection
beyond the finite redzones, no other ISA, no host libasan requirement; unsanitized
links never select the wrapper.

## 2. `zero_san` UBSan — shipped, all 5 ISAs

One IR op, `OP_OVF_TRAP`, carrying check width in `Instr.width` and category in
`imm` (`ZC_OVF_OP_*`, `isa/isa_backend.h`): `ADD/SUB/MUL` 0/1/2, `DIV_ZERO` 3,
`REM_ZERO` 4, `SHIFT_COUNT` 5, `NULL_PTR` 6, `PTR_OVERFLOW` 7, `VLA_BOUND` 8,
`BOOL_ENUM` 9.

### 2.1 Coverage

- **Signed overflow** (`+ - *`, compound `+= -= *=`, `++`/`--`): emitted in
  `lowering/binop.c` (`zc_maybe_emit_ovf_trap`, `…_incdec`; compound sites in
  `lowering/assign/assign.c` incl. `member_apply_compound`, inc/dec in
  `lowering/unop.c` — local/global/deref/member/array-element). **Check width = the
  usual-arithmetic-conversion result width** (`zc_ovf_uac_width`: wider operand wins;
  equal widths require both signed), so `int + long` checks 64-bit — checking the
  narrower width false-traps valid code. Narrow lvalues promote: `short s=32000;
  s+=100;` is checked at width 4 and correctly does not trap. Array-element lvalues
  (`arr[i]`, `a[i][j]`, `p[i]`) carry the element type and **are** checked.
- **Div/rem-by-zero, shift count** (166): same UAC rule (signed only, widths 4/8);
  shift bound is `width*8` bits (32/64), not the byte width.
- **Null / VLA-bound / pointer-overflow / bool** (266): `*p`, `p->f`, `*p = v`;
  `size <= 0`; `ptr + offset` wrap; `(unsigned)val > 1`. `-fsanitize=undefined` and
  `-fsanitize-trap` enable all categories.
- **Trap instruction per ISA:** x86-64 `ud2` (SIGILL), aarch64 `brk #0` (SIGTRAP,
  rc 133), riscv `unimp` (SIGILL, rc 132), aarch32 via its backend trap. No
  `__zerocsan_trap` builtin and no `zero_san.a` — the bare instruction is what makes
  JIT + host AOT + `--zerocc-link` uniform (open decision 1 resolved a third way).

**Deliberately not checked** (skipped, never mis-checked): unsigned arithmetic/
div/mod/shift (defined wrap); pointer `++`/`--`/compound and decayed-array pointer
arithmetic (no signed-overflow semantics; wrap is the separate `PTR_OVERFLOW`
category); bit-fields, sub-byte, and `__int128` (widths the register model can't
express); float-RHS compound assignment (later truncation is a different category);
alignment (trapping it is non-conformant on x86-64, where unaligned access is legal
— GCC keeps that UBSan check opt-in; no `-fsanitize=alignment`/`bounds` flag exists).

### 2.2 `-fsanitize-trap` reporting (Sprint 167)

Report first, trap second (GCC/Clang semantics), e.g.
`zerocc: runtime error: signed integer overflow: 3000000000 cannot be represented in an 'int'`,
`division by zero`, `negative shift exponent: -1`,
`shift exponent 33 is too large for 32-bit type 'int'`, plus the 266 messages
(`null pointer dereference`, `variable length array bound evaluates to non-positive
value`, `load of value <v> which is not a valid value for boolean type`,
`pointer index expression overflowed`). Shim: `__zerocsan_report(op, width, value)`
— op is the `ZC_OVF_OP_*` code, value the raw checked register (overflow result;
shift count contracted to check width; zero divisor passed, not printed). Site info
is op-level only: **no file:line in reports** (a DWARF emitter now exists — see
[dwarf-debug-info](./dwarf-debug-info.md) — but sanitizer reports are not wired to
it; the original "no DWARF" premise is stale, the residual is real).

Runtime follows link mode: JIT links a host copy (`zero_rt/jit/san_report_host.c`,
resolved via `zero_cc_resolve_symbol`/`dlsym`); AOT/`--zerocc-link` pull `san.o`
from the per-ISA `zero_rt_<isa>.a`. **Stdio-free is load-bearing:** the reporter
formats to a local buffer and writes raw to fd 2 (`zeroc_rt_write` freestanding,
host `write(2)` in JIT, shared formatters in `san_fmt.h`, byte-identical messages).
Pulling zero_rt `stdio.o` into host/whole-archive-musl links multiple-defines
`stdout`/`stderr`/`stdin` against libc — observed when the first version used
`fprintf`. The report block sits past the skip branch, immediately before the trap,
so the fast path is byte-identical to no-report codegen; value move first (the
checked register may be an ABI arg register the op/width moves write); raw-MC skip
branches are backpatched to span block+trap (x86 `rel8` + range check, aarch64
`imm19`, riscv `imm13`), text paths get it from labels. A report call makes the
function non-leaf (`lowering/core.c` leaf scan): frameless/red-zone emission would
call at entry-RSP alignment (8 mod 16) and segfault in aligned-store libc code and
clobber red-zone locals.

### 2.3 `-fsanitize=leak` (Sprint 169, no codegen)

Freestanding only: the zero_rt heap's header bookkeeping is the detector
(`zero_rt/core/heap.c`, now 323 lines). `zeroc_rt_leak_report_set(1)` registers an
`atexit` walk of the arena; live non-ignored blocks are reported stdio-free to fd 2
and exit code **23** (LSan convention) is requested via
`zeroc_rt_set_exit_override(23)`, applied by `exit()` **only if the program would
exit 0** — a real status is never masked. `zeroc_rt_leak_ignore(ptr)` (virtual
`<stdlib.h>`, `__lsan_ignore_object` analogue, ≤64 roots) exempts intentional
resident buffers. Enablement is link-time: the driver passes an `entry_wrapper` to
the own linker, which force-extracts `zeroc_leak_main_wrapper` and patches `_start`
to call it; no wrapper in image → silently no-op. Host-linked/`--run` and
`--no-zerocc-rt` builds never link the zero_rt heap, so the flag notes and no-ops
(use host LSan/Valgrind). No reachability analysis — that is LSan-grade (§6).

## 3. Mechanism invariants (the traps that shaped the code)

- **Soundness:** every integer ALU op is full-width (REX.W on x86-64) and operands
  are clean sign-extended N-bit values (loads/derefs/subscripts/call returns extend
  via `zero_cc_emit_int_extend`; arithmetic results deliberately do not), so the
  raw wide result compared against the N-bit signed range fires iff a real overflow
  occurred (C 6.5p2 UB, so trapping is conformant). The arithmetic op itself must
  not be width-marked, or the extension pass truncates before the check sees it.
  Reuses the `zc_ovf_*` primitives proven by `__builtin_{add,sub,mul}_overflow`.
- **Placement:** overflow checks sit **after** the ALU op (x86 reads the CPU OF flag:
  `jno +2; ud2` width 8, sign-extension round-trip width 4); div/rem/shift checks sit
  **before** the guarded op — x86 `idiv` by zero raises #DE at the instruction, so a
  post-check is unreachable (aarch64/riscv div-by-zero are defined, but pre-op is
  uniform). The checked temp rides in `temp_dest`; liveness is safe because its last
  real use is the guarded op immediately after (post-shift placement read a dead,
  reused register). Type-tag verifier I2 encodes both rules: `[ovf=0/1/2]` post-ALU,
  `[ovf=3/4/5]` immediately pre-op checking that op's src2 (shift count may be a
  narrower signed int than the check width).
- **Pass interaction:** `opt_run_passes` runs after lowering, so adjacency depends on
  pass conservatism — `OP_OVF_TRAP` is in no LICM/CSE/GVN pure-op whitelist, DCE
  shares the checked op's dest liveness, `live_range.h` records operands as uses.
  Verified structurally and empirically (`san_trap_loop` traps `-O0..-O3` JIT+AOT).
- **Never clobber live operands (168):** compare-based checks on aarch64/riscv
  originally computed temporaries inside operand registers assumed dead; `-O2` LICM
  hoisting a loop invariant (`f64loop`) exposed it (3440441 vs 123450 aarch64/rv64,
  exactly half on rv32). Check scratch is now never-allocated registers distinct
  from `{res,a,b}` and from spill-reload scratch: `x16`/`x17` (aarch64), `t3`/`t4`
  (riscv; shift bound moved `t0`→`t4` for the same reason). x86-64 was immune (flags
  + reserved r10/r11). The report block may clobber — it is on the fatal path.
- **Emitter post-passes:** generic width-extension/spill store-back skip
  `OP_OVF_TRAP` (its `width` is check metadata; `width & 7` = 0 for width 8 made the
  extend emitters' 16-bit default truncate 64-bit sums). All 5 ISAs' extend emitters
  treat `width >= 8 || width == 0` as no-op/move. A 32-bit `mov` zero-extends —
  width-4 sign extension must be `movslq`/MOVSXD (c-torture `pr49123.c` regressed
  when the mask was mistaken for a bug).
- **Per-ISA check shapes:** aarch64 width 4 `sxtw/cmp/b.eq/brk`, width-8 add/sub
  `eor/eor/and/asr/cbz/brk` (register `cbz`, not flag `b.pl` — found under qemu),
  mul `smulh/asr/cmp`; riscv width-4-on-64 round-trip, else operand formula
  (`mulh/xor/and/srai/bge/unimp`). RV32 width 8 (174, after rv32 i64 phases 1–3):
  `emit_ovf_trap64[_asm]` pair checks — ADD/SUB on hi words, MUL64 32-bit fast path
  else `mulhu/mulhsu/mulh` upper-half with scratch `t0,t2,t5`, div/rem
  `(lo|hi)==0`, shift `0<=count<64`; spill reloads restore hi halves. Non-x86
  `OP_OVF_TRAP` carries both operand temps + op in `imm`, dispatched via vtable
  hooks `emit_ovf_trap[_asm]` (NULL on x86-64, inline in shared emitters). Both raw
  MC and text-asm emitters implement every check — two paths that can drift; a fix
  to one checks its twin.
- **Encoding pitfalls pinned by the sweep:** aarch64 `cmp Xn,#imm` is
  `0xF100001F | imm<<10 | Rn<<5` (the tempting form zeros the checked register);
  x86 MC compares use `0x83` imm8, never `0x81` with one immediate byte; x86 report
  value-move ModRM reg/rm order; `REX.W+B8` is 10-byte `movabs`, the 32-bit moves
  are no-REX `BF/BE`; riscv branch funct3 1 = BNE, BLT is 4. Pre-existing bugs found
  en route, fixed and pinned: aarch64 `emit_trap` now real `brk #0` (0xD4200000),
  riscv `emit_trap` was a float load (`0x00002007`, SIGSEGV) → `unimp`
  (`0xC0001073`); raw aarch64 div/mod hardcoded `udiv` (signed division miscompiled)
  → `sdiv` selected by `div_is_unsigned`; RV64 `lui`+`addi` immediate loader
  miscompiled `INT_MAX`-range constants (164; `addiw` fix, pinned
  `test/isa_qemu/16_imm32_edges.c`); ABI-arg pre-coloring (117, `LiveInterval.fixed_reg`,
  see [ir-and-regalloc](./ir-and-regalloc.md)); own-linker `.bss` NOBITS merge not
  advancing the cursor, aliasing BSS across objects (169, see
  [own-linker](./own-linker.md)); rv32 static-musl `__{u,}divdi3`/`__{u,}moddi3`
  single-provider shim vs `int128.o` wrappers (167).

## 4. Phase chronicle (collapsed)

| Sprint | Shipped |
|---|---|
| 116 | Phase 1: signed-overflow `OP_OVF_TRAP`, x86-64 both emitters, `-fsanitize=undefined`, `make test-san` |
| 117 | ABI parameter pre-coloring (riscv `int * long` clobber found by the cross smoke) |
| 161 | Overflow via `++`/`--`/compound assignment; shared `zc_ovf_uac_width` |
| 163 | Cross-ISA overflow (aarch64/riscv64/riscv32-w4), per-ISA trap signals, cross-trap qemu battery |
| 164 | RV64 imm32 loader miscompile fixed; rv32 width-8 blocked on rv32 i64 (see [rv32-i64-roadmap](./rv32-i64-roadmap.md)) |
| 166 | Div/rem-by-zero + shift-count, all 5 ISAs, pre-op placement; raw aarch64 `sdiv` fix |
| 167 | `-fsanitize-trap` reporting, stdio-free shim, frameless-function fix |
| 168 | Check must not clobber live operands (`f64loop` LICM miscompile); ok-smoke `-O0..-O3` cross |
| 169 | `-fsanitize=leak` freestanding atexit report; own-linker BSS overlap fix |
| 174 | RV32 width-8 checks (rv32 i64 Phase 4); `CROSS_WIDE_ISAS` += riscv32 |
| 256 | ASan x86-64: shadow, redzones, `OP_ASAN_CHECK`, `make test-target-asan` |
| 266 | UBSan null/VLA-bound/pointer-overflow/bool + individual flags, all 5 ISAs |
| 268 | ASan aarch64/riscv64 raw+asm, epilogue unpoisoning, `__asan_init` at `main` |
| 271 | ASan aarch32; 5-ISA emitter matrix complete |
| 912–914 | Bundled musl ASan x86-64: stack/global, heap redzones, quarantine UAF (§1.1) |

Historical gate counts in the pre-compression page (213/608/644/612/786 ok,
16/16, 38/38, linker 49/49) are as-at their sprints; current counts come from
running the gates, not this page. Prerequisites once gating Phase 1 (c-torture
REJECT/MISCOMPILE 0, header modularization 76–83, `SKIP-TARGET:int128`) all closed
before/at Sprint 116; see [c-torture-gate](./c-torture-gate.md).

## 5. Gates

- `make test-san` (`tools/verify/san_sweep.py` over `test/san/`, 44 files): the
  flag-ON soundness gate. `san_ok_*` must exit 0 with the flag at `-O0..-O3` JIT+AOT,
  behave identically without it, and stay report-free under `-fsanitize-trap`;
  `san_trap_*` must trap with the per-ISA signal at every level, and with
  `-fsanitize-trap` also print `zerocc: runtime error:`; cross battery compiles
  raw+text AOT for aarch64/riscv64/riscv32 under `qemu-*-static` (ok-smoke at
  `-O0..-O3`, trap files incl. wide/incdec/cassign/divzero/shift; trap runs assert
  signal, accepting `128+sig` or `-sig`). Runtime zeros/counts come via volatile
  loads so no pass folds them away. Riscv32 cross runs need `ZC_RV32_MUSL` outside
  the in-tree musl-cross libs. Detail: [build-and-verification](./build-and-verification.md).
- `make test-target-asan` (`tools/verify/asan_tests.py`) — §1. Bundled-musl ASan
  installed checks live with the sysroot/package gates ([zero-rt](./zero-rt.md)).
- `make test-linker` `case_leak_report()` — leak rc 23 + report, all-freed/ignored
  silent rc 0, leak + `return 7` keeps rc 7, no-flag silent.
- Backstops run flag-OFF: c-torture + `make test-opt` (conformance; a flag-only
  miscompile is invisible there, hence test-san), type-tag verifier I2 (§3).

## 6. Roadmap / remaining

| Item | State |
|---|---|
| Bounds (type-based array-length checks) | **Parked.** High cost, inherently partial (array lvalues, not pointers); re-enter only on demand. No flag exists. |
| Alignment | Excluded (non-conformant to trap on x86-64). |
| LSan-grade reachability | **Out of scope.** Needs object-graph tracing over ASan shadow ×5 ISAs + useful reports; §2.3 covers freestanding leaks. Re-enter only if the goal becomes production toolchain for large codebases. |
| Report file:line | Residual: reports are op+width+value only; DWARF exists but is not wired into sanitizer reports. |
| Bundled musl ASan beyond x86-64 | Not done (912–914 exclusions, §1.1); likewise heap/UAF coverage exists only there, not in freestanding/JIT ASan paths beyond stack/global. |
| Riscv32 ASan gate case | Missing from `asan_tests.py` cross battery (§1). |
| Unchecked widths/classes | `__int128`, bit-fields, sub-byte, unsigned, float-RHS truncation (§2.1) — skipped by design until the register model/reporting supports them. |

Cost framing that still holds: per-access instrumentation is the wall (~49
memory-access sites in the x86-64 backend alone, ×5 ISAs — see
[isa-backends](./isa-backends.md)); leaks were cheap precisely because they needed
no codegen. Runtime-follows-link-mode (JIT host shim via resolver, host AOT archive
member, freestanding `zero_rt`) is the pattern every category above ended up using;
the JIT resolver's `dlsym(RTLD_DEFAULT)` remains ambient-dependent.

## 7. Related

- [Zero_RT](./zero-rt.md) — runtime model, freestanding leak home, bundled musl ASan 912–914 in full.
- [Build & Verification](./build-and-verification.md) — `make test-san`/`test-target-asan` gate mechanics, host `make asan`.
- [Two-Pass IR & Register Allocation](./ir-and-regalloc.md) — `Instr.width`, reserved registers, ABI pre-coloring.
- [Multi-ISA Backends](./isa-backends.md) — JIT/AOT dual emitters, per-ISA cost.
- [SysV AMD64 ABI](./abi-sysv-x86_64.md) — call/return conventions the clean-value invariant rides on.
- [c-torture Conformance Gate](./c-torture-gate.md) — flag-OFF conformance backstop.
- [DWARF Debug Info](./dwarf-debug-info.md) — emitter exists; sanitizer reports not yet wired to it.
- [rv32-i64 Roadmap](./rv32-i64-roadmap.md) — the rv32 width-8 dependency (closed, Sprint 174).
- [Own Linker](./own-linker.md) — BSS merge and entry-wrapper mechanics behind §2.3.
