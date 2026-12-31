# ZeroCC Textual IR Format (`zir`) — Specification

Status: **M1 slices 1–7 (Sprints 630–631, 634, 636, 639–641):
specification, opcode registry, canonical printer, loader, backend
entry, round-trip/parity gate, Python bindings, and hardening;
M2 Python frontend retarget (Sprint 644); single-input host JIT
(Sprint 702); M3 ownership/noalias consumption (Sprint 707);
typed `list[int]` in the Python frontend (Sprint 710). Refreshed
against the implementation in Sprint 727.**
The format is stable within major version 1 under the criteria in
section 12.
`zerocc file.zir -c|-S|-o exe` loads a module (`zc_zir_load_text`) and
compiles it through `zc_zir_compile_module`
(`src/zero_cc/ir/zir_backend.c`), which registers globals/rodata/
externs/functions, synthesizes parameter saves, call-argument streams,
and the return convention from the declared signatures, and emits each
function through the shared backend tail (`zero_cc_backend_emit_ir`,
extracted from C lowering in Sprint 636). 64-bit targets only
(x86-64, AArch64, RISC-V64); AArch32/RISC-V32, `-E`, `-flto`,
PE/Mach-O, sanitizers, stack protector, and profiling reject `.zir`
input with a diagnostic. `zerocc --run file.zir` executes a
single-input module in the host x86-64 JIT through the same
loader+backend entry (Sprint 702); multi-input, `-flto`, and
cross-target JIT invocations reject `.zir` input. Producer `MOV_GLOBAL @g` loads
the 64-bit word at `@g`; `LEA_RIP @name` is the address of the named
symbol; `FMOV_IMM` carries exact binary64 bits, interned in `.rodata`
by the backend; `f32` temps hold doubles rounded to binary32, so
producer `CVTSD2SS` rounds (and widens back) and `CVTSS2SD` is a move.
The printer (`src/zero_cc/ir/zir_print.c`, `zc_zir_print_module`)
renders the hosted module model defined in `zir_print.h` in canonical
form: `zir 1.0` header, declarations in model order separated by blank
lines, labels `L<idx>`, temps `%t<id>` (parameters under their declared
names), width operand omitted for `w64`, FP immediates and
initializers in exact `f64:0x...`/`f32:0x...` bit form, rodata bytes
C-escaped, `!noalias` / `!loc` metadata from the alias group and
source position. It refuses streams with no producer text form
(loader-internal or non-hosted opcodes, broken CMP/COND_SET adjacency,
non-in-place ADD_IMM/SUB_IMM, call argument-stream mismatch,
out-of-range width/cond) instead of printing text the loader would
reject. Golden corpus: `test/unit/zir_print_test.c`, covering every
producer opcode; the registry checker fails if a producer op is
missing from printer or corpus. Execution fixtures:
`test/driver/fib.zir` and `test/driver/mixed.zir` (stack arguments in
both streams, f32 parameter/argument, private symbols) and
`test/driver/noalias.zir` (Sprint 707 param-group tagging, integer
and FP forms), run by `make test-driver` in both AOT and `--run`
modes.
The M1 acceptance gate (round-trip + execution parity, Sprint 639)
and the hardening slice (Sprint 641) have passed; section 12 states
the stability promise and its limits. The machine-readable opcode
table is `tools/verify/hosted_ir_registry.tsv`, kept consistent with
`tools/verify/hosted_v1_ops.txt` and `src/zero_cc/ir/ir_opcode_sig.h` by
`tools/verify/hosted_ir_registry_check.py` (run by `make test-opcode-table`
and CI). Where this prose and the registry disagree, the registry wins for
operand shapes and this document wins for everything else; either way it is
a bug to fix in the same commit. The hosted registry has not changed
since Sprint 630: 68 HOSTED_V1 opcodes, 59 producer and 9
loader-internal. The internal opcode enum has grown since (523 at
Sprint 641, 538 at Sprint 727 — vectorizer and backend opcodes such
as the Sprint 657 div/mod forms); none of those additions are
producer ops, and producer text naming one is rejected like any
other non-hosted opcode. Internal opcode growth does not expand
the `zir 1.0` surface; only a registry addition does, as a
minor-version construct (section 1).

