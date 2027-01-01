# Joint 12: Aggregate Value Representation Inventory

*Sprint 1480, 2026-12-30, read at `e0a4ac35`. Plan:
[joint_hardening_plan.md](joint_hardening_plan.md) (Joint 12).
No behavior change.*

## Core Predicates

Whether a struct or union expression lowers to a **packed register word** or an
**object address** is currently split across five helpers:

| Helper | File & Lines | Rule |
|---|---|---|
| `zc_struct_value_max(c)` | `src/zero_cc/ir/lowering/internal.h:652` | `4` on 32-bit targets (`AArch32`, `RISC-V32`), `8` on 64-bit targets. |
| `zc_struct32_multiword(c, ti, sz)` | `src/zero_cc/ir/lowering/internal.h:655-658` | 5–8 B struct/union on 32-bit targets (spans two 32-bit words). |
| `zc_boxed_record_size(c, node)` | `src/zero_cc/ir/lowering/internal.h:662-667` | Returns `size` if `size > zc_struct_value_max(c)`, else `0` (for comma / statement expressions). |
| `zc_abi_call_result_is_object(c, arena, node, ti)` | `src/zero_cc/ir/lowering/abi_call_result.h:42-83` | Caller-side call result check: `ms_abi` non-{1,2,4,8}B, `size > ret_max_regs`, SysV SSE 9–16 B, x87/unaligned memory records, AArch32 HFA, RV32 >4 B FP return. |
| `ast_expr_is_struct_addr(c, arena, ref)` | `src/zero_cc/ir/lowering/internal.h:671-754` | 12-case AST node switch combining `zc_struct_value_max`, `zc_abi_call_result_is_object`, and target/type checks. |

## Producer Forms (AST Expression Switch in `ast_expr_is_struct_addr`)

| AST Node | Representation Today | Size / Target / Leaf Exceptions |
|---|---|---|
| `NODE_STMT_EXPR` | Address if `size > zc_struct_value_max(c)`, else word | Uses `zc_boxed_record_size`. |
| `NODE_COMMA` | Address if `zc_boxed_record_size`, else recursive `ast_expr_is_struct_addr(right)` | Two separate checks (`internal.h:675` and `731`). |
| `NODE_CALL` | Delegates to `zc_abi_call_result_is_object` | Includes 4 B AArch32 HFA (address-form even when `<= 4` B), 9–16 B SysV SSE, x87/unaligned, `ms_abi` non-power-of-two. |
| `NODE_COMPOUND_LIT` | Address if `size > ret_struct_max_regs`, SysV SSE, or `zc_abi_record_in_memory` | Differs from `zc_struct_value_max`: 9–16 B integer literal on 64-bit is NOT marked here unless caller checks `abs_sz >= 8`. |
| `NODE_UNOP` (`*`) | Address if `size > zc_struct_value_max(c)` | Re-checks `TypeInfo`, then re-looks up `ZeroCCSym`/`ZeroCCGlobalVar` base type by name. |
| `NODE_INDEX` | Always address for struct/union | Re-looks up `ZeroCCSym` base type when `TypeInfo` is missing. |
| `NODE_IDENT` | Globals/externs: always address; locals: `false` (word or stack-slot via lvalue) | Local aggregates > `zc_struct_value_max` are handled separately by consumers (`local_aggregate` check in `compound_lit.c`, `assign/ident.c`). |
| `NODE_MEMBER` | Always address for struct/union | Even for `<= 4` B / `<= 8` B nested member records. |
| `NODE_ASSIGN` | Address if `size > zc_struct_value_max(c)` | Chained assignment `c = a = y` depends on `assign/internal.h:51-52` returning destination address. |
| `NODE_TERNARY` | Always address for struct/union, or if either arm is address-form | `expr/ternary.c:137` spills small word-form arms into a temp object to match. |
| `NODE_VA_ARG` | Address if `> 16` B (64-bit), `> 4` B (32-bit), AArch64 HFA, SysV vector record, or SysV x87 record | Re-derives target rules inline (`internal.h:733-752`) instead of asking a single classifier. |

## Consumer Sites (14 Files)

