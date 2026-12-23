# Joint 3 initializer inventory

Baseline: ZeroCC at `06d3fffb`, GCC 15.3, x86-64, `-std=gnu11`,
`-O0` through `-O3`. The two historical file-scope compound-literal
examples, record copy and address capture, now match GCC in all three
ZeroCC modes. Similar automatic locals pass. The static-local record-copy failure was
fixed in Sprint 1063; file-scope string offsets followed in Sprint 1064.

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
| Record copied from compound literal | Pass | Pass after 1063 | Pass |
| Address of same-type compound literal | Anonymous static storage, reloc | Not generated: block compound literal has automatic duration | Automatic literal and pointer |
| Scalar and brace pointer to sibling object | Same-TU object edge | Static-local edge; write through pointer observed on direct read | Runtime address/store |
| Array/member offset and grouped array decay | Object edge with addend | Static-local edge with addend | Runtime address arithmetic |
| String literal plus byte offset | Read-only-data edge after 1064 | Read-only-data edge | Runtime address arithmetic |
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
| Static-local coherence | `zero_cc_static_local_patch_init`, `ir/lowering/prescan.c` and `ir/lowering/core.c` | Surviving kind-4 edges mark baked captures after an initializer finishes. The AST prescan still covers runtime address-taking and array decay. Captured statics use their data slot rather than a stale mirror. |

## Baseline and migration checkpoints

Sprint 1136 closes the standalone probe's missing subtraction diagnostic.
The file-scope scalar address route diagnoses integer minus a record
array before the compatibility route can skip it. The syntax-only check
stages a diagnostic at the operator, with no operand evaluation or
relocation. Valid commuted addition and pointer-minus-integer stay on
their existing routes. The ratchet is compile-only.

Sprint 1135 sends trailing arithmetic on an explicit external array
element through the existing checked suffix walker. Static scalar
pointers now retain the addend, including a cast's stride. The shared
path also recovers a checked `sizeof` offset in both static destinations.
The literal brace, automatic, decay and same-TU forms remain controls.

Sprint 1134 fixes the standalone probe's external-array leading addition
finding. The shared leading offset recognizer can stage the external
object with its original symbol and typed addend, including for an
incomplete declared array with a complete element type. A split-TU
matrix checks scalar and brace paths in file, block static and automatic
contexts. Trailing-only offsets use their existing route.

Sprint 1133 fixes the standalone probe's brace pointer shadowing finding.
The shared brace lookup chooses a visible block static before a hidden
file-scope object for pointer leaves. Both early recognition and legacy
address-of/decay paths make that choice, while file-only, unshadowed block,
automatic and non-pointer paths keep their existing behavior.

Sprint 1132 shares named address prefix recognition and storage lookup
across the explicit lvalue and array decay routes. Only duplicate
recognition is removed. Scope precedence, offset admission, diagnostic
staging and relocation markers stay unchanged. The valid sibling fixture
covers a shadowing block static, spellings that still need the grouped
record-array arrow fallback, and an integer brace address. JIT and both
object paths continue to use the same committed relocation representation.

Sprint 1131 diagnoses bounded division offsets that read a mutable local
integer in a static pointer initializer. The diagnostic follows lexical
binding even when a local hides an enum. It requires a complete named
address expression and does not change evaluation of valid constant
initializers, fixed `sizeof` operands, or automatic initializers.

Sprint 1130 gives parenthesized integer operands and resolved enum
divisors to the same checked evaluator. The existing atom and operator
checks still bound the complete offset. An integer cast or grouped
product that evaluates to zero is rejected rather than folded to a zero
quotient. Shadowed and runtime names and unsupported operators still
use the previous fallback paths.

Sprint 1129 accepts the checked literal, grouped, and grouped-difference
forms of a divisor of `-1`. The existing constant parser evaluates the
already recognized integer operand in a scoped checked mode. The result
reports either a typed value (including zero) or a diagnostic candidate.
An overflowing signed quotient is never materialized as a relocation;
the diagnostic is staged only for a complete static address expression.
Unrecognized grammar and the general constant parser's callers keep
their prior routes. Product, cast and enum divisor forms are separate.

Sprint 1128 admits the size of a fixed row selected with a literal
subscript from a variable-length local array. The ordinary size query
must resolve the same complete operand and report the selected type's
fixed size. A row still sized at runtime follows the Sprint 1127
rejection path. Only block-scope forms have a runtime outer bound.