Design decisions recorded by Walter (2026-12-16): **the loader synthesizes
the frame model** — parameter saves, frame slots, and the return convention
are never written by a producer — and the spec/registry slice lands before
the backend-entry prototype.

## 1. Versioning

A module is UTF-8 text, conventionally in a `.zir` file. The first
non-comment line is the version header:

```
zir 1.0
```

- **Major** (`1`): the loader rejects any major it does not implement.
  A major bump may remove or change the meaning of existing syntax.
- **Minor** (`0`): additive only. A minor bump may add opcodes (through
  the registry), metadata keys, and module-level declarations. It may not
  change the meaning of anything a previous minor accepted. A loader
  accepts any minor of a major it implements and rejects unknown
  constructs individually, so a producer targeting an older minor simply
  does not emit newer constructs.
- Opcode names are the enumerator names minus `OP_` and are frozen by the
  append-only baseline (`tools/verify/opcode_names_baseline.txt`): names
  are never removed, renamed, or reused, and enum numbers are not part of
  the format.

## 2. Lexical rules

- `;` starts a comment to end of line.
- Identifiers: `[A-Za-z_.$][A-Za-z0-9_.$]*`. Symbols are written `@name`,
  temps `%name`, labels `name:` at definition and `name` at use.
- Integer literals: decimal or `0x` hex, optionally negated; range is
  signed 64-bit. FP literals: decimal with `.` or exponent, or the exact
  bit form `f64:0x...` / `f32:0x...` (the canonical printer will emit the
  bit form; producers should too when exactness matters).
- String literals: double-quoted, C escapes, used only for rodata bytes.
- One instruction per line. Metadata follows the instruction after `!`
  (section 8). Source provenance is metadata, not syntax position.

## 3. Module model

```
module   := header decl*
header   := "zir" MAJOR "." MINOR
decl     := "module" STRING
          | "target" IDENT              ; optional constraint, section 9
          | qual* (global | rodata | extern | func)
qual     := "private" | "weak" | "hidden" | "protected"
global   := "global" "@"IDENT ":" type ("=" literal)? ("align" INT)?
rodata   := "rodata" "@"IDENT ":" "bytes" "=" STRING ("align" INT)?
extern   := "extern" "@"IDENT ":" "fn" "(" params? ")" "->" type
func     := "func" "@"IDENT "(" params? ")" "->" type "{" body "}"
params   := param ("," param)*
param    := type "%"IDENT ("!noalias" "(" INT ")")?
type     := "void" | "i8" | "i16" | "i32" | "i64" | "f32" | "f64" | "ptr"
```

- A module declares globals (mutable, zero-initialized without `=`),
  rodata byte blobs (immutable; string handles are rodata addresses),
  extern function signatures, and function definitions. Every symbol a
  function references must be declared in the module; there are no
  implicit declarations.
- Types are scalar only in v1: no aggregates, vectors, atomics, or
  128-bit values. `ptr` is an opaque address carried in an integer temp.
  `f32` values are carried in FP temps rounded to binary32 precision
  (the internal scalar-FP model holds doubles).
- Linkage & visibility (Joint 6.1, Sprint 1505): declarations accept
  at most one binding qualifier (`private` -> `STB_LOCAL`, `weak` ->
  `STB_WEAK`, omitted -> `STB_GLOBAL`) and at most one visibility
  qualifier (`hidden` -> `STV_HIDDEN`, `protected` -> `STV_PROTECTED`,
  omitted -> `STV_DEFAULT`). Canonical print order is binding before
  visibility (e.g. `weak hidden func @f(...)`). Duplicate or conflicting
  qualifiers (`private weak`, `hidden protected`), `private extern`,
  non-default visibility on `private` declarations, and qualifiers on
  `module`/`target` are rejected. Duplicate symbol definitions are an
  error. A `ptr` global initializer must be `0`: address constants
  are not relocatable in v1. A global `align` below its type size is
  rejected.