| File | Call Sites | Notes / Re-derived Thresholds |
|---|---|---|
| `ir/lowering/lvalue.c` | 3 (`:179`, `:390`, `:556`) | Member-on-rvalue base materialization and aggregate RHS copy. |
| `ir/lowering/stmt.c` | 6 (`:1365`, `:1575`, `:2531`, `:2558`, `:2580`, `:2605`) | Return paths + inline return; `:2580` adds an extra `fn_ret_s.size <= 4` check. |
| `ir/lowering/call.c` | 2 (`:1478`, `:1838`) | Outgoing struct argument marshaling (plus comment at `:823`). |
| `ir/lowering/a64_var_hfa_lower.h` | 2 (`:92`, `:242`) | AArch64 HFA argument/return address-vs-word check. |
| `ir/lowering/a32_vfp_groups.h` | 1 (`:187`) | Single-float struct VFP argument (`word_value`). |
| `ir/lowering/rv64_f32_pair.h` | 1 (`:44`) | RV64/RV32 float-pair record spill-to-addr guard. |
| `ir/lowering/assign/internal.h` | 2 (`:51`, `:52`) | Assignment result value (`size > zc_struct_value_max(c)` + `ast_expr_is_struct_addr`). |
| `ir/lowering/assign/member.c` | 6 (`:134`, `:214`, `:305`, `:488`, `:600`, `:704`) | Six duplicated member-store paths checking RHS representation. |
| `ir/lowering/assign/deref_store.c` | 1 (`:318`) | `*p = rhs` struct store. |
| `ir/lowering/assign/ident.c` | 4 (`:305`, `:429`, `:557`, `:665`) | Local/global/extern identifier assignment; `:429` combines `sym->type.size > zc_struct_value_max(c)` with `ast_expr_is_struct_addr`. |
| `ir/lowering/expr/member.c` | 1 (`:604`) | Rvalue member extraction (`.field` on non-address struct). |
| `ir/lowering/expr/compound_lit.c` | 4 (`:320`, `:601`, `:606`, `:997`) | Brace-initializer element copies; `:606` and `:997` combine `abs_sz >= 8` / `elem_size >= 8` with `ast_expr_is_struct_addr`. |
| `ir/lowering/expr/ternary.c` | 1 (`:137`) | Arm normalization for struct ternary expressions. |
| `ir/lowering/varargs.c` | 2 comments (`:982`, `:1043`) | Producer side hand-matched to `internal.h:733-752`. |

## Cohesion & Coupling Findings

1. **Pairwise producer/consumer agreement**: Producers (`call.c`, `expr/compound_lit.c`, `expr/ternary.c`, `assign/internal.h`, `varargs.c`) each decide independently whether to return a word or an address, and `ast_expr_is_struct_addr` tries to reconstruct that decision after the fact from the AST node tag.
2. **Inconsistent thresholds**: `NODE_COMPOUND_LIT` checks `ret_struct_max_regs` (`16` on 64-bit), `NODE_ASSIGN`/`NODE_UNOP`/`NODE_STMT_EXPR` check `zc_struct_value_max` (`8`), and `compound_lit.c:606,997` additionally gate on `>= 8` bytes.
3. **Dual type lookup**: `ast_expr_is_struct_addr` falls back from `TypeInfo` to `ZeroCCSym`/`ZeroCCGlobalVar`/`ZeroCCFunction` lookups when `TypeInfo` is absent, instead of consuming `abi_view.h`.

## Proposed Contract & Sequenced Slices

- **Contract (`ZcRecordRepr`)**: One descriptor function `zc_record_expr_repr(c, arena, ref)` returning `{ ZC_REPR_WORD | ZC_REPR_ADDR, bytes }` over `abi_view.h`. Every producer materializes to it (via a small helper `zc_materialize_record_repr`), and every consumer asks it without re-checking `zc_struct_value_max` or `>= 8`.
- **Slice 12.1 (Gate first)**: Build a differential representation corpus against GCC (`-O0..-O3` + JIT) covering Sprints 1278, 1280, 1281, 1284, 1285, 1286 across size classes (`<= 4B`, `5-8B`, `9-16B`, `> 16B`), leaf mixes (int, FP, mixed), and all 11 expression forms.
- **Slice 12.2**: Introduce `ZcRecordRepr` over `abi_view.h` and migrate `assign/*`, `expr/compound_lit.c`, `expr/ternary.c`, `lvalue.c`, and `expr/member.c`.
- **Slice 12.3**: Migrate `stmt.c`, `call.c`, `varargs.c`, and HFA/FP-pair helpers; delete ad-hoc `zc_struct_value_max` / `>= 8` checks at consumer sites.

