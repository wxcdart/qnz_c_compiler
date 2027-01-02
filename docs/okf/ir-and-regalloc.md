---
type: Concept
title: Two-Pass IR & Linear Scan Register Allocation
description: IR instruction format, in-stream call and inline-asm payload conventions, virtual register conventions, and linear scan register allocation constraints.
resource: middleend/ir-and-regalloc
tags: [ir, regalloc, ssa, registers, calling-convention]
timestamp: 2027-01-02T01:22:50Z
generated: antigravity-agent
verified: engineering-lead
status: active
---

# Two-Pass IR & Linear Scan Register Allocation

ZeroCC lowers AST nodes into an ISA-agnostic two-pass IR
(`src/zero_cc/ir/ir.h`) before optimization and register allocation. The IR
is a flat, non-SSA `Instr` array with implicit control flow; a CFG view,
per-temp type tags, and an error-returning verifier sit on top of it.
Pass invariants live in [Optimization Passes](./optimization-passes.md);
the textual form (`zir 1.0`, hosted registry, loader frame model) in
[IR Text Format](./ir-text-format.md). This page is the contract both rely
on. Numbers marked "as of" are historical; unmarked numbers are current
and checker-verified.

## Instruction representation (`Instr`)

Each `Instr` in the per-compiler IR arena is a packed 39-byte, 16-field
struct (Sprint 747 ratchet baseline; current layout in `ir.h`):

| Field | Type | Meaning |
|---|---|---|
| `op` | `uint16_t` | One of 546 opcodes (below); `OP__COUNT` sentinel excluded |
| `temp_dest`, `temp_src1`, `temp_src2` | `uint32_t` | Virtual register IDs; `TEMP_NONE` (`0x7FFFFFFF`) when unused. For `OP_CALL`/`OP_SYSCALL`/`OP_CLONE`/`OP_ASM`, `temp_dest` is an argument/operand **count**, not a temp (see call stream) |
| `cond` | `uint8_t` | Condition code for `OP_COND_SET`; reused as class/kind tag by pseudo-ops |
| `flags_out`, `flags_in` | `uint8_t` | Flags dependency registers (`REG_FLAGS` = 1, `FLAGS_NONE` = 0xFF, or 0; Sprint 1506 separated `REG_FLAGS` from `0xFF`) |
| `alias_group` | `uint8_t` | Restrict-pointer alias tracking (0 = unconstrained); call flags `ZC_CALL_FLAG_SIBLING`/`ZC_CALL_FLAG_MS_ABI` ride here on `OP_CALL` |
| `width` | `uint8_t` | C99 narrow-int width mark (below); reused as check metadata by `OP_OVF_TRAP`, stack position by `OP_CALL_ARG`, goto-label count by `OP_ASM` |
| `call_fp_regs` | `uint8_t` | `OP_CALL`: FP register-arg count for `%al` (0..8) |
| `call_ret_size` | `uint8_t` | `OP_CALL`: 9–16B struct/complex return size (0 = scalar) |
| `imm` | `int16_t` | Small immediate / frame offset / packed payload |
| `imm64` | `int64_t` | 64-bit immediate, stack offset, or symbol/template name pointer (`OP_CALL`, `OP_MOV_GLOBAL`, `OP_ASM`) |
| `label_idx` | `uint16_t` | Synthetic branch target label ID; packed side payloads on a few ops (e.g. `temp_expected` for `OP_ATOMIC_CMPXCHG[_BOOL]`, fixed-reg for `OP_ASM_ARG`) |
| `line`, `col` | `uint32_t`, `uint16_t` | 1-based source position |

Opcode families: data movement, arithmetic, bitwise, comparison, control
flow, calls plus the in-stream pseudo-ops, frame management, atomics, OS
syscall, scalar FP (incl. `OP_CVTSS2SD`/`OP_CVTSD2SS` lane-width
conversions and the Sprint 115m raw ABI-boundary ops
`OP_VLOADSS_RAW`/`OP_VSTORESS_RAW`/`OP_CVTTSD2SS`), 128/256/512-bit SIMD
and AVX-512VL/FP16 vector ops, computed goto
`OP_LEA_LABEL`/`OP_JMP_INDIRECT`, inline non-local jumps
`OP_SETJMP`/`OP_LONGJMP`, cross-scope `OP_NONLOCAL_GOTO` (restore the
hidden `(fp, sp-snapshot)` pair, then jump to the ancestor label), the
zero_san `OP_OVF_TRAP`, and GNU inline asm
`OP_ASM`/`OP_ASM_ARG`/`OP_ASM_LABEL`.

**Width mark.** `width` = 0 none; 1/2/4 signed byte/halfword/word;
8+1/2/4 unsigned. When set, the MC layer (`ir/lowering/mc/mc.c`), after
the op's own emission, extends `temp_dest` in place to 64-bit with the
proper sign, giving true N-bit wrap semantics. Set via
`ir_mark_last_width` from usual-arithmetic-conversion analysis — and
**never** for pointer results: `&expr` operands report no width, so
pointer arithmetic keeps its full 64-bit value (a stray mark would SEXT32
a pointer and truncate it; see the pointer-exclusion note in
[Frontend & Types](./frontend-and-types.md)). **Exception:**
`OP_OVF_TRAP` reuses `width` as check metadata (4 or 8) and must be
excluded from the extension post-pass in both emitters — with width 8 the
post-pass's `width & 7` mask yields 0 and the extend emitters' 16-bit
default path would truncate the 64-bit sum (Sprint 116).

Historical note: temp fields widened to 32-bit in Sprint 151b (packed
`Instr` was 29 bytes then; 39 bytes / 16 fields now). Post-lowering
renumbering by liveness compacts IDs to peak-live density (below).

## Opcode registration, verifier, and ratchet

- **Name table (Sprint 346).** `ir_opcode_name()` in
  `src/zero_cc/ir/ir_opcode_names.h`: one `case` row per `Opcode`, no
  `default:`, so `-Wswitch` warns when a new opcode has no row. The enum
  ends with the `OP__COUNT` sentinel (not an opcode).
- **Classifiers (Sprint 347).** `ir_opcode_is_float()`,
  `ir_opcode_is_simd()`, `ir_opcode_is_evex_vec()`, the `IR_OPF_*` bits
  and `ir_op_flags()` in `ir_opcode_class.h`; each switch lists every
  enumerator plus `OP__COUNT` with no `default:`.
  `zc_op_can_define_narrow_int()` and `cfg_is_terminal()`/`cfg_is_branch()`
  are exhaustive the same way. A new opcode without classification is a
  `-Wswitch` warning in each switch. The small pattern switch in
  `zc_next_canonicalizes()` keeps its `default:` by design (it matches
  only the six SEXT/ZEXT ops). Per-opcode arity rows in the classifiers, a
  `_Static_assert` on the table, and exhaustive backend emit switches are
  not done.
- **Frozen names (Sprint 405).** `tools/verify/opcode_names_baseline.txt`
  is append-only (507 names as of Sprint 405); removal or rename fails
  `tools/verify/opcode_table_check.py`. The textual IR is name-based, so
  enum renumbering cannot break the format — see
  [IR Text Format](./ir-text-format.md).