## 4. Function model and frame synthesis

A function body is a sequence of labels and instructions. Temps are
function-scoped, may be redefined (this is not SSA), and must be
definitely assigned before use on every path — the existing verifier's
definite-assignment check is the enforcement mechanism. Parameters are
temps bound by the signature; the entry block is the first label, or the
first instruction if no label precedes it.

**The producer never describes a frame.** Specifically, the loader
synthesizes, per target ABI:

| Producer writes | Loader synthesizes |
| :--- | :--- |
| `func @f(i64 %n, f64 %x) -> i64` | parameter placement, `PARAM_SAVE_INT/FP` into frame slots, `PARAM_LOAD` at first use of each parameter temp |
| temp definitions/uses | frame slots / register allocation inputs; spilling is the backend's problem |
| `%r = CALL @g(%a, %b)` | the `CALL_ARG` stream with per-argument class/stack position from `@g`'s declared signature, FP-register count, result capture |
| `RET %v` / `RET` | move to the return convention (reserved temp/register), epilogue, `OP_RET` |
| `@name` symbol operands | symbol-table entries and relocations (`LEA_RIP`/`MOV_GLOBAL`/`CALL` immediates) |
| rodata/global declarations | data-section layout, alignment, relocations |

Consequently the registry marks `PARAM_SAVE_INT`, `PARAM_SAVE_FP`,
`PARAM_LOAD`, `MOV`, `MOV_MEM`, `LEA`, `FLOAD`, `FSTORE`, and `CALL_ARG`
**internal**: they are in the hosted subset because the loader emits them
into the verified stream, but producer text naming one is rejected. There
are no addressable locals in v1 — values live in temps, addressable
storage is globals/rodata, and anything richer (structs, arrays, string
objects) is a runtime handle passed as `ptr` and manipulated through
calls. Addressable locals, if ever needed, arrive as a minor-version
addition with their own declaration form, not as exposed frame offsets.

## 5. Instruction syntax

```
instr := ("%"IDENT "=")? OPCODE operands? metadata?
```

Operands are positional, comma-separated, exactly as the registry row
lists them. Operand kinds:

| Kind | Syntax | Meaning |
| :--- | :--- | :--- |
| `temp` | `%name` | integer or FP temp per the row's dest/operand class |
| `imm` | integer literal | signed 64-bit immediate |
| `fimm` | FP literal or `f64:0x...` | double immediate, exact bits |
| `label` | identifier | branch target in this function |
| `symbol` | `@name` | declared global/rodata/function |
| `cc` | `lt le gt ge eq ne` | signed condition for `COND_SET` |
| `width` | `w8 w16 w32 w64` or `wu8 wu16 wu32` | result canonicalization: sign-/zero-extend from that width; omitted means `w64` |
| `callargs` | `(%t, ...)` | argument temps, classes from the callee signature |

Exactness rules the loader enforces beyond the internal signature table
(whose `OPT` slots record lowering shapes, not producer freedom):

- Every registry operand is required and no others are accepted.
- `ADD_IMM`/`SUB_IMM` are in-place: dest, src1, and src2 are the same
  temp (`%i = ADD_IMM %i, %i, 1`).
- `CMP`/`CMP_ZERO` set flags consumed by the immediately following
  `COND_SET`; no other instruction may intervene, and flags do not
  survive a label. (A compare-and-branch producer emits `CMP`,
  `COND_SET`, then `JNE`/`JE` on the result temp.)
- `CALL` dest is present iff the callee returns non-void, and its class
  matches the declared return type; argument count and classes match the
  declared signature exactly. Variadic callees are not expressible in v1.