## Slice 12.1 — Differential Corpus (Sprint 1523)

Gate-first slice landed: `test/jit/joint12_repr_corpus.c` drives
record/union values through every producer form above (assignment incl.
chained and member-chained, comma, statement expression, ternary,
compound literal, brace-initializer element/member, call
argument/result incl. function-pointer results, return via
comma/ternary/assignment, member access incl. result-inner and
ternary-inner, deref/index, globals/externs, static locals, nested
holders, `va_arg`, compound-literal deref/index, `_Generic`,
nested-function capture) across size classes <=4B / 5-8B / 9-16B /
>16B and integer / FP / mixed leaves, plus array-member, bitfield,
packed, `long double`, `_Complex`, and `__int128` member records.
Each form's result is `memcmp`'d against the maker value.
`tools/verify/joint12_repr_diff.py` diffs exit code and stdout against
GCC at -O0..-O3, AOT + JIT (8 runs); `make test` / `make test-opt`
run the corpus as a regression.

Probe result at landing: no representation disagreement found — 8/8
differential runs match GCC, and two scratch probes beyond the corpus
(function-pointer/va_arg/nested-holder shapes; global/extern,
assignment-value, packed/bitfield/wide-leaf, `_Generic`, nested
capture shapes) were clean at -O0/-O2/-O3 AOT + JIT before being
folded into the corpus. The pairwise-agreement risk above is therefore
currently latent, not live: Slice 12.2 (the `ZcRecordRepr` contract)
can extract against a green corpus, and any future producer/consumer
disagreement in these shapes fails the corpus first.

## Slice 12.2 — `record_repr.h` Contract & Lowering Migration (Sprint 1553)

- **Contract header**: `src/zero_cc/ir/lowering/record_repr.h` (included by
  `internal.h` right after `abi_call_result.h`) defines `ZcRecordReprKind`
  (`ZC_REPR_NONE`, `ZC_REPR_WORD`, `ZC_REPR_REG_PAIR`, `ZC_REPR_ADDR`),
  `ZcRecordRepr`, `zc_record_word_max()`, `zc_record_boxed_size()`,
  `zc_record_compound_lit_repr()`, `zc_record_expr_repr()`,
  `zc_record_expr_is_addr()`, `zc_record_assign_needs_copy()`, and
  `zc_record_materialize_addr()`.
- **Migrated producers & consumers**:
  - `assign/internal.h` (`zc_assign_needs_object_copy`, `zc_assign_record_result`)
  - `assign/member.c` (all 6 duplicated member/vector copy checks unified)
  - `assign/deref_store.c` and `assign/ident.c`
  - `expr/compound_lit.c` (both producer and element/abs-init consumers)
  - `expr/ternary.c`, `expr/member.c`, `expr/stmt_expr.c`, `expr.c` (`NODE_COMMA`)
  - `lvalue.c` (`zc_record_materialize_addr` + `zero_cc_emit_struct_copy_to_addr`)
- **Retired from `internal.h`**: `zc_struct32_multiword` and
  `zc_boxed_record_size` (zero remaining callers). `ast_expr_is_struct_addr`
  and `zc_struct_value_max` remain as thin compatibility aliases for Slice 12.3
  (`stmt.c`, `call.c`, `varargs.c`, and target ABI helpers).

## Slice 12.3 — Remaining Consumers & Alias Retirement (Sprint 1567)

- **Migrated**: `stmt.c` (return paths), `call.c` (outgoing struct
  arguments), `a32_vfp_groups.h`, `a64_var_hfa_lower.h`, and
  `rv64_f32_pair.h` now call `zc_record_expr_is_addr()` directly;
  comment references in `varargs.c`, `abi_call_result.h`, and
  `assign/ident.c` updated to match.
- **Retired from `internal.h`**: the `ast_expr_is_struct_addr` and
  `zc_struct_value_max` compatibility aliases. Every lowering
  producer and consumer now asks `record_repr.h`; no representation
  threshold is re-derived at a consumer site. ABI placement size
  checks in `stmt.c`/`call.c` (register counts, sret, HFA lanes) are
  Joint 11 classification, not representation, and stay.
- Behavior-preserving: the alias forwarded to the same function, so
  generated code is unchanged; the Slice 12.1 corpus and differential
  gate cover the migrated paths.