- **Signature table and verifier (Sprints 406–417, 431, 560).**
  `ir_opcode_sig.h` carries one signature row per opcode; all rows are
  reviewed (510 rows as of Sprint 560: 358 CORPUS, 152 HAND;
  `opcode_table_check.py` rejects UNREVIEWED/DRAFT/UNSEEN, so new opcodes
  land reviewed). `zc_ir_verify(buf, n, opts, list)` never prints, exits,
  or aborts; it reports into a caller-owned `ZcIrDiag` array (check_id,
  instruction index, opcode name, operand slot) and returns 0, 1, or -1
  (out of memory or limit); `ir_verify_instrs`/`ir_verify` are wrappers
  with the same output and `exit(70)`. Modes: INTERNAL (default for
  `-fverify-ir`), AOT_FULL (`ZC_VERIFY_IR_MODE=aot`; CI scan mode since
  Sprint 560), HOSTED_V1 (`ZC_VERIFY_IR_MODE=hosted`). In AOT_FULL and
  HOSTED_V1 the verifier checks operand shape against the signature table
  (opcode id in range, required operand present, NONE slot unset), the
  call-argument stream (below), width range (`ZC_V_WIDTH_RANGE`: arithmetic
  width in 0,1,2,4,9,10,12), flag-register sentinel range (`ZC_V_FLAGS_RANGE`,
  Sprints 1506/1541: `flags_out`/`flags_in` in `{0, REG_FLAGS, FLAGS_NONE}`;
  legacy `0xFE` retired in Sprint 1541), payload containment
  (`ZC_V_PAYLOAD`, Sprints 1532/1536/1538/1539/1540: `ZcOpSig` carries a
  5-bit payload mask naming which packed `Instr` payload fields an opcode
  may carry — all 5 bits are now populated and enforced in AOT_FULL so a `0`
  mask forbids every packed payload field: `OP_CALL` alone declares
  `ZC_SIG_PAYLOAD_CALL` (`call_fp_regs`/`call_ret_size`); 17 rows declare
  `ZC_SIG_PAYLOAD_ALIAS` (16 load/store forms + `OP_CALL`); 23 rows declare
  `ZC_SIG_PAYLOAD_WIDTH` (13 arithmetic ops, `OP_CMP`/`OP_CMP_ZERO`,
  `OP_CALL`/`OP_CALL_ARG`/`OP_CALL_RANGE`/`OP_ASM`/`OP_ASM_ARG`,
  `OP_OVF_TRAP`/`OP_ASAN_CHECK`, `OP_JCOND`); 172 rows declare
  `ZC_SIG_PAYLOAD_COND` (condition-code/branch ops, unsigned `OP_DIV`/
  `OP_MOD`, call/param/asm/FP metadata, masked V128/V256/V512 ops,
  predicated SVE ops); and 97 rows declare `ZC_SIG_PAYLOAD_IMM64`
  (immediates, frame/symbol/TLS/control offsets, imm-fold/row-base/
  scalar-loop-disp/matmul-nest/loop-idiom, call/asm/cmpxchg/asan/x87,
  V128/SVE/RVV ops); HOSTED_V1 keeps its stricter producer rules, INTERNAL
  is unchecked), and SVE operand roles (PTRUE/PFALSE/WHILELT/
  ST1 define no temp, other `OP_SVE_*` define `temp_dest`; predicates are
  not temps, so there is no predicate ordering check — Sprint 312).
  An indirect jump reaches only address-taken labels (`OP_LEA_LABEL`
  targets or labels named by a static table, data reloc kind 5 or 6);
  NULL opts keep the old every-label rule for direct API callers
  (Sprint 413). Unreachable blocks are counted warnings, not errors.
  NULL options are rejected (-1); `ZC_OPT_SKIP` prints a warning; both
  verify gates count ir-verify-note fallbacks (0 as of Sprint 431).
  Gates: negative suite `test/unit/ir_verify_negative_test.c`
  (reject cases name their check; accept cases pin the unchecked modes), mutation fuzz
  `tools/verify/ir_verify_fuzz.sh` (200000 inputs as of Sprint 415, no
  crash/sanitizer report/nondeterminism), corpus gate
  `make test-verify-ir-corpus` (c-torture compile+execute at -O2,
  AOT_FULL, 0 findings). Deferred: per-argument class, stack position,
  PARAM placement, RET class, operand class/width beyond the above; a
  per-temp class rule and a PARAM-in-prologue rule are not valid on the
  corpus (Sprint 417).
- **Hosted subset (Sprint 410; current count checker-verified).** 68
  hosted opcodes (59 producer / 9 loader-internal; integer and scalar FP
  work, plain control flow, calls, parameters; list in
  `tools/verify/hosted_v1_ops.txt`) carry the HOSTED_V1 bit in
  `ir_opcode_sig.h`; `opcode_table_check.py` keeps list and table equal,
  and `tools/verify/hosted_ir_registry_check.py` keeps the registry,
  hosted list, and signature rows consistent. In HOSTED_V1 mode
  `zc_ir_verify` rejects any other opcode (`ZC_V_OP_NOT_IN_MODE`) and
  requires the last reachable block to end in RET or an unconditional
  jump (`ZC_V_FALLS_OFF_END`). AOT_FULL and INTERNAL are unchanged:
  today's lowering ends every function with its exit label and leaves RET
  to the backend, so fall-off-end is legal there. This is the M1 loader
  trust boundary; see [IR Text Format](./ir-text-format.md).
- **Contract ratchet (Sprint 747, labeled as-of).**
  `tools/verify/ir_contract_check.py` quantifies structural contracts
  separately from cleanup items: 538 opcodes as of Sprint 747 (546
  current); 39-byte packed `Instr`, 16 fields; 32-bit temp ids with an
  unbounded (growable) temp TypeRef table since Sprint 1527
  (`temp_tag_cap: 65535 -> None`, `temp_type_ref: True`); `REG_FLAGS`
  separated from the flags-none value 255 in Sprint 1506 and legacy `0xFE`
  retired in Sprint 1541 (`flags_legacy_0xfe_allowed: False`); five
  pseudo-instructions `OP_CALL_ARG`/`OP_CALL_FPSLOT`/`OP_CALL_RANGE`/
  `OP_ASM_ARG`/`OP_ASM_LABEL` with verifier adjacency checks; payload
  schema since Sprint 1532 (`payload_schema_bits: 5`,
  `payload_call_ops: [OP_CALL]`, `payload_alias_ops:` 17 rows since
  Sprint 1536, `payload_width_ops:` 23 rows since Sprint 1538,
  `payload_cond_ops:` 172 rows since Sprint 1539,
  `payload_imm64_ops:` 97 rows since Sprint 1540,
  `payload_enforced_aot_full: True`,
  `payload_undeclared_ops: 545 -> 544 -> 528 -> 506 -> 343 -> 291 -> 292`
  (Sprint 1591 added payload-0 `OP_X86_CRYPTO128`), closing
  all 5 payload bits across all 546 opcodes so `0` forbids every packed
  payload field in AOT_FULL; 25 contracts at baseline; Sprint 1552 pinned
  the Sprint 1539 `binop.c` unsigned-mark reorder with
  `test/jit/bitfield_unsigned_divmod.c`).
  Cleanup
  items tracked separately (stale 51-opcode/32-byte/`TEMP_NONE (0xFFFF)`
  comments, duplicate `REG_FLAGS`). Any drift fails until the baseline
  moves with the change. Schema/payload separation from the packed
  `Instr` remains structural future work, not a comment cleanup.
- **Gate.** `make test-opcode-table` runs the README IR-count check,
  contract ratchet, and backend-matrix check with unit tests;
  `opcode_table_check.py` reports 546 opcodes, one name row each, all in
  the frozen baseline, all with a signature row.

## In-stream payloads: call stream and inline asm

Side tables keyed by instruction index are gone; payloads travel in the
instruction stream so arena-rebuilding passes need no index remapping.
Passes must keep each pseudo-op run adjacent to its anchor and never
delete, move, or reorder one without the other — the verifier's adjacency
checks and the DCE/CFG special cases exist to enforce this.

### Call-argument stream (`OP_CALL_ARG`/`OP_CALL_FPSLOT`/`OP_CALL_RANGE`)

- `OP_CALL`/`OP_SYSCALL`/`OP_CLONE`: `temp_dest` = argument count (not a
  destination temp); arguments 0 and 1 ride in `temp_src1`/`temp_src2`;
  each argument beyond the first two is one `OP_CALL_ARG` immediately
  following the anchor: `temp_src1` = argument temp, `cond` = class
  (0 int, 1 FP, 2 indirect callee, 3 sret), `width` = stack position
  (255 = register argument). `IR_CALL_MAX_ARGS` = 256,
  `IR_CALL_MAX_SITES` = 1024. (Sprints 151c, 152.)
- After the `OP_CALL_ARG` run, per-call metadata pseudo-ops may follow:
  `OP_CALL_FPSLOT` (`cond` = kind, 0 scalar or
  `ZC_FPSLOT_V128`/`V256`/`V512`; `imm64` = positive frame offset) and
  `OP_CALL_RANGE` (`width` = range_pos, `imm` = range_count, `imm64` =
  range_off) for FP/vector spill slots and range memory arguments.
- **Count invariant (verifier, Sprint 409):** in AOT_FULL and HOSTED_V1,
  each `OP_CALL`'s count (`temp_dest`) must agree with `temp_src1`/
  `temp_src2` presence and with the number of following `OP_CALL_ARG`s,
  and every `OP_CALL_ARG` must belong to a preceding
  `OP_CALL`/`OP_SYSCALL`/`OP_CLONE` (`ZC_V_CALL_ARGS`,
  `ZC_V_CALL_ARG_ORPHAN`). INTERNAL mode is unchanged.
