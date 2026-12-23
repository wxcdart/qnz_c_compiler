# Joint 3 initializer inventory

Baseline: ZeroCC at `06d3fffb`, GCC 15.3, x86-64, `-std=gnu11`,
`-O0` through `-O3`. The two historical file-scope compound-literal
examples, record copy and address capture, now match GCC in all three
ZeroCC modes. Similar automatic locals pass. Static-local record copy
is a different case and still fails (see below).

## Form by scope

The generator in [`tools/verify/initializer_diff.py`](../tools/verify/initializer_diff.py)
uses identical form definitions across scope where the declaration is valid.
Each executable checks its own expected value and prints it. The driver checks
both the process status and exact stdout. Raw and text AOT use separate link
routes; JIT runs the source without a system link step.

| Form | File scope | Static local | Automatic |
| :--- | :--- | :--- | :--- |
| Scalar constant | Baked bytes | Baked bytes | Runtime store/fold |
| Designated record brace, `__int128` leaf, 64-bit bit-field | Static walker | Same static brace walker | AST brace list and lowering |
| Designated union switch | Static walker zeroes old arm and removes its relocs | Same static brace walker | Runtime union tracker and stores |
| Record copied from compound literal | Pass | Wrong second field | Pass |
| Address of same-type compound literal | Anonymous static storage, reloc | Not generated: block compound literal has automatic duration | Automatic literal and pointer |
| Scalar and brace pointer to sibling object | Same-TU object edge | Static-local edge; write through pointer observed on direct read | Runtime address/store |
| Array/member offset and grouped array decay | Object edge with addend | Static-local edge with addend | Runtime address arithmetic |
| String literal plus byte offset | Compile error | Read-only-data edge | Runtime address arithmetic |
| Function address | Function-symbol edge | Function-symbol edge | Runtime function pointer |
| Pointer chain through sibling pointer table | Transitive object edges | Transitive static-local edges | Runtime initialized chain |

The wide and grouped rows extend prior landed controls (905, 929, 932),
not replacements for the focused historical tests. The same-TU matrix
cannot establish split-TU external-object handling, label arithmetic,
non-x86-64 pointer widths, or LTO behavior. Add those as targeted controls
when a slice touches their producers or consumers.

## Producers and consumers

| Route | Where to start | Invariant to preserve |
| :--- | :--- | :--- |
| File-scope declaration | `zc_file_scope_global_decl` in `src/zero_cc/jit/compile_unit.c`; aggregate-definition path in `parser/definitions.h` | Scalar and brace branches must agree on base and addend. Do not put a compiler-process address in data bytes. |
| Static-local declaration | `zero_cc_static_local_register` and `zero_cc_static_local_patch_init` in `parser/init_common.c`; entry points in `parser/decl_local.c` | Register a stable slot before generating bytes; keep storage inside the TU and preserve sibling effects. |
| Static brace leaf | `zero_cc_emit_brace_init_global` in `parser/init_common.c`; `parser/init_addr_prefix.h` and `parser/init_union.c` | Preserve cursor/designator rules, scaled member/array steps and invalidation when a union arm is overwritten. |
| Compound literal | `zc_probe_clit_init` and static brace handling in `parser/init_common.c`; AST literal path in `parser/ast_expr.c` | Separate record-by-value initialization from pointer-to-anonymous-storage. Respect literal lifetime. |
| Automatic initializer | `parser/decl_local.c`, `parser/ast_expr.c`, IR lowering | Runtime expression evaluation and side effects remain runtime work. Share address rules where legal, not static storage. |

The static routes already store `ZeroCCDataReloc` records in
`c->out.data_relocs` (declared in `types/type_system.h` and `types/symbols.h`).
The split is in address recognition, construction, and follow-up flags,
not three unrelated relocation structures. The representation distinguishes
read-only bytes, same-TU objects, external objects, function names, static
local slots, label addresses and label differences. Fields are partly
kind-specific: a kind-4 edge has a static symbol and addend for text, and
an absolute data offset for raw AOT/JIT. A kind-6 edge uses the read-only
offset field for its result width. Preserve those meanings until adapters
are migrated and tested.

| Consumer | Where to start | Required behavior |
| :--- | :--- | :--- |
| JIT | `jit/execution.h` data patch loop | Resolve image sections, TU IDs and permitted host symbols after layout. |
| Raw object | `src/main.c` data relocation emission | Lower symbolic targets to target-appropriate object relocations and addends. |
| Text AOT | `driver/driver_asm.h` data emission | Preserve symbol-plus-addend semantics through the assembler; avoid dependence on raw layout. |
| Merge and liveness | `core/multi_tu.h`, `core/lto.h`, `zero_cc_ipo_mark_gv_data` | Remap TU offsets/indices and follow actual reloc edges transitively from live data. |
| Static-local coherence | `zc_static_local_data_reloc`, `ir/lowering/prescan.c` and `ir/lowering/core.c` | A captured static uses its data slot rather than a stale mirror. Baked pointer initializers are not in the AST prescan. Preserve runtime address-taking checks. |

## Baseline and migration checkpoints

The strict matrix has 44 form/scope pairs: GCC 176/176, each ZeroCC mode
168/176. The two isolated mismatches each span 12 ZeroCC mode/level runs:

- `compound-copy/static-local`: returns 30 instead of 34. Keep the file
  scope and automatic siblings as controls. Converge by feeding the
  static-local compound value through the typed static brace materializer.
- `readonly-offset/file`: diagnostics report an unexpected token at file
  scope after the string operand. Keep static-local and automatic siblings
  as controls. Converge string/member/array bases through a common address
  result, preserving byte versus element scaling.

`--allow-known` accepts only the measured stage, return code and output or
error signature for those cases. It fails on any other mismatch and on an
unexpected pass. Remove each entry in the slice that repairs it. The
strict default must be clean before closing Joint 3. No CI wiring is added
by this inventory.

Then migrate the remaining static pointer producers through a shared
address result and a single relocation recording boundary; keep JIT, raw,
and text layout adapters intact until the same symbolic edge is proved
in each. Derive liveness and static-local slot coherence from the recorded
edge, not from separate syntax recognition. Keep the AST prescan for
runtime address-taking that never produces a data relocation. The joint
closes only after the matrix passes without known entries and the shared
producer/consumer contract is demonstrated, followed by its own bug probe.