Sprint 1127 uses the existing runtime-size type query to diagnose a
proven runtime `sizeof` in a complete checked static array offset.
This includes a divisor or a literal-indexed row that still has runtime
size. Automatic offsets still evaluate at runtime.

Sprint 1126 admits a visibly negative literal or grouped difference
below minus one in checked static offsets. The syntax check establishes
the divisor is nonzero; the ordinary evaluator still owns signed and
unsigned conversions. Zero handling is unchanged, and the new route
excludes minus one when the numerator may be the signed minimum.

Sprint 1125 admits a single postfix increment or decrement of a fixed
modifiable integer object, or a literal-indexed element, in checked
`sizeof` operands. The unevaluated type walker checks the postfix form;
no runtime read or write occurs, including when the size is a divisor.

Sprint 1124 stages a grouped leading sum before applying a cast of the
whole expression. Arithmetic inside the cast operand uses its own
pointer type; offsets after the group closes use the cast type.
Both paths use the same checked suffix walker.

Sprint 1123 accepts a bounded builtin integer pointer cast around the
right-hand address in checked leading addition. The typed array selector
still computes an element address in the array's original units; the
outermost right-hand pointer cast then supplies the scale for addition
and any trailing offsets. Casts around the whole sum remain separate.

Sprint 1122 uses the same checked `sizeof` recognition for integer
operands and divisors in the named static address path. Fixed names and
literal-indexed fixed arrays qualify; variable sizes and other operand
expressions remain outside this path.

Sprint 1121 recognizes grouped plain literal divisors and one grouped
sum or difference of plain literals when the result fits nonnegative
`int`. Positive divisors use the ordinary constant evaluator; a zero
in a checked named-array offset gets the invalid initializer result.
Negative computed divisors and other expression forms remain separate.

Sprint 1120 extends the leading offset stage to `n + &array[literal]`.
The existing typed array selector establishes the base byte offset and
element size. A grouped address or a grouped integer can precede further
checked offsets. Pointer casts and more general address-of forms are separate.

Sprint 1119 stops the named-array fallback when a complete checked
trailing static offset divides by a literal zero. Grouping and unary signs
on the zero are covered. The static address stage diagnoses the invalid
operand and records no relocation. Other divisor expressions are separate.

Sprint 1118 admits checked integer addition before named static arrays
in scalar and brace initializers. Grouping and subsequent offsets keep the
array's element scale. This does not admit integer-minus-pointer or leading
addition before explicit address-of operands.

Sprint 1117 admits parenthesized `sizeof` operands that name a fixed-size
local or global object, optionally selecting one array element with a plain
literal subscript. It reuses ordinary unevaluated sizing and excludes VLA
sizes, other expression shapes, and new divisor forms.

Sprint 1116 stages quotients whose immediate divisor is a positive plain
integer literal representable in `int` or a complete single-token builtin
type size. It reuses the multiplicative evaluator and admits no new zero,
general divisor, remainder, or `sizeof(expression)` cases.

Sprint 1115 admits simple builtin integer casts within trailing checked
named static pointer offsets. Both brace and scalar tests compare converted
values, including unsigned-char narrowing, chained casts and `_Bool`,
against GCC before those values scale the selected pointer. Leading offset
syntax remains a separate case.

Sprint 1114 admits `sizeof` of a single complete builtin scalar type as
an atom in trailing checked offsets on named static array and lvalue
addresses. Type sizes come from the existing constant evaluator. Tests
cover scalar and brace destinations and their automatic controls; the
focused brace fixture compares target-specific `sizeof(long)` with the
ordinary expression path. Division, sizeof expression operands, integer
casts, and leading integer offsets are separate.

Sprint 1113 admits grouped checked offsets following wrapped named lvalue
addresses in file and block static braces. The staged target keeps the
selected static object and the type-dependent stride; ordinary literal
forms, other initializers and external addresses retain their existing paths.
The new 15 form/scope pairs recovered 120 ZeroCC mismatches.

Sprint 1062 established 44 form/scope pairs: GCC 176/176 and each ZeroCC
mode 168/176. Two mismatches each spanned 12 ZeroCC mode/level runs:

- `compound-copy/static-local`: returned 30 instead of 34. Sprint 1063 routes the
  static-local compound value through the typed static brace materializer.
  File-scope and automatic siblings remain controls.
- `readonly-offset/file`: rejected the offset after the string operand.
  Sprint 1064 uses the shared address/addend walk for file-scope string
  pointers, with distinct byte and element scaling. Static-local and
  automatic siblings remain controls.