- **Pass invariant:** passes that inspect `temp_dest`
  (`opt_temp_renumber.c`, `opt_copy_prop.c`, `opt_dce.c`, `live_range.h`)
  must exclude `OP_CALL`/`OP_SYSCALL`/`OP_CLONE`/`OP_ASM`, or sites with
  ≥ 16 (`VREG_USER_START`) arguments/operands have their count overwritten
  as a virtual register ID. Any annotation on `OP_CALL` (`call_fp_regs`,
  `call_ret_size`) must index the anchor position captured *before* the
  `ir_emit_call_arg` loop, never `ir_get_count(c) - 1` after it (that
  points at the trailing `OP_CALL_ARG`).
- Indirect calls: a general-expression callee (`a[i]()`, `p->cb()`,
  `(*fp)()`) lowers through the same machinery — callee value spilled,
  reloaded as the final `cond = 2` argument, `OP_CALL` with
  `fn_name == NULL`; return type (sret / 9–16B struct / float handling)
  comes from the semantic `TypeInfo` on the `NODE_CALL` node.
  Identifier-only intercepts (`__zerocc_syscall`, `__atomic_*`) still
  require a literal name. Dereferencing a function pointer yields the
  pointer itself, no memory load (Sprint 56).

### Inline-asm payload (`OP_ASM`/`OP_ASM_ARG`/`OP_ASM_LABEL`, Sprints 135, 154)

- **`OP_ASM` anchor:** `temp_dest = op_count`,
  `cond = has_memory | (is_goto << 1)`, `width = goto_label_count`,
  `imm = clobber_mask` (14-bit GPR pool mask),
  `imm64 = (int64_t)(intptr_t)template_str`. Operand cap
  `IR_ASM_MAX_OPERANDS` = 16, label cap `IR_ASM_MAX_LABELS` = 8.
- **`OP_ASM_ARG` run** (`op_count` ops immediately after the anchor, GCC
  template order: outputs first, then inputs): `temp_src1` = operand temp
  (value for `r`, address for `m`), `cond = ZeroCCAsmOpKind`,
  `width` = C width in bits (0 for `m`), `imm` = matching digit (-1
  plain), `label_idx = fixed_reg + 1` (0 = none, 1..14 = hardware GPR
  index + 1).
- **`OP_ASM_LABEL` run** (after the arg run): `imm64` = goto label name
  pointer (parser `char[64]` storage), `label_idx` = resolved IR label.
- **Reader:** `ir_asm_args_collect(c, instr_index, &out)` reconstructs a
  stack `IRAsmArgs` view on demand; nothing is stored in a side table.
  DCE marks the pseudo-ops with side effects (never deleted
  independently); CFG includes the trailing run inside the `asm goto`
  block before terminating; renumbering rewrites `OP_ASM_ARG.temp_src1`
  through the standard operand loop.
