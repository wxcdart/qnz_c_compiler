# Joint 9: Declaration, Type Identity & Dual-Type Inventory

*Sprint 1481, 2026-12-30, read at `137d63b2`. Plan:
[joint_hardening_plan.md](joint_hardening_plan.md) (Joint 9).
No behavior change.*

The Joint 9 bug queue landed in Sprints 1066–1073 and 1075. This inventory maps
the remaining **extraction lag** (three file-scope declarator loops, flat
typedef/enum tables, and dual `ZeroCCType`/`TypeInfo` type-compatibility
walkers).

## 1. Declarator Registration Sites

| Scope / Path | File & Lines | Notes |
|---|---|---|
| Shared declarator parser | `src/zero_cc/parser/zero_cc_declarator_stack.h:214-1567` | Core `zero_cc_parse_declarator` + `zero_cc_parse_declarator_internal` (1,567 lines); parses nested pointer/array/function declarators. |
| File-scope global / `extern` / inline-struct loops | `src/zero_cc/jit/compile_unit.c:299, 381, 488, 833, 1098, 2112, 2199` | Three separate file-scope registration paths (global decl, `extern`, inline struct) each calling `zero_cc_parse_declarator` / `add_global_var` with separate comma and initializer handling (flagged in Sprint 1066 review). |
| Local & nested declarations | `src/zero_cc/parser/decl_local.c:666, 1303, 1485-1519` | Handles block-scope grouped declarators, K&R nested declarations, and `zero_cc_type_to_typeinfo` conversion. |
| Struct / union members | `src/zero_cc/parser/decl_struct.c:1443-2362` | Repeated `zero_cc_find_typedef` + fallback `zero_cc_find_struct` lookup pattern across 5 member-parsing sites. |
| K&R parameter declarations | `src/zero_cc/parser/declarator_kr.h:57-97` | Separate K&R specifier/typedef/tag lookup path. |

## 2. Scope & Tag / Typedef / Enum Tables

| Namespace | Lookup / Storage | Scoping Model Today | Gap |
|---|---|---|---|
| Record tags (`struct`/`union`) | `zero_cc_find_struct` (`ast_stmt.h:87`, `type_parser.h`, `decl_struct.c`, `vla_struct.h`) | Block-scoped identity resolved in statement parser (Sprint 1068) | Consumers still fall back to `zero_cc_find_typedef` after `zero_cc_find_struct` in 10+ sites. |
| Typedef & enum names | `zero_cc_find_typedef`, `zero_cc_find_enum`, `zero_cc_find_enum_const` + `src/zero_cc/parser/scope_hide.h` (168 lines) | Flat compiler tables with block-exit hiding/restoration via `scope_hide.h` | Not true lexical scope frames; relies on every parser path consulting `scope_hide.h` consistently. |
| Variably-modified (`VLA`) types & `sizeof` | `src/zero_cc/parser/vla_struct.h` (505 lines), `src/zero_cc/parser/ast_expr.c` | VLA bounds stored on type (Sprint 1067) and VM struct member `offsetof`/`sizeof` resolved in `vla_struct.h` | Typedef VLA declarations still inject hidden locals through the statement parser. |

## 3. Dual Type Representation & Type-Compatibility Walkers

ZeroCC still maintains two parallel type graphs (`ZeroCCType` in parser/types
and `TypeInfo` in semantic/lowering), bridged by `zero_cc_type_to_typeinfo`
across 20+ callsites (`decl_local.c`, `ast_expr.c`, `decl_gnu_auto.h`,
`decl_label.c`, `visitor.c`, `zero_cc_declarator_stack.h`) and two independent
compatibility walkers:

| Walker | File & Lines | Input Type | Callers |
|---|---|---|---|
| `zero_cc_types_compatible` / `_builtin` | `src/zero_cc/types/symbol_mgmt.h:482-597` | `ZeroCCType` | `_Generic` (`type_parser.h:1206`), `__builtin_types_compatible_p` (`const_eval.c:1661`, `ast_expr.c:784`), initializer check (`semantic/decl.c:14`) |
| `type_is_compatible` | `src/zero_cc/semantic/promote.c:213-312` | `TypeInfo` | Ternary (`semantic/expr.c:1170`), pointer/assignment checks (`promote.c:396, 412, 433, 657`), redeclaration check (`semantic/decl.c:324`) |

Because these two walkers are separate implementations, a fix to one (e.g.
qualifiers, incomplete array bounds, tag identity, or function-pointer decay)
does not automatically reach the other.

## Sequenced Extraction Slices

1. **Slice 9.1 (Declaration-shape differential corpus)**: Wire a standalone GCC
   differential corpus (`-O0..-O3` + JIT) covering grouped declarators ×
   specifier kinds × declaration order, block tag/typedef shadowing, and VLA
   typedef/2-D/struct `sizeof` before any parser extraction.
2. **Slice 9.2 (Single file-scope declarator loop)**: Merge the three
   file-scope declarator paths in `jit/compile_unit.c` into one shared
   specifier-preserving loop over `zero_cc_parse_declarator`.
3. **Slice 9.3 (Unified type-compatibility over canonical view)**: Consolidate
   `zero_cc_types_compatible` and `type_is_compatible` behind one canonical
   type-comparison rule (extending the Sprint 1299 `abi_view.h` pattern), and
   retire flat-table `scope_hide.h` workarounds where lexical scope frames fit.