Both old failures are now fixed. The strict matrix has no expected failures;
`--allow-known` remains compatible with the old command but no longer
suppresses any failure. No CI wiring is added by this inventory.

Sprint 1095 shares the external array decay result for scalar and brace
initializers. A selected row can decay only while it still has array
type, and additions after decay use the selected element size. Scalar
or pointer member loads are not recognized as decay.

Sprint 1094 carries checked external array index addends in the shared
symbol result. Each subscript advances by the declared selected element
size, including rows of multidimensional arrays. Scalar and brace
initializers use the same external object relocation. Decay comes later.

Sprint 1093 recognizes grouped external object and named function atoms
through one result in file scalar, static-local scalar and brace paths.
The shared atom keeps object and function relocation kinds distinct.
External array selector and arithmetic forms stay separate.

Sprint 1092 shares label recognition and relocation construction between
static-local scalar pointers and brace leaves. The result keeps its
owning function and the label names. Grouping and pointer casts now work
in scalars, and brace label differences keep their destination widths.

Sprint 1091 moves grouped named storage recognition to one typed result:
selected storage, byte addend, selected-object stride and end token. File
scalar, brace and static-local scalar paths take the same result after
name lookup. External symbols, labels and surrounding casts stay in their
existing routes. A grouped chain test checks read and write aliasing.

Sprint 1090 normalizes grouped constant-integer-plus-array spelling to
the same named target and typed member walk. Address-of and decay
variants now agree across all four static initializer scopes.

Sprint 1089 extends the shared array-member decay path to direct named
record-array arrows. Static-local name lookup keeps the nearest static
array when it shadows a file-scope array of the same name.

Sprint 1088 shares the grouped record-array member decay result across
file and static-local scalar and brace paths. The member element sets
arithmetic stride after decay. The direct ungrouped and commuted forms
are outside this slice.

Sprint 1110 stages wrapped named array decay in file scalars when the
trailing expression has a checked product or grouped arithmetic. It uses
the same checked offset result as named lvalues. Bare decay and plain
literal or enum-only offset spellings keep their existing paths.

Sprint 1109 uses the checked shared address result for file scalar
address-of named lvalues with integer products or arithmetic groups.
Wrapped and pointer-cast spellings retain the left operand's type scale.
Literal-only offsets and file-scope decay stay on their existing paths.

Sprint 1108 diagnoses a runtime local read in the supported arithmetic
following wrapped named array decay in a block scalar. The older integer
fallback could accept these forms, including a local shadowing an enum.
Valid enum offsets and unevaluated or conditional syntax keep their paths.

Sprint 1107 applies the checked integer walker to offsets after named
array decay in pointer brace and block scalar initializers. New siblings
cover bare and wrapped products and enums, plus a grouped sum. Existing
literal, file-scalar and external routes are unchanged.

Sprint 1106 applies the checked integer walker to products and grouped
sums on address-of named lvalues in the static brace and block scalar
routes. Plain literal offsets stay on their existing paths. File scalars,
array decay and other integer syntax are not part of this slice.

Sprint 1105 stages complete named array decay with literal offsets in
pointer brace leaves and wrapped static-local pointer scalars. Both use the
shared type scale and relocation result before their compatibility paths.
The matrix covers single and repeated bare offsets and a wrapped repeat;
the native fixture writes through a pointer to a block static array.

Sprint 1103 lets static-local pointer scalars and pointer brace leaves
share the checked integer operand parser for enum offsets on named
addresses, including a grouped product with an enumerator. The literal
compatibility paths and the existing file-scalar evaluator are unchanged.

Sprint 1102 fixes the split-source LTO read after a store through a
committed initializer address. An internal aggregate may be writable even
though its address never appears in the lowered function body. The LTO
aggregate byte reader now folds only explicitly const data. The LTO battery
checks array and record member reads after alias writes at O0 through O3,
alongside the existing const aggregate folding and dead-edge controls.

Sprint 1101 sends grouped and pointer-cast static-local named addresses
through the same typed offset walk as brace destinations, before the
local scalar integer fallback. Generated scalar and brace siblings cover
`(&a[1]) + 1` and `(int *)&a[1] + 1` at all optimization levels; the
native fixture also covers a cast inside versus outside the arithmetic
and writes through pointers to file and block storage.