- `RET` operand is present iff the function returns non-void, class
  matching. Control must not fall off the end of a function.
- Integer division/modulo by zero and `INT64_MIN / -1` are undefined
  behavior, matching the internal IR. Shift counts are masked to 6 bits.
- Loads/stores through `ptr` temps are naturally aligned for their size;
  unaligned access is UB in v1. `DEREF`/`STORE_64` are the 64-bit forms.

## 6. Globals, rodata, and strings

`MOV_GLOBAL %t = ...` is written `%t = MOV_GLOBAL @counter` and loads the
64-bit word at the symbol; the target must be an 8-byte global
(`i64`/`ptr`/`f64`, the last as raw bits). Narrower globals are read
via `LEA_RIP` plus `LOAD_BYTE/16/32`, and written via `LEA_RIP` plus
`STORE_*`; `MOV_GLOBAL` on a narrow global is rejected rather than
reading adjacent storage. There is no
store-to-global opcode. Rodata addresses come from `LEA_RIP @msg`; a
string literal in a producer language is a rodata blob plus its length
passed to a runtime constructor — strings-as-handles, per the M1 scope.

## 7. Example

```zir
zir 1.0
module "fib"
extern @puts : fn(ptr) -> i32
rodata @msg : bytes = "fib(20) = 6765\n" align 1
global @counter : i64 = 0

func @fib(i64 %n) -> i64 {
entry:
  CMP_ZERO %n
  %c = COND_SET lt
  JNE %c, base
  %one = MOV_IMM 1
  %d = SUB %n, %one
  CMP_ZERO %d
  %c = COND_SET le
  JNE %c, base
  %a = SUB %n, %one
  %x = CALL @fib(%a)
  %two = MOV_IMM 2
  %b = SUB %n, %two
  %y = CALL @fib(%b)
  %r = ADD %x, %y
  RET %r
base:
  RET %n
}

func @main() -> i32 {
entry:
  %p = LEA_RIP @msg
  %ignored = CALL @puts(%p)
  %z = MOV_IMM 0
  RET %z
}
```

## 8. Reserved metadata

Metadata trails an instruction (or a parameter, for `!noalias`) as
`!key` or `!key(value, ...)` items. Unknown keys are rejected, never
ignored, so a newer producer cannot silently lose semantics on an older
loader. Duplicate `!loc`/`!noalias` items on one instruction are
rejected. Reserved in v1 syntax; `!loc` and `!noalias` are consumed
(Sprints 634/707), `!drop` is still reserved:

- `!loc("file", line, col)` — source provenance; the loader stamps
  `Instr.line/col`. Producers should emit it from day one. All
  `!loc` items in a module must name the same file (the module
  source file); a second distinct file is rejected. Line must fit
  signed 32-bit and col unsigned 16-bit.
- `!noalias(group)` — on a `ptr` parameter, or trailing a load/store
  instruction (`DEREF`, `LOAD_BYTE/16/32`, `STORE_BYTE/16/32/64`,
  `VLOADSS/VLOADSD`, `VSTORESS/VSTORESD`): the pointer does not
  alias pointers of other groups (maps to the internal
  `alias_group`; group is 1..255, and group 0 means unconstrained
  and is not written — writing `!noalias(0)` is rejected).
  Anywhere else it is rejected: on `CALL` the same internal byte
  encodes call flags, so a producer assertion must never reach the
  synthesized stream there. Sprint 707 consumes it: param groups
  seed the backend's restrict alias tagging (propagating through
  pointer arithmetic in `ir_emit`), instruction groups are
  fill-only (explicit wins), and FP load/store forms tag like the
  integer forms. The Python frontend emits a distinct group per
  `InOut` parameter. It remains a trusted assertion with
  `restrict` semantics.