- **LRA contract:** operand temps are `no_spill` (the template references
  them in a register at the site; pressure failure is the clean
  diagnostic `asm_pressure_fail`); fixed-register letters `a/b/d/S/D`
  pre-color via `fixed_reg` in the **hardware** index space
  (`x86_hw_reg_names` order — the backend `int_regs[]` pool order
  disagrees at indices 1–5); `forbidden_mask` = the asm's `clobber_mask`
  is OR'd onto each operand interval so no operand lands in a clobbered
  register (a fixed letter that is itself clobbered is an unsatisfiable
  reject, matching gcc's "impossible constraints").
  `regalloc_add_interval` must initialize every `LiveInterval` field —
  Sprint 135's first `no_spill` shipped uninitialized and `realloc`'d
  garbage false-rejected asm-free functions at `-O1+`.
- **Clobber pass** (post-`regalloc_allocate`): every non-operand interval
  live across the `OP_ASM` whose register is in `clobber_mask` is marked
  spilled. A clobbered `VREG_0`/`VREG_2` is a clean reject **only if the
  materializing return store can flow into the asm** — a store
  immediately followed by a jump (every return site) cannot, so the
  coarse [first-def, last-use] interval does not false-positive on
  early-return + later-rax-clobber shapes.
- **Emitters:** text (`emit_inline_asm_asm` in the per-ISA asm files)
  interpolates operand specifiers into the `.s` stream; the integrated
  assembler (`emit_inline_asm_mc`, Sprint 136) covers JIT (`--run`) and
  raw AOT (`ZC_RAW_AOT=1`).

## Temp-id space and liveness renumbering (Sprints 151b, 155)

Three disjoint ranges (`types/vregs.h`); pre-155 the float/special vreg
bank overlapped the first 19 user temp IDs and every pass special-cased
the collision.

- **User virtual temps:** `[VREG_USER_START, VREG_TAG_BIT)` =
  `[16, 0x40000000)`, allocated by `zc_alloc_temp` (skips `TEMP_NONE`),
  compactly renumbered into 16..peak-live before allocation.
- **Physical/ABI tokens** (carry `VREG_TAG_BIT = 0x40000000u`):
  `VREG_0..15` = `0x40000000 + 0..15` (GPR bank), `VREG_F0..15` =
  `0x40000010 + 0..15` (FP bank), `VREG_SP`/`VREG_FP`/`VREG_FLAGS` =
  `0x40000020 + 0..2`. Hardware index = `zc_vreg_hw_num(id)` (`id & 0xF`);
  compact slot = `zc_vreg_index(id)` in `[0, 35)`.
- **`TEMP_NONE` = `0x7FFFFFFFu`**, outside both ranges. Both constants
  stay in positive signed `int32_t`, so signed/unsigned conversions
  preserve the value and `> 0` / `!= TEMP_NONE` checks hold.
- `zc_temp_is_user` / `zc_temp_is_vreg` / `zc_temp_is_gpr_vreg` /
  `zc_temp_is_fp_vreg` / `zc_vreg_index` / `zc_vreg_hw_num` are the
  **only** sanctioned classification primitives; `temp < VREG_USER_START`
  style tests are unsound and must not return.
- **Always pass the `VREG_*` token, never a raw literal:**
  `regalloc_get_reg_for_temp` recognizes a fixed ABI register only via
  its tagged token; a raw `0`/`1`/`2` falls through to the allocation
  lookup and resolves to an arbitrary wrong register. Every site naming
  an ABI register by value (secondary struct-return chunk, return
  capture, 128-bit hi half, sret pair) must use the macro — the four
  literal sites c-torture caught copied the upper chunk of a 9–16B
  struct return from `eax` instead of `edx`.
- **Id reuse is the norm:** renumbering legally reuses dead IDs, so any
  analysis resolving a temp ID by scanning the whole function ("was this
  id ever defined by `MOV_IMM`?") is **unsound**. Resolution must be
  position-aware (walk the value-preserving chain backward from the
  consuming instruction), as in `lu_resolve_const`
  (`opt_loop_unroll.c`) and `resolve_const` (`opt_vectorize.c`); the
  unroller's header-defined-temp scan likewise stops at a redefinition
  of the ID.

**Renumbering pass** (`opt_temp_renumber.c`, Sprint 151b) runs per
function after AST lowering, before the optimizer pipeline:

- Throwaway LRA (`live_range_scan_ir` + `live_range_compute` on a scratch
  `RegAllocator`) derives true extended intervals (loop backedges,
  parameter pre-coloring at pos 0, call boundaries); raw first/last
  references are unsound for reuse.
- IDs recycle through free lists keyed by `(reg_class, type_tag)` — a
  compacted ID is reused only by the exact same class and tag, preserving
  the single-class-per-temp invariant and advisory tags (e.g.
  `zc_div_is_unsigned` signedness).
- Pre-rewrite verification checks pairwise disjointness of extended
  intervals for every remapped ID and validates untracked temps; it
  refuses to emit on any violation. The rewrite remaps `Instr` operands
  (including `temp_expected` packed in `label_idx` and `OP_ASM_ARG`
  temps), asm operand temps, and the tag table, and resets the next-temp
  counter to the compact peak-live top.
- The per-function limit is **peak simultaneously-live temps**
  (`peak_live >= 65535` refuses), not lowering churn. Churn proof
  (`test/jit/temp_renumber_churn.c`, Sprint 175): 131,093 churned IDs
  compact to peak 34; `ZC_RENUMBER_DEBUG=1` prints the `churn -> peak`
  line.
- The next-temp counter is monotonic through lowering (Sprint 153): do
  not reintroduce any per-statement temp-counter rewind — it breaks
  `next_temp_id > every temp id referenced in the IR` and the renumber
  backstop rejects the function.
- Base-register marker: `OP_FLOAD`/`OP_FSTORE`/`OP_LEA` take a base temp;
  the frame-pointer-base marker is `TEMP_NONE`, **not** a real temp id
  (routing it through `regalloc_get_reg_for_temp` yields a garbage
  register).
- Branchy compute/clamp/restore shapes (Sprint 69) miscompiled at `-O1`
  pre-LRA-rework and are treated as incidentally fixed by the
  Sprints 109/117/135 LRA work; the shape is pinned by
  `test/jit/lra_clamp_restore.c` under `make test-opt`. Branch-free
  algebra for lowering-internal clamps still stands.

**Thread-reentrant emission (Sprint 81).** All flat IR emission functions
take an explicit `ZeroCCCompiler *c` and access the arena directly; the
legacy `__thread` compiler global is eliminated. IR generation and
optimization are thread-reentrant.

## Per-temp value-type tags (Sprints 118–120, 754, 1527)

Explicit per-temp tags (indexed by temp ID, cleared per function in
`ir_reset()`) replace reliance on side-channels (width marks, producer
flags, `OP_OVF_TRAP` metadata). Sprint 1527 (Joint 6 ratchet) named the
packed tag `ZcTypeRef` at the IR API boundary and made the table
growable: capacity lives in a header word before the tag bytes
(`zc_temp_tags_free` releases it), reads never pass the high-water mark
so a previous function's tags cannot resurrect, and churned ids past
the old 65535 cap keep their tag for renumber pooling and codegen
readers. Renumber remaps through the API, not direct table writes.

- **Encoding:** class in low 4 bits (`ZC_TAGCLS_NONE/INT/UINT/FLOAT/
  INT128/UINT128/PTR`, plus `COMPLEX`/`VECTOR` since Sprint 120); width
  code in bits 4..6 (1B/2B/4B/8B/16B). For complex/vector the width bits
  carry the **element size** (float complex 4, double complex 8, vector
  lane 1/2/4/8/16). Accessors `zc_temp_tag` / `zc_temp_tag_set` /
  `zc_temp_tags_reset`.
- **Emission:** `lower_expr` wraps `lower_expr_body`, stamping each new
  temp from its frontend `TypeInfo` (`zc_tag_from_typeinfo`); address-form
  rvalues (complex, vectors, structs, decaying arrays) and pointers take
  `PTR`/`COMPLEX`/`VECTOR`; scalar int/float encode exact byte width. At
  every expression boundary `zc_temp_tag_check_flags` validates the
  producer flags against the semantic class (rate-limited warning,
  non-fatal). Handlers producing a narrower result than their operands
  must clear/set producer flags for the **result** type, and a 128-bit
  boolean must be reduced on both halves (`lo|hi`) — the flag check
  caught live `&&`/`||`, `++`/`--`, and ternary `__int128` bugs in
  zero_rt's own sources. Known gap from that era: brace-initialized
  `__int128` array elements lose their high half in the initializer
  walker (scalar initializers correct; pre-existing when recorded).
- **The mark is an op parameter, the tag is a value type** (Sprint 119;
  `zc_mark_extend` / `zc_tag_extend` / `zc_div_is_unsigned` /
  `zc_ovf_trap_width` / `zc_next_canonicalizes`, both emitters and
  `opt_constant_fold`):
  - *Extend:* a present width mark always wins (incl. bitfield bit
    widths 3..7 the tag cannot express; the mark is fresher than a tag on
    a reused ID). An unmarked op is extended in exactly one tag-driven
    case, the zero_san slot-steal (mark landed on the following
    `OP_OVF_TRAP`); the trap frame then emits the deferred extend
    **after** the check, where it is a provable no-op on surviving
    values, skipped if a matching in-place `SEXTn`/`ZEXTn` already
    canonicalizes. The two paths are disjoint.
  - *DIV/MOD signedness:* a present mark always wins; when silent, the
    dest tag decides **only at width ≥ 4** (sub-int division is signed
    int division; a compound-assign LHS tag is the assignment type, not
    the division type).
  - *OVF check width:* the tag is consulted only when it **agrees** with
    the instruction's check-width field (invariant I2).
  - Branchless-select scratch temps are stamped `INT(8)`.
  - `Instr.width` retirement was **retracted**: a temp ID can carry
    different marks across its lifetime, so the per-op mark is
    architecturally required. Producer flags are a frontend state
    machine (codegen reads them nowhere); the flag↔tag agreement check
    bounds them instead of a 430-ref migration.
- **Verification:** `tools/verify/type_tag_verifier.py` cross-checks the
  corpus at `-O0`/`-O2`/`-O3` against invariants I1 (width mark ↔ tag),
  I2 (`OP_OVF_TRAP` width + adjacency), I3 (FP ops/operands), I4 (128-bit
  ops/scalar views), I5 (in-place extend class), I6 (tag ↔ defining-op
  class), I7 (`COND_SET` 0/1 int dest), I8 (unsigned DIV/MOD), I9
  (report-only classification of unmarked narrow ALU ops:
  OVF-deferred / pre-canonicalized / load-store-discipline), I10
  (complex/vector address-form temps are never the dest of a scalar
  FP/128 value op). Sprint 754 adds report-only scalar-FP tag-retention
  coverage under `--ci`: a missing final tag for an eligible producer ID
  is a finding, not a failure; tag presence does not prove tag type, ID
  continuity, or lifetime; I1/I2/I3 behavior is unchanged. A hard check
  needs clean nonzero coverage at each level plus ID-continuity proof.
  IR dumps annotate `[w=N]`, unsigned DIV/MOD `[u]`, real opcode names,
  and a `# temp tags:` summary line.

## Special-op lowering invariants

### `OP_OVF_TRAP` — zero_san signed-overflow check (Sprints 116, 161, 163)

A **pure check** riding on the preceding signed `OP_ADD`/`OP_SUB`/
`OP_MUL` result (`-fsanitize=undefined`; x86-64 via OF, aarch64/riscv64/
riscv32-width-4 via compare-based lowering carrying
`temp_src1`/`temp_src2` + `imm = ZC_OVF_OP_{ADD,SUB,MUL}` through the
`emit_ovf_trap{,_asm}` hooks):

- **Shape:** `temp_dest` = checked result temp, sources `TEMP_NONE`
  (x86 form), `width` = check width 4 or 8 — the *conversion* width per
  the usual arithmetic conversions (`int + long` checks 64-bit);
  equal-width mixed signedness → no check; pointer/array operands and
  inexpressible widths (bit-fields, sub-byte, `__int128`) are skipped,
  not mis-checked. No sources → conservative pass treatment (in no
  LICM/CSE/GVN pure-op whitelist; DCE keeps/drops it with the checked
  dest's liveness).
- **Adjacency:** the check must stay adjacent to its ALU op (width 8
  reads the OF flag; narrow re-reads via sign-extension round-trip).
  The ALU op is **never** width-marked (clean-value invariant). Spilled
  dests map to the same scratch the ALU op wrote (`scratch_reg1`), the
  check's own scratch is `scratch_reg2`.
- **Emitter exclusions:** both emitters' width-extension and spill
  store-back post-passes **skip `OP_OVF_TRAP`**; re-storing where the
  check is skipped would write scratch garbage into the slot.
- **Scope:** lowering emits only for x86-64 in the x86 form, with a
  defensive ISA guard in the shared raw-emitter loop (x86 check bytes
  must never land in an aarch64/riscv binary); trap is `ud2` (SIGILL),
  no external symbol, works in JIT + host AOT + `--zerocc-link`.
- **Coverage (Sprint 161):** every spelling of the arithmetic — binary,
  `++`/`--`, integer `+= -= *=` at all lvalue sites — via
  `zc_ovf_uac_width` / `zc_maybe_emit_ovf_trap` /
  `zc_maybe_emit_ovf_trap_incdec`. Deliberately unchecked: unsigned
  lvalues, pointer arithmetic, bit-fields/sub-byte/`__int128`, float-RHS
  compound, decayed arrays. Array-**element** lvalues are checked.
  Narrow lvalues promote to `int` and check at width 4, so a store-back
  wrap is not a trap.
- **Gate:** `make test-san` (`san_ok_*` exit 0 + flag-OFF consistency;
  `san_trap_*` SIGILL at every -O level, JIT + AOT; cross-ISA qemu
  smoke). See [Build & Verification](./build-and-verification.md) and
  [zero_san roadmap](./sanitizer-roadmap.md).

### Parameter promotion, logical ops, computed goto, setjmp

- **`OP_PARAM_LOAD`:** eligible leaf functions bind incoming parameters
  to virtual registers instead of stack spills: `temp_dest` = dest temp,
  `imm` = ABI parameter register index (0–7), `imm64` = FP indicator.
  If `temp_dest` allocates to the identical ABI register the copy is
  omitted (0 instructions). Loop passes mark it with moving side effects
  (no hoist/sink across blocks). Pre-coloring rules are under
  *Register allocation*.
- **Logical `&&`/`||` (Sprint 41):** straight-line, no embedded
  branches: each operand via `OP_CMP_ZERO` + `OP_COND_SET(CC_NE)` to a
  0/1 temp, combined with `OP_AND`/`OP_OR`. Branch-based short-circuit
  confuses -O2/-O3 CSE/GVN/LICM. **Limitation:** no short-circuit — the
  right operand is always evaluated (`p && *p` with `p==NULL` derefs).
- **Computed goto (Sprints 84, 86):** `OP_LEA_LABEL` materializes a
  label's PC-relative address (`leaq disp32(%rip)` / `adr` /
  `auipc + addi`; patchers relocate uniformly with forward branches).
  `OP_JMP_INDIRECT` is a CFG terminal with edges to all candidate
  blocks and an invalidation boundary for DCE, GVN, loop optimization
  (`safe_loop = false`), and mem2reg. Live-range analysis treats it as a
  potential backedge and extends loop-carried intervals across it.
- **Inline setjmp/longjmp:** `<setjmp.h>` and `__builtin_setjmp`/
  `__builtin_longjmp` lower to `OP_SETJMP`/`OP_LONGJMP` with no runtime
  helper. Buffer is 3 words (frame pointer, resume PC, stack pointer)
  inside GCC's 5-word `jmp_buf`. Functions containing `OP_SETJMP`
  disable frame-pointer omission, skip mem2reg and LICM, treat
  `OP_SETJMP` as a call boundary and optimizer barrier, force
  call-spanning intervals to spill slots (`spill_across_calls`, so values
  survive `OP_LONGJMP` even if callees clobbered CSRs), and save/restore
  all architectural CSRs in their own frame (protecting their caller).
  `val == 0 ? 1 : val` normalization is branchless in IR.

### FP model boundary ops, `_Float16`, AVX-512VL, extended vector file

- **Raw FP ABI-boundary ops (Sprint 115m).** Scalar floats and doubles
  are double-width 64-bit patterns in FP registers on all five ISAs; the
  psABI non-variadic `float` traffic is a 32-bit pattern in the low
  half. The model never changes globally; conversion happens at call
  boundaries: `OP_VLOADSS_RAW` (raw 4-byte load, no widening),
  `OP_VSTORESS_RAW` (raw 4-byte store; callee prologue for `float`
  params, `_Complex float` return halves), `OP_CVTTSD2SS` (model double
  → ABI float before `ret`). Complements: `OP_CVTSS2SD` pulls a `float`
  return back into the model; caller-side narrowing is the converting
  `ir_emit_vstoress`. See [System V AMD64 ABI](./abi-sysv-x86_64.md) §1.
- **FP compound assignment through memory (Sprint 126)** must lower to
  FP load + scalar FP op at native width, never integer `DEREF` + `ADD`
  on IEEE bits; the RHS width decision uses captured `right_is_float`,
  not the flag LHS address lowering clobbers. A `float` element computes
  in double and narrows before the store so the result stays tagged
  double.
- **`_Float16` F16C (x86-64):** `ir_emit_cvth2d`/`ir_emit_cvtd2h` reuse
  `OP_CVTSI2SD`/`OP_CVTTSD2SI` with `imm == 1`, preserving register
  classing. **AVX-512VL masked ops:** `OP_V128/V256_CMP_MASK` dest is
  `REG_CLASS_GPR`, vector sources `REG_CLASS_VEC`; mask load/store base
  is GPR, store value VEC.
- **Extended AVX-512 file (xmm16–xmm31):** `x86_evex_ex` computes all
  three high register bits centrally (EVEX.R′/V′/X from bit 4; gather/
  scatter encode the VSIB index bit 4 in V′). Legacy SSE/VEX forms cap
  at register 15. `num_vec_regs` = 32;
  `TargetRegDesc.reserved_vec_mask` names registers the allocator must
  never hand out (zmm31 is the FP16-complex emitter's #UD-avoidance
  scratch; the current traits mask also reserves bit 13 — see *Stale /
  contradicted claims*). A VEC interval carries `vec_evex_only` when
  touched exclusively by EVEX-encoded ops (`ir_opcode_is_evex_vec`):
  non-EVEX-only temps stay in 0–15, EVEX-only may take 16–30; any doubt
  (call-arg row, asm operand, generic move) marks the temp mixed and
  keeps it low. The FP-alias check applies only below `num_fp_regs`.

### `VREG_2` and address-form aggregates

All 9–16B value passing uses canonical `VREG_2` for the second 8-byte
chunk (allocator maps it to `rdx` x86-64, `x1` AArch64, `a1` RISC-V);
DCE roots `VREG_0` and `VREG_2` live at function exit.

- **Immediate capture (Sprint 64):** `VREG_0`/`VREG_2` as sources live
  only until the next instruction that may reuse the physical register
  (including a plain address `ADD`/`LEA`). Copy/store of a 9–16B result
  captures the pair into fresh allocatable temps immediately.
- **Address form, not value pair:** dereference of a 9–16B struct
  pointer (Sprint 125), struct ternary/comma over 8B (Sprint 128), and
  struct assignment expressions over 8B (Sprint 153, value = destination
  address, enabling chained assignment) all yield the **address**;
  `ast_expr_is_struct_addr` routes them at the `> 8` threshold and
  consumers load each chunk from `ptr + i*8`. The `VREG_0`+`VREG_2`
  convention is a property of by-value call results only. Global struct
  returns follow the same split: ≤16B loads the pair from the global,
  >16B sret chunk-copies (Sprint 62).
- **Narrow tails (Sprint 71):** `zc_store_low_bytes` stores low
  `rem` (1..7) bytes; rem 3/5/6/7 spill to a scratch slot and copy
  byte-by-byte — never shift-immediates as allocatable temps.
  `zc_emit_mem_copy`'s `n % 8` remainder decomposes into 4+2+1 units
  advancing both pointers; the same completeness rule applies to every
  chunked struct-copy tail.
- **Static-local address-of (Sprint 72):** address-taken statics route
  to their stable `.data` object (mirror in/out skipped, pre-scan sets
  `static_addr_taken`); value-only statics keep the per-call mirror slot.

### `OP_SYSCALL` intrinsic (Sprints 43, 89)

`__zerocc_syscall(number, a, b, c, d, e, f)` lowers to `OP_SYSCALL`
(zero_rt OS boundary). Argument packing is identical to `OP_CALL`:
`temp_dest` = count (1–7, enforced at lowering), first two temps in
`temp_src1`/`temp_src2`, the rest in following `OP_CALL_ARG`s; result is
`VREG_0`. Clobber semantics = call semantics (recorded as a call
position; `spans_call` restriction applies; spilled args reload into
`scratch_reg2`). x86-64 argument moves are a push/pop parallel move,
never sequential `mov`s (an argument temp may share a register with
another argument's slot); SysV map `eax`=number,
`rdi`/`rsi`/`rdx`/`r10`/`r8`/`r9`=args 1–6 (`r10`, not `rdx`, for arg 4).
All five ISAs supported (`syscall` / `svc #0` x8 / `swi #0` / `ecall`
a7); a NULL `emit_syscall` slot is a compile error. Every `OP_CALL`
opt-pass special case includes `OP_SYSCALL` in parallel. Per-ISA maps:
[Multi-ISA Backends](./isa-backends.md).

## Register allocation rules (`src/zero_cc/ir/regalloc.h`)

Linear scan (Poletto & Sarkar) over sorted live intervals, table-driven
from `TargetRegDesc`/`TargetTraits` (Sprint 214): pool sizes, FP scratch
registers, reserved masks, alloc pools, and initial callee-saved masks
derive declaratively from traits (`XMM_COUNT` = 32); target frame
reservations (e.g. AArch32 r8–r10) stay out of lowering logic. Rationale
is compilation speed (single forward pass vs graph coloring) and fixed
scratch registers, so a spill never triggers a secondary spill. Keeping
loop variables off the stack is the passes' job (mem2reg, LICM); the
allocator does not rescue poor IR. The old "~2.8 ms, 78× faster than
GCC" figure was retracted in Sprint 35 Phase 4; see
[Performance Measurements](./perf-measurements.md).

- **Fixed ABI return registers:** `VREG_0` → `%rax` (`x0`/`a0`) for
  primary returns and sret pointers; `VREG_2` → `%rdx` for the upper
  8 bytes of 9–16B returns on x86-64 (tagged tokens, never literals —
  see temp-id space). **Epilogue hazard (Sprint 37):** the allocator has
  no liveness for the physical return register, so code inserted after
  return materialization (e.g. static-local mirror-out) must shield
  `VREG_0` through a frame slot or use only reserved scratch registers.
- **ABI parameter pre-coloring (Sprint 117):** an `OP_PARAM_LOAD`
  int-argument temp is pinned to its ABI slot register
  (`LiveInterval.fixed_reg`, from `ISACallingConvention.int_arg_regs`);
  the value is live from function entry (interval starts at position 0)
  and `regalloc_reg_conflicts_fixed` keeps every other interval off the
  slot for the whole window. Without entry liveness another interval
  can take the slot before materialization and the move clobbers a live
  operand (the RISC-V mixed-width multiply miscompile; latent on every
  ISA). Escape hatches: a parameter spanning a call, or clashing with
  another fixed interval on the same register (x86 int param #3 in
  `rdx` = `VREG_2`), gets a normal allocation plus a short guard
  interval `[0, def_pos]` pinned to the slot; the `VREG_0`/`VREG_2`
  guard registrations run before the per-temp loop so the clash check
  sees them. Int parameters only, all five ISAs; FP parameters keep the
  old behavior (FP-namespace pre-coloring not done).
- **Reserved x86-64 registers:** `%rsp` (4) and `%rbp` (5) are stack/
  frame pointers, never allocatable; the FP register stays reserved
  even when the frame pointer is omitted. Scratch registers
  `scratch_reg1`/`scratch_reg2` (`%r10`/`%r11`) serve spill reload/store
  and indirect `call *%r11`. The page's older per-register claims for
  `%rcx`/`%rdx`/`%r10`/`%r11` contradict the current traits masks and
  alloc pool — see *Stale / contradicted claims*; traits are the source
  of truth (`allocatable_gpr_mask`, `reserved_gpr_mask`, `alloc_pool`
  in `src/zero_cc/isa/target_traits.h`).
- **Call-spanning intervals (`spans_call`):** GPR intervals crossing
  `OP_CALL`/`OP_CALL_INDIRECT` are restricted to callee-saved GPRs
  (`%rbx`, `%r12`–`%r15` x86-64; `x19`–`x28` AArch64; `s1`–`s11`
  RISC-V), respecting overlapping fixed reservations (e.g. `%rbx` for an
  asm `=b` operand). **Backend helper calls are call positions too:** an
  opcode lowered to a helper call must be recorded with
  `live_range_record_call` in `live_range_scan_ir` — recorded:
  `OP_DIV64`/`OP_MOD64`/`OP_UDIV64`/`OP_UMOD64` (32-bit libgcc/`zc_*`
  helpers) and, on aarch32 only, `OP_SHL64`/`OP_SHR64`/`OP_SAR64`.
  128-bit helpers are explicit `OP_CALL`s and need no entry. Any future
  backend-emitted call must add its opcode here.
- **Pair stealing (Sprint 895):** both register-stealing strategies
  respect the pair callee-saved mask for values live across a call — a
  general-pool pair can be reused for such an interval only if both
  registers survive the call. Regression shape: x86-64 scalar-broadcast
  signed `__int128` vector div/mod keeps the broadcast operand live
  across the first lane helper call.
- **FP/SIMD across calls (C8):** no supported ABI has callee-saved FP
  registers, so a `REG_CLASS_XMM` interval with `spans_call` is always
  spilled and may never steal a register from an active interval (every
  XMM is caller-saved). A float/double `OP_CALL` result is materialized
  into a fresh tracked temp via `OP_FMOV` immediately after the call;
  `VREG_F0` is never an operand directly.
- **Spilling:** when no candidate register is free, `alloc_reg()` returns
  -1 and the interval spills to
  `[frame_base - (spill_base_offset + spill_slot * 8)]` rather than
  falling back to a caller-saved register. **No stealing from
  already-spilled intervals** (their `assigned_reg` is -1; handing -1 to
  the current interval creates a dangling temp with no register and no
  slot); a -1 steal falls back to spilling the current interval. Both
  emitters reload spilled sources into scratch before each instruction
  (including spilled call args and indirect callees) and store spilled
  dests back after; reload/store is class-aware (GPR via
  `scratch_reg1/2`, FP via `fp_scratch_reg1/2` = physical 15/14,
  deliberately outside the allocatable XMM pool 0–7; VEC allocation on
  x86/AArch64 skips them).
- **Pair spill in-place contract (Sprint 1023):** when a binary
  GPR64/GPR128 op's dst, src1, and src2 all spill, both dispatchers
  (`mc/mc.c`, `asm_emitter.c`) reload src1/src2 into the two scratch
  pairs and put dst **in-place into src1's pair** (`dlo == alo`,
  `dhi == ahi`). Every binary pair emitter must therefore be
  alias-safe for `d == a` (and `d == b`): all source reads precede
  any dest write that could clobber them. RISC-V32 `mul64` violated
  this (raw and text): it wrote `dlo` first, then read `alo` for
  `mulhu` and the `alo * bhi` cross term, corrupting the high word
  under exactly the pressure of Sprint 1001's inlined
  `zc_checked_overflow128` multiply loop (`mag[1]` wrong; the split
  helper was the workaround, now removed). `mul64` now computes
  `mulhu` and both cross terms before writing `dlo`, matching
  AArch32's order. Regression: the inlined shape in
  `test/isa_qemu/167_overflow128.c` (`checked128_inline`), which
  fails pre-fix on RISC-V32 at every opt level.
- **XMM↔VEC cross-marking (C8):** XMM and VEC temps share physical
  registers 0–7 on x86/AArch64; allocation cross-marks both pools at
  0–7 (allocate and expire) so a VEC load cannot clobber an XMM temp.
  RISC-V v-registers are separate hardware; pools stay independent.
- **Callee-saved save/restore:** prologue/epilogue emit
  `OP_CALLEE_SAVE_STORES`/`OP_CALLEE_SAVE_LOADS` symmetrically in both
  emitters for the used CSR set (mask-driven; the setjmp case forces the
  full architectural mask). Frame slots are recorded FP-relative
  regardless of frame-pointer policy; emission resolves base and
  displacement through `zero_cc_frame_base_reg`/`zero_cc_frame_disp`, so
  allocation and spill bookkeeping are frame-policy-agnostic (see
  [Multi-ISA Backends](./isa-backends.md), frame-pointer omission).
- **Loop extension:** a temp live across a loop header has its interval
  extended to the loop exit (backedge) so its register is not recycled
  mid-loop. Indirect jumps extend intervals the same way (above).

## CFG layer (`src/zero_cc/opt/cfg.{h,c}`)

A lazily built, cached, read-only CFG view over the flat `Instr` array
(never writes the arena; Sprint 35 Phase 2):

- **Blocks:** contiguous `[start,end)` ranges; leaders are instruction
  0, every `OP_LABEL`, and the instruction after any terminal
  (`JMP/JE/JNE/JL/JLE/JG/JCOND/RET/EPILOGUE`). Blocks tile the IR
  exactly once. There is no emitted `OP_EPILOGUE` in practice — the
  epilogue is the final `CALLEE_SAVE_LOADS` block and `leave`/`ret` are
  emitted outside the IR, so the last block legitimately has no
  successors.
- **Edges** from each block's last instruction (label target plus
  fallthrough for conditional branches); predecessors derived.
  **Reachability** is BFS from block 0; unreachable tails after
  `return`s are a codegen property, reported not invariant. **Loops:**
  edge `u->v` is a backedge iff `blocks[v].start <= blocks[u].start`;
  multiple natural loops may share one header. Dominators are
  implemented (Sprint 149); out-of-SSA is not — the IR remains non-SSA.
- **Caching:** `cfg_cache` + `cfg_version`; version bumped in
  `ir_reset()`, after every optimizer pass, and after in-place lowering
  mutations (callee-save append, x86 float-CC remap). Not built at `-O0`
  unless requested. `-dump-cfg` prints a stable text dump, verified by
  `tools/verify/cfg_verifier.py` (independent recomputation from
  `-dump-ir`).
- **Consumers (Phase 3):** LICM, mem2reg loop promotion, and the
  vectorizer derive loop structure from the CFG instead of private
  re-derivations; LICM hoisting additionally requires a single outside
  entry or a retargetable preheader (Sprints 411–414, milestone table).
  Pass contracts: [Optimization Passes](./optimization-passes.md).
- **Post-regalloc fusions:** `OP_JCOND` (Sprint 491) fuses an adjacent
  `CMP; COND_SET t,cc; JE/JNE t` triple after allocation (cc ≤ 5,
  non-FP compare, single-use result; `COND_SET` becomes `OP_DEAD`);
  JE/JNE stay canonical through every optimizer round. Immediate-form
  ALU/CMP (Sprint 492): `temp_src2 == TEMP_NONE` with the value in
  `imm64`, produced by a post-regalloc fold of `MOV_IMM` + single-use
  consumer (x86-64 only; sign-extended imm32, 0..63 for shifts;
  commutative ops swap a src1 constant; never re-fold an immediate-form
  consumer). The 491 fusion copies `imm64` into the JCOND for the text
  twin.

## Vector lowering (`__vector_size__`) and SSE2 notes

GNU vector types are first-class (`TYPE_KIND_VECTOR`); lowering expands
every operation lane-by-lane into scalar IR — no packed SIMD codegen on
this path:

- **Address-form invariant:** a vector expression lowers to the stack
  address of a temp holding the lanes; consumers load through it
  (`ast_expr_is_vector_addr` reduces to `type_is_vector`).
- Float lanes widen on load and narrow on store; lane math runs in
  `double`. Comparison result element type follows GCC (float→int,
  double→long). Vector→vector cast is a same-size bitwise reinterpret;
  scalar→vector stores the scalar's low `min(sizeof(vector), 8)` bytes
  as the bit pattern (**not** a broadcast), zeroing high bytes.
- **ABI:** ≤8B in `VREG_0`; 9–16B in `VREG_0`+`VREG_2`
  (`call_ret_size` signals the return width); >16B hidden sret. Vectors
  block parameter promotion. `__builtin_shuffle` is a per-lane
  branchless select; compound assignment is per-lane in place.
- Raw emitters for the FP lane ops exist in both paths on all five ISAs;
  x86 `CVTSS2SD = F3 0F 5A /r`, `CVTSD2SS = F2 0F 5A /r` (`F3 0F 2A` is
  `CVTSI2SS`); cvt emitters must not early-return on `dst == src`.
- Bundled SSE2 wrappers lower through the SIMD builtin path, not GNU
  vector operators: `_mm_avg_epu8` computes `(a | b) - ((a ^ b) / 2)`
  per byte with a `0xfe` lane mask (Sprint 801); `_mm_cmplt_epi16`,
  `_mm_unpacklo_epi8`, `_mm_min_epi16`, `_mm_packus_epi16` use packed
  `OP_X86_SSE2_PAIR` forms where hardware lowering is available, with
  the scalar lane path preserving ordering, masks, and saturation
  otherwise (Sprints 808, 851). AES-NI/PCLMULQDQ wrappers lower to the
  generic `OP_X86_CRYPTO128` (imm = kind | imm8<<4, Sprint 1591),
  x86-64 only, diagnosed elsewhere rather than scalarized.

## Other lowering invariants recorded here

- **VLA hybrid model (Sprint 61):** each function-scope VLA emits its
  own `OP_VLA_ALLOC`; the epilogue unwinds all. Guards: function scope
  only (`block_depth == 1`), not inside loops (`loop_depth == 0`), and
  goto-crossing rejection in both directions (a jump crossing the
  allocation point cannot be rebalanced; diagnostic `goto 'lab' crosses
  a VLA declaration: ...`). Label matching uses `strcmp` (interning does
  not deduplicate). The VLA symbol resolves via the stashed symbol
  (`lowering_local_sym`), not by-name lookup — after a nested block the
  lookup bound excludes the VLA's own symbol and the alloc would be
  silently dropped. Statement expressions cap/restore
  `local_lookup_bound` themselves.
- **`__builtin_{add,sub,mul}_overflow` (Sprints 61, 159):** the GCC
  model — each operand keeps its own signedness (unsigned zero-extends,
  signed sign-extends); the domain is unsigned only when both operands
  are unsigned; the exact mathematical result is checked against the
  range of `r` (the `_*_overflow_p` third argument is an rvalue; width/
  signedness from its `TypeInfo`, no store). Signed-domain MUL decides
  via magnitude limit tests with a zero-operand branch (an unconditional
  emit FPE'd on `mul(x, 0)`); add/sub via 64-bit-overflow (OF) analysis
  plus the exact range check when no OF. IR invariants: `ir_emit_cmp`
  requires temp IDs (immediates load into a temp first); the
  zero-divisor guard jumps over the division when the divisor is
  non-zero; `ir_emit_cond_set` reads the immediately preceding
  `OP_CMP`'s flags — nothing may intervene. Pinned by
  `test/jit/overflow_builtins.c`.
- **sNaN-preserving 4-byte FP load/store (Sprint 160):** the converting
  `OP_VSTORESS`/`OP_VLOADSS` quiet signaling NaNs, so
  `ir_emit_vstoress`/`ir_emit_vloadss` add ISA-uniform fixups: store
  re-clears the float quiet bit (bit 22, mask `0xFFBFFFFF`, payload
  forced `| 1`) when the source was an sNaN; load **always** emits the
  converting load, then conditionally clears the double quiet bit
  (bit 51, mask `0xFFF7FFFFFFFFFFFF`). The load must never move inside
  the sNaN branch. `__builtin_issignaling` tests the double pattern
  (exponent all-ones, mantissa non-zero, bit 51 clear); `__float128`
  arguments classify from the object's halves (`zc_f128_classify`,
  quiet bit 47) instead of converting through double. The
  `__builtin_{inf,nan,nans}*` family matches by prefix + suffix
  (`nans…` = `0x7FF0000000000001`, `nan…` = `0x7FF8000000000000`,
  `inf…` = `0x7FF0000000000000`; payload string ignored), typed by
  suffix in the semantic pass; x86-64 `f128` spellings emit the 16-byte
  pattern directly. `_Float32` marshals exactly as `float`; the K&R and
  file-scope type parsers must treat `_FloatN` names as type names.
  Gate notes live with the torture gate (see
  [Build & Verification](./build-and-verification.md)).
- **Bit-field arithmetic (Sprint 62):** operands are integer-promoted
  first, so fields of width ≤ 32 on LP64 need **no** result reduction
  (a mask would corrupt the promoted value). Wider fields reduce per
  `zc_binop_bitfield_reduce`: same declared member → that field;
  different fields → the wider; equal width + mixed signedness → the
  unsigned field; equal width + equal signedness → no reduction; one
  bit-field operand (or `/`/`%` dividend) → that field. Reduction is
  mask plus signed two's-complement wrap. `++`/`--` on a bit-field is a
  dedicated storage-unit RMW returning the wrapped field pattern, even
  for promoted fields.
- **Union-member float-ness (Sprint 63):** offset-only member matching
  is ambiguous in unions. The member rvalue path uses semantic typeinfo
  first (authoritative when present); the fallback matches by member
  **name** before offset. Any future per-member attribute must use the
  same name-first rule.
- **Inlined return conversion (Sprint 306):** an inlined call redirects
  `return` into a result temp; `zc_inline_ret_to_fp` normalizes both
  directions (int→FP for FP callee, `OP_CVTTSD2SI` for integer callee —
  never an FMOV of the raw double into the integer temp).
- **Indexed narrow store from a wide RHS (Sprint 565):** assigning a
  128-bit pair RHS to a narrower integer element produces a new scalar
  temp typed as the element, without mutating the wide source.

## Known limitations and planned direction

The IR is flat and non-SSA: temps are assigned more than once
(ternaries, inlined branches, loop-carried `OP_MOV_REG`), control flow
is implicit (`OP_LABEL`/`OP_JMP`) with the CFG as a derived view,
dominators exist but out-of-SSA does not, and payloads ride in-stream as
pseudo-ops. The binding resource limit is peak-live temps (≥ 65,535
refuses), not lowering churn. Schema/payload separation from the packed
`Instr`, per-opcode arity rows, exhaustive backend emit switches, FP
parameter pre-coloring, and verifier operand-class checks remain future
work (above). Unmeasured claims (e.g. JIT-vs-GCC compile speed) must be
re-measured before being relied on.

## Milestones (compressed chronicle)

| Sprint(s) | Change |
|---|---|
| 35 | CFG view (Phase 2), fragile passes derive loops from it (Phase 3); compile-speed claim retracted (Phase 4) |
| 37, 41, 43, 56 | Epilogue `VREG_0` hazard; straight-line `&&`/`||`; `OP_SYSCALL`; general-expression indirect calls |
| 61–64 | VLA hybrid + goto-crossing rejection; overflow builtins; bit-field reduction; global struct returns; union name-first matching; `VREG_2` immediate capture |
| 69, 71, 72 | Branchy clamp/restore pin; narrow-tail byte-copy + mem-copy tail completeness; static-local address-of to `.data` |
| 81, 84/86, 89 | Thread-reentrant emission; computed goto + indirect-jump interval extension; syscall on all five ISAs |
| 115m, 116, 117 | Raw FP ABI-boundary ops; `OP_OVF_TRAP`; ABI parameter pre-coloring |
| 118–120 | Per-temp type tags, codegen tag readers, complex/vector tag classes (I1–I10) |
| 125, 126, 128 | 9–16B deref address form; FP compound assignment via memory; struct ternary/comma address form |
| 135–137, 149 | Inline asm (text, integrated assembler, phases); CFG dominators |
| 151–155 | 32-bit temp fields, call stream in-stream (151c), monotonic temp counter, struct-assignment address form, asm payload in-stream (154), decoupled VREG/temp namespaces (155) |
| 159–161, 163 | Overflow-builtin GCC model; sNaN-preserving FP load/store; OVF coverage to `++`/`--`/compound; non-x86 OVF lowering |
| 173, 175 | 64-bit div/mod helper call positions; temp-renumber churn proof |
| 214, 306, 312 | Table-driven regalloc from traits; inlined return conversion; verifier SVE operand roles |
| 346, 347 | Opcode name table; exhaustive opcode classifiers |
| 367–381 | Byte-identical lowering splits: builtin groups by family, `ir_emit_inline.h`, MC emit by opcode family, assign guards/paths, `lower_expr_body` cases; sources moved to `ir/lowering/` (376) |
| 382–395 | `ZeroCCCompiler` god-object carve-up into 13 sub-structs (`jit`, `dwarf`, `asm_st`, `diag`, `pend`, `expr`, `loc`, `ir`, `opts`, `tgt`, `out`, `syms`, `lex`); byte-identical |
| 396–403 | `lower_expr_call` splits: builtin alias, inlining, specialization, argument loop, return shaping; byte-identical |
| 405–417, 431 | Frozen opcode names (507 as of 405); verifier V1–V6 (error-returning API, signature table, operand shape, call stream, hosted subset + fall-off-end, address-taken labels, LICM entry fixes 411–414, negative suite + mutation fuzz + corpus gate, width range); NULL-opts rejection |
| 439–465 | ILP32 tranche: `_Complex long long` rejection, word-chunked struct copies/returns, type-size macros, long-double-is-double on Arm, sNaN/VCVT fixes, ilp32 fuzzer (453), pair64 folding/identities (463, 465), 32-bit call ABI layer `abi32_assign`/`abi32_ret` (462) and AAPCS-VFP hard-float calls (464; text twin still places floats by count), wide32 conversions (456), helper-call barriers (448) |
| 491, 492 | Post-regalloc `OP_JCOND` fusion; immediate-form ALU/CMP |
| 560, 565 | Verifier signature table fully reviewed (510 rows as of 560), CI AOT_FULL scan; narrow indexed store from wide RHS |
| 715 | ILP32 64-bit local-struct member assignment: SROA exclusion + multiword member store |
| 747 | IR contract ratchet (538 opcodes as of 747; 546 current) |
| 754 | Report-only scalar-FP tag-retention coverage |
| 801, 808, 851 | SSE2 avg byte; SSE2 word/byte compatibility; packed `OP_X86_SSE2_PAIR` |
| 895 | Pair register-stealing respects pair callee-saved mask across calls |
| 933 | Precision-aware bit-field result reduction (`bitfield_reduce.c`); supersedes part of the Sprint 62 model above — see [Frontend & Types](./frontend-and-types.md) |

## Stale / contradicted claims (flagged, not silently rewritten)

Headline numbers verified against the tree (`make test-opcode-table`
components: 546 opcodes, 39-byte/16-field `Instr`, hosted 68 = 59 + 9).
Older statements below contradicted the tree or each other; they are
recorded for an owner decision, not quietly replaced:

- **x86-64 reserved/allocatable registers.** The old text said `%rcx`
  and `%rdx` are reserved and never allocatable and `%r10`/`%r11` are
  allocatable general temps (in `gpr_registers[]`). Current traits say
  otherwise: `allocatable_gpr_mask` = bits {0,1,2,3,6,7,8,9,12,13,14,15},
  `reserved_gpr_mask` = bits {1,4,5,10,11}, `alloc_pool` =
  {7,6,2,8,9,0,3,12,13,14,15} (11 registers; `%rcx` not in pool, `%rdx`
  in pool, `%r10`/`%r11` scratch and not in pool), while the legacy
  `gpr_registers[]` list in `regalloc.h` still names r10/r11 and omits
  rcx/rdx. Which description is intended needs reconciliation; traits
  govern allocation today. The old "14 allocatable GPRs on x86-64, 30 on
  AArch64, 32 on RISC-V" counts likewise do not match the x86 pool (11)
  and were not re-derived for the other ISAs.
- **Reserved vector mask.** Old text: x86-64 `reserved_vec_mask` is bit
  31 only. Current traits: bits 31 and 13 (zmm31 + xmm13 emitter
  scratch).
- **Pre-155 literals.** `VREG_0` (`0`) / `VREG_2` (`2`) and the
  base-register marker `TEMP_NONE` (0xFFFF) predate the decoupled
  namespace; current values are the tagged tokens and `0x7FFFFFFF`. The
  ratchet still counts one stale `TEMP_NONE (0xFFFF)` comment in the
  tree (`ir.h`, `zc_alloc_temp`).
- **`Instr` size.** "Packed 29 bytes" was Sprint 151b-era; current is
  39 bytes / 16 fields. `OP_CALL` annotations formerly described as
  `label_idx` packing (FP count, `0x0100 | size` return tag) now have
  dedicated `call_fp_regs`/`call_ret_size` fields.
- **Call stream wording.** The syscall section said the full argument
  list rides in `OP_CALL_ARG`s; the stream carries only arguments
  beyond the first two (verifier Sprint 409 shape), for
  `OP_CALL`/`OP_SYSCALL`/`OP_CLONE` alike.
- **Moved tools and field names.** `tools/type_tag_verifier.py`,
  `tools/cfg_verifier.py`, and `tools/torture_run.py` now live under
  `tools/verify/`; `c->ir_arena` / `c->next_temp_id` / `last_expr_is_*`
  predate the Sprints 382–395 sub-struct carve-up (`c->ir.arena`,
  `c->ir.next_temp_id`, `c->expr.is_float`, …).
- **As-of corpus numbers.** Type-tag corpus figures (148 files, I9
  baseline 119/207/242, 279 complex/vector temps) date from
  Sprints 118–120 and were not re-verified; the strict CI corpus was
  351 files at Sprint 534 introduction. Callee-saved prologue ranges
  (`x19`–`x23`, `s1`–`s5`, fixed `-8(%rbp)`..`-40(%rbp)`) predate the
  mask-driven save set. The old "Known Limitations" text (physical
  registers 0–15 in the temp namespace, no type tag) was superseded by
  Sprints 118 and 155. The Sprint 62 bit-field model was partly
  superseded by Sprint 933 (above).

## Related Concepts
- Return to [Root Index](./index.md)
- See [Optimization Passes & Safety Invariants](./optimization-passes.md) — pass contracts that consume this IR
- See [IR Text Format](./ir-text-format.md) — `zir 1.0`, hosted 68-op registry, loader trust boundary
- See [System V AMD64 ABI & Struct Calling Conventions](./abi-sysv-x86_64.md)
- See [Multi-ISA Backends](./isa-backends.md)
- See [Frontend & Types](./frontend-and-types.md)
- See [Build & Verification](./build-and-verification.md)
- See [zero_san roadmap](./sanitizer-roadmap.md)
- See [Performance Measurements](./perf-measurements.md)
- Full plan & phases: [Development Plan §10](../development_plan.md)

## Joint 13 Raw/Text Emitter Decision Parity (Slices 13.1–13.2, Sprint 1617)

- **Call-arg unpacking**: `ZcCallArgs` and `zc_call_unpack_args()` in `src/zero_cc/ir/lowering/call_conv.h` unpack `OP_CALL` + `OP_CALL_ARG` once for both `mc/call.c` and `asm_emitter.c`.
- **SysV FP-slot loading**: `x86_64_asm_call.c` loads SysV FP register arguments from `IRCallMeta` (`OP_CALL_FPSLOT` frame slots) when `fp_count > 0`, matching `mc/call.c` and burning `tools/verify/emitter_diff_baseline.json` from 12 entries to `0`.
- **Multi-ISA trampoline planner**: `ZeroCCTrampPlan` and `zc_tramp_build_plan()` in `src/zero_cc/isa/tramp_plan.h` are shared by `tramp_asm.c`, `x86_64_int128_atomic.c`, `aarch64_tramp.c`, and `riscv64_tramp.c`.
- **Decision-coverage gate**: `make test-emitter-diff` (`tools/verify/emitter_diff.py --decisions-only`) checks call/FP staging, nested trampoline stubs, and `-fPIC`/`-fPIE` relocation-kind parity.