Sprint 1100 gives static compound-record backing objects the same
reserve, initialize and register path in scalar and brace destinations.
The shared address writer uses that backing object's index and byte
addend; the file-scalar compound array route uses the same writer but
keeps its storage sizing. Anonymous symbol names, value copies and
compound literal lifetimes are unchanged.

Sprint 1099 routes complete address-of named lvalues with member and
array selectors through the shared dispatcher in file scalars, static
locals and brace leaves. Operand grouping is transparent. Outer casts,
trailing arithmetic and other compatibility paths still use the existing
fallbacks. Name lookup order and the brace zero-addend base marker are
preserved.

Sprint 1098 moves token-backed static string addresses to one literal
materializer and relocation writer. Scalar, brace, static-local pointer
array and compound pointer array paths retain their current syntax and
byte offsets. A static-local scalar still stores its offset in the rodata
base; other consumers get the offset as a separate addend. UTF-16 bytes
and direct copies into character arrays are not changed.

Sprint 1097 dispatches the already shared address families through one
staged result and one relocation materializer. Each destination keeps its
existing grammar and slot width. The new entry point covers external
symbols and supported named-member addresses in file and block scalars
and brace leaves, as well as file string addresses and block-scalar
labels. Legacy named, brace label, string compatibility and compound
literal fallbacks still need separate migration.

Sprint 1096 expands the strict matrix to 90 form/scope pairs at O0–O3.
Scalar and record-brace siblings cover grouped member and commuted
arrow addresses/decay, indexed and decayed external arrays, grouped
external object/function atoms, and grouped local labels. External
operands use separate C files; raw and text AOT emit an object and an
assembly file respectively, linked with a GCC-built definition. The
GNU-label cases execute a computed goto, not a numeric address comparison.
The LTO battery also checks that a relocated pointer chain preserves its
mutable external target and that an unused sibling chain and target are
stripped. Those checks change no compiler behavior.

Sprint 1087 uses the typed record-array arrow path without leading
arithmetic too. Grouped variants now agree across all static scopes,
and the direct variant matches the existing file-scalar behavior.

Sprint 1086 extends the grouped record-array arrow path to enum constants
and integer products without changing the selector or relocation adapters.
A runtime name that shadows an enum is not a constant on this path.

Sprint 1083 fixes a grouped record-array arrow address such as
`&((records + N)->member[i])` in both scalar and brace static routes.
The shared walk prices literal arithmetic at record stride and selects
subsequent members and array elements using their own types. Bare decay
and commuted operands remain separate.

Sprint 1082 closes the bare non-const automatic arithmetic value diagnostic gap
found during Sprint 1063. Both plain static-local record braces and a
compatible compound record copy now diagnose this case. Full expression
validation and scalar/array initializer routes were not changed.

Sprint 1081 fixes the separate split-TU LTO pointer equality mismatch.
The lowering passes no longer read scalar bytes for array-valued member
and subarray nodes. Scalar aggregate folding and the initializer relocation
encoding are unchanged.

Sprint 1080 fixes `&(g.a[2])` and related grouped named lvalues in scalar
file-scope and static-local initializers. The existing brace cases are
controls. Five-architecture raw/text execution and the split-TU LTO
value and static-local capture cases pass. A separate split-TU LTO
pointer equality mismatch also reproduces without grouping on the
Sprint 1079 compiler; it is not part of this fix.

Sprint 1079 shares named-object member/index selectors through a typed
path result. Direct file-scope, brace address-of and static-local scalar
routes use it; their symbol lookup and surrounding grouping/arithmetic
rules remain separate. The focused control checks grouped member access,
nested array offsets, and updates through captured local slots.

Sprint 1077 shares the symbolic string atom and relocation materializer for
file-scope scalar addresses, brace address-of and static-local scalar decay.
A constant integer result does not allocate the tentative string bases.
Named-object and label/function expression recognition remain separate.

Sprint 1078 covers an added file-scope pointer-to-compound-record case:
plain and offset string leaves now emit relocations through the shared static
brace writer. A nested compound record with a pointer leaf checks the
transitive edge chain. The original simple record cases remain controls.

Sprint 1065 commits complete initializer edges through one recording boundary.
The remaining work is to move address recognition through a shared result; keep JIT, raw,
and text layout adapters intact until the same symbolic edge is proved
in each. Derive liveness and static-local slot coherence from the recorded
edge, not from separate syntax recognition. Keep the AST prescan for
runtime address-taking that never produces a data relocation. The joint
closes only after the matrix passes without known entries and the shared
producer/consumer contract is demonstrated, followed by its own bug probe.