- `!drop(%temp)` — ownership drop point for a handle temp, written as
  its own pseudo-instruction line. Validity is enforced at load
  (Sprint 641): the temp must be defined in the function (parameter
  or instruction dest), must be integer-class (a handle, not FP),
  and may be dropped at most once per function; violations are
  rejected. Beyond that the loader only counts drop points
  (`drop_count` on the loaded module) and performs no drop action,
  and use-after-drop is not checked. M3 (Sprint 707) consumed
  `!noalias`, not `!drop`: the Python frontend lowers checker drop
  points to runtime drop calls (`py_zir_str_drop` /
  `py_zir_list_drop`), so no producer currently emits `!drop`.
  The canonical printer does not reproduce `!drop` lines — the
  loaded model retains only the count — so `--emit-zir`
  canonicalization drops them. That is safe only while they carry
  no semantics; giving `!drop` semantics requires retaining the
  points in the model and printer in the same change.
- `!width(...)` is **not** metadata; width is an operand (section 5).

## 9. Targets and limits

The format is target-neutral. An optional `target` declaration
(`target x86_64`, `aarch64`, `aarch32`, `riscv64`, `riscv32`) constrains
which backends may compile the module; absent means any. The loader
accepts all five names, but the backend entry currently compiles
only the 64-bit targets, so a module declaring `target aarch32` or
`target riscv32` loads and is then rejected by the backend, as is
any module compiled for a 32-bit target. `--run` further requires
the host x86-64 target and a single input file. ABI placement
differences (FP lanes, stack slots) are entirely the loader's synthesis
problem. Loader resource limits are diagnostics, not aborts: module
text 16 MiB, 100,000 declarations, 16,384 function declarations,
1,000,000 instructions per module, 256 parameters/arguments per
signature, temp ids up to 2^20, 65,534 labels per function (the
synthesized entry/epilogue labels share the 16-bit label space), and
identifiers up to 127 characters. A module that loads within these
limits must compile on every supported 64-bit target: loader-accepted
but backend-rejected is a bug, gated by the backend mutation fuzz in
`make test-zir-parity`. All loader errors are error-returning with
file/line, matching the verifier contract.

## 10. Non-goals for v1

Vectors/SIMD, atomics, aggregates and by-value structs, variadics,
setjmp/longjmp, inline asm, TLS, x87/long double, 128-bit integers,
indirect calls, and addressable locals. Each arrives, if at all, as a
registry addition plus verifier-mode change — never as ad-hoc syntax.
Indirect calls are the expected first addition (function pointers are
already `ptr` values; only the call form is missing).

## 11. Implementation status

1. **Spec + registry — this document (Sprint 630).**
2. **Canonical printer for the hosted subset, golden-file gated
   (Sprint 631).**
3. **Loader parser + verifier integration, negative corpus + parser
   fuzz (Sprint 634).**
4. Backend entry: constructor + frame/symbol synthesis (section 4),
   hand-written modules execute per target.
5. **Round-trip + parity gate (M1 acceptance, Sprint 639).**
   `zerocc --emit-zir file.zir [-o out]` loads producer text and
   prints the canonical form (C input is rejected: C lowering is not
   a zir producer). `make test-zir-parity`
   (`tools/verify/zir_parity.py`) gates printer->loader->printer
   byte identity, all-59 producer-op corpus coverage, and C/ZIR/
   canonical execution parity at -O0/-O2/-O3 on x86-64, AArch64,
   and RISC-V64 (cross under qemu-user when available).
6. **Python bindings generated from the registry (Sprint 640).**
   `tools/verify/gen_zir_python_bindings.py` emits
   `python/zerocc_zir.py` from `hosted_ir_registry.tsv`: a
   `Module`/`Function` builder with one method per producer opcode
   (`and_`/`or_`/`not_` for the Python keywords), no methods for
   loader-internal ops, dest-override for variable temps, exact
   `f64:` immediates, `!loc` support, `!noalias` groups on
   parameters and load/store methods, and a `drop()` method
   emitting the reserved `!drop` pseudo-instruction. The
   checked-in module is
   never hand-edited; `make test-zir-python`
   (`tools/verify/zir_python_gate.py`, CI) gates generator freshness,
   method coverage, and builder-vs-handwritten fib execution parity
   at -O0/-O2/-O3. The Python frontend's `pyc.py --emit-zir` lowers
   through this builder (int subset in Sprint 640; the full v0
   subset in M2, Sprint 644: `str` as an opaque `ptr` handle to a
   heap runtime box, InOut targets in runtime slots, borrow checker
   ahead of lowering, CPython/C/zir gate parity).
7. **Hardening (Sprint 641).** Loader: metadata placement/duplicates,
   `!drop` validity, `MOV_GLOBAL` 8-byte targets, `private extern`,
   `ptr` initializers, global alignment floor, FP-literal overflow,
   and the section 9 resource limits aligned with backend capacities.
   Backend: narrow-integer canonicalization at signature boundaries
   and `alias_group` containment. Verifier HOSTED_V1: cond/width
   placement, call-stream encoding fields and `CALL_ARG` sequence,
   symbol-immediate validity. Gates: mixed stack-argument parity pair
   (18 parameters, both streams past the register windows),
   backend mutation fuzz in `make test-zir-parity`, and the
   `test/driver/compat_v1.zir` version-compat fixture.
8. **M2 Python frontend retarget (Sprint 644).** `pyc.py --emit-zir`
   lowers the full v0 subset (int/float/bool/str, globals, f-strings,
   builtins, short-circuit logic, ownership drops as runtime calls)
   through the generated builder; the borrow checker runs ahead of
   lowering. No format change: `str` crosses as an opaque `ptr`
   handle, InOut targets live in runtime slots.
9. **JIT execution (Sprint 702).** `zerocc --run file.zir` runs a
   single-input module on the host x86-64 JIT through the same
   loader+backend entry (`zc_zir_try_jit_tu`); globals/rodata land
   in the JIT data layout. Multi-input, `-flto`, and cross-target
   JIT reject `.zir`. No format change.
10. **M3 ownership/noalias (Sprint 707).** Param `!noalias` groups
    seed backend restrict alias tagging; instruction groups are
    fill-only; FP load/store forms tag like integer forms; the
    frontend emits a distinct group per `InOut` parameter.
    `!drop` remains reserved and unconsumed (section 8). No format
    change: this consumes syntax reserved in `zir 1.0`.
11. **Typed lists (Sprint 710).** The Python frontend's `list[int]`
    crosses as an opaque `ptr` handle to a heap `PyList` box, like
    `str`; literal/len/index, negative-index wrap, out-of-range
    `IndexError`, borrowed/owned/InOut, C/zir parity. No format
    change.

No post-M1 slice has changed the `zir 1.0` grammar, registry, or
metadata syntax; Sprints 644/702/707/710 are consumers and drivers
of the format as specified. The first format addition, when it
comes (indirect calls are the expected candidate, section 10),
arrives as a minor-version registry/metadata addition under
section 12.

## 12. Stability criteria

Within major version 1, the following are stable and will not change
meaning: the grammar and module model above; every producer opcode's
operand shape and semantics as recorded in the registry; the
frame-synthesis contract; reserved metadata syntax; and the resource
limits in section 9 as minimums (a loader may raise them, never lower
them below the stated values for a module that previously loaded).
Additions arrive as minor-version constructs (new opcodes through the
registry, new metadata keys, new declaration forms) that an older
loader rejects individually rather than misinterpreting. Tightening
that rejects previously-accepted text is permitted only for text that
was already undefined or miscompiled (the Sprint 641 class), and must
be recorded in the changelog with a regression. The compat fixture
`test/driver/compat_v1.zir` is the canary: it must keep loading,
compiling, and running unchanged.
