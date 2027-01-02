---
type: Concept
title: Global Variables, Data Section & Pointer Relocations
description: File-scope variable initializers (scalars, IEEE-754 floats, aggregate/designated init, char arrays from string literals), block-scope static locals (unsized arrays, pointer-to-string initializers, per-call stack mirror), the ZeroCCDataReloc mechanism, JIT data-page patching, and AOT .rela.<sec> emission.
resource: backend/global-data-relocs
tags: [globals, data-section, relocations, jit, aot, elf, initialization]
timestamp: 2027-01-02T05:44:52Z
generated: antigravity-agent
verified: engineering-lead
status: active
---

# Global Variables, Data Section & Pointer Relocations

ZeroCC supports file-scope variable declarations in both JIT (`--run`) and AOT (`-o`, `-c`) modes. Joint 10 Stage 1–3 (Sprints 1509–1510, 1512–1517; inventory `docs/joint-6-10-ir-pic-inventory.md`): `src/zero_cc/ir/addr_mat.h` (`ZcPicMode`: `NONE`/`PIE`/`SHLIB_NO_INTERPOSE`/`SHLIB_INTERPOSE`; `ZcAddrMatClass`: `ZC_ADDR_ABS64`, `ZC_ADDR_RIP_REL`, `ZC_ADDR_GOT_PCREL`, `ZC_ADDR_PLT32`, `ZC_ADDR_TLS_GOTTPOFF`, `ZC_ADDR_TLS_GD`; `ZcTlsModel`: `AUTO`/`LOCAL_EXEC`/`INITIAL_EXEC`/`GLOBAL_DYNAMIC`, plus `zc_symbol_binds_locally` / `zc_global_binds_locally` / `zc_func_binds_locally` / `zc_symbol_uses_pcrel_pic` / `zc_classify_tls_model`) is the single address-materialization, local-binding, and TLS-model classifier consumed by the optimizer/inliner (`inline_candidate.h`, `call.c`, `opt_row_base.c`, `opt_loop_idiom.c`) and raw/text emitters (`mc/scalar.c`, `asm_emitter.c`, `isa/riscv/riscv64.c`, and nested-function trampoline `x86_tramp_data_address`). Under x86-64 ELF `-fPIC`/`-shared` (`-fno-semantic-interposition` default, or `-fsemantic-interposition` full-PIC preemption boundary where exported `STV_DEFAULT` defs are non-local to the optimizer/inliner), `STB_LOCAL` (`static`) and `STV_HIDDEN`/`STV_INTERNAL` symbols emit `leaq sym(%rip)` (`R_X86_64_PC32`, addend `-4`), exported (`STV_DEFAULT`/`STV_PROTECTED`), weak, or undefined globals/function addresses emit `movq sym@GOTPCREL(%rip)` (`R_X86_64_REX_GOTPCRELX`, addend `-4`, zero `DT_TEXTREL`), calls stay `R_X86_64_PLT32`, and `_Thread_local` accesses emit Initial-Exec `R_X86_64_GOTTPOFF` (addend `-4`) by default under PIC or General-Dynamic `R_X86_64_TLSGD` + `R_X86_64_PLT32` (`__tls_get_addr`, Sprint 1515) under `-ftls-model=global-dynamic`. Under `-fPIE` (`ZC_PIC_PIE`), strong TU-defined symbols emit `R_X86_64_PC32` directly while undefined externals stay `R_X86_64_REX_GOTPCRELX` (avoiding copy relocations). On AArch64 (`--target aarch64 -fPIC`/`-shared`, Sprint 1516), `zc_a64_emit_mov_global_{raw,asm}()` emits `ADRP`+`ADD :lo12:` (`R_AARCH64_ADR_PREL_PG_HI21`/`ADD_ABS_LO12_NC`) for local/hidden symbols and `ADRP :got:`+`LDR :got_lo12:` (`R_AARCH64_ADR_GOT_PAGE`/`LD64_GOT_LO12_NC`) for exported/weak/undefined symbols, forwarding `-shared -Wl,-z,text` to `aarch64-linux-gnu-gcc`. On RISC-V 64/32 (`--target riscv64`/`riscv32 -fPIC`/`-shared`, Sprint 1517), `zc_rv_emit_mov_global_{raw,asm}()` emits `AUIPC`+`ADDI` (`R_RISCV_PCREL_HI20`/`LO12_I`) for local/hidden symbols and `AUIPC`+`LD`/`LW` (`R_RISCV_GOT_HI20` `20` / `R_RISCV_PCREL_LO12_I` `24`) for exported/weak/undefined symbols, `riscv64_emit_call()` emits `auipc ra, 0; jalr ra, 0(ra)` + `R_RISCV_CALL_PLT` (`19`) for PIC external/exported calls, and `link_pipeline.c`/`driver_sysroot.h` forward `-shared -Wl,-z,text` to `riscv64-linux-gnu-gcc` (with `-march=rv32gc -mabi=ilp32` on RV32). The driver forwards x86-64 ELF `-shared` (`-shared -Wl,-z,text`, linking hidden-by-default PIC compiler-support archive `zero_rt_pic.a` with zero host-libc `malloc`/`errno`/`stdio` overlap) and `-pie` to host `ld`, accepts `-fvisibility=default|hidden|protected|internal` (Sprint 1513, with prototype-to-definition explicit visibility inheritance), silences the Stage 0 `-fPIC`/`-fPIE` warning on x86-64/AArch64/RISC-V ELF (AArch32 warning removed in 10.5c; AArch32 local/hidden/rodata/FP-pool addresses use an inline literal pool (`R_ARM_REL32`, addend -12 ARM / -8 Thumb, `add pc`) and relocated const tables sit in `.data.rel.ro(.local)` since Sprint 1627; external/exported/weak/canonical addresses use `R_ARM_GOT_PREL` pools and `bl fn(PLT)` text calls, `-shared`/`-pie` forward to `arm-linux-gnueabihf-gcc -Wl,-z,text`, pool addends are implicit in the pool word with `r_addend` 0 (GNU ld double-counts otherwise), since Sprint 1628; switch/label/setjmp/nested parity raw+text, Thumb `mov pc` indirect/longjmp, pool dst>r7 via r3, text Thumb function pool bit 0, since Sprint 1629; cross-compiler matrix gate (shared/dlopen/PIE qemu-arm when toolchain present, softfp smoke), Joint 10.5 complete, since Sprint 1630), defines `__pic__`/`__PIC__`/`__pie__`/`__PIE__` at level 1 (`-fpic`/`-fpie`) or 2 (`-fPIC`/`-fPIE`, bare `-pie`/`-shared`) since Sprint 1626 (Joint 10.5a; AArch32 codegen in 1627-1630), updates `ZC_MODE_SHARED` in `driver_mode_table.h`, and gates Stage 1–3 via `make test-pic` (`tools/verify/pic_stage1_diff.py`, 51/51 checks). The global variable mini-parser lives in `src/zero_cc/jit/compile_unit.h` (`zero_cc_compile_c99` top-level loop) and is entered for any declaration that is not a function definition or a struct/enum/typedef definition.

## Supported Initializers (file scope)

- **Scalar integers**: `int g = 42;` — little-endian bytes via `zero_cc_emit_scalar_bytes`.
- **Float/double scalars**: `float gf = 1.5f;` / `double gd = 3.14;` — emitted as **IEEE-754 bit patterns** (`zero_cc_eval_const_expr_float` handles literals, char literals, unary +/- and parentheses).
- **Multi-declarators**: `int a, b = 5, c = 10;` — each declarator is registered separately (`add_global_var(c, ...)` in `src/zero_cc/types/global_vars.h`).
- **Compiler-Instance Ownership (Sprint 77)**: `global_vars` and `g_name_hash` are stored directly in `c->global_vars` and `c->g_name_hash` on `ZeroCCCompiler` (not static process globals). This allows multi-TU compilations to retain independent global variable tables and enables full multi-threaded compilation concurrency without state collisions. Multi-TU merge (`zero_cc_tu_merge` in `src/zero_cc/core/multi_tu.h`) seamlessly shifts incoming TU global data offsets and appends them to the base compiler's table.
- **Arrays**: `int ga[4] = {1,2,3,4};`, zero-init gaps `{1,0,0,4}`, partial init, and `double garr[3] = {...}` (float element bits). The registered `ZeroCCType` uses `zero_cc_type_array` so `gv->type.tag == TYPE_ARRAY` (array-to-pointer decay on use).
- **String into char array**: `char g[4] = "abc";` — truncated to fit, NUL-terminated when room; `char g[] = "hi";` infers `array_len = strlen+1`; overlong strings truncate (no NUL). `unsigned char gu[] = "glob";` is the same (`is_char_array` covers `TYPE_INT8` **and** `TYPE_UINT8` — a pre-fix silent miscompile stored a rodata pointer instead of bytes).
- **Struct/union aggregates**: `struct S gs = {5, 1.5};` (positional) and `struct S gs = {.a = 7, .c = 'z'};` (designated, any order). Values are written into a zero-cleared `calloc(size, 1)` scratch buffer at true member offsets (padding-correct) and appended in one go. Member floatness is detected from the struct's `members[]` tags (`TYPE_FLOAT`/`TYPE_DOUBLE` — see [frontend-and-types.md](./frontend-and-types.md)). A **char-array member** initialized by a string literal (positional or designated, `struct S g = {7, "glob"};`) copies the string **bytes** into the member (bounded by the member's own size, never the whole object) instead of the pointer form — pre-fix this stored an 8-byte rodata address into the member (silent miscompile: `name[0]` held the low byte of the pointer). 2-D char arrays fill one row per string (`char m[2][4] = {"ab", "cd"};`). Local-scope forms (and the leaf-alignment rules) are documented in [frontend-and-types.md](./frontend-and-types.md) — *String-Literal Initialization of Char Arrays*.
- **Pointer to string literal**: `const char *g = "abcd";` — string is appended to `.rodata`; 8 zero bytes go into `.data` plus a `ZeroCCDataReloc` (kind 0).
- **Casted function designator in an aggregate (Sprint 125)**: `{ "getcwd", (sqlite3_syscall_ptr)getcwd, 0 }` — an aggregate element that is a **cast of a function name** (a `sqlite3_syscall`/`int (*pfn)(...)` VFS table entry, e.g. sqlite's `aSyscall`) must emit a **kind-3** (function) data reloc, exactly like the bare-designator scalar branch. `zc_probe_cast_fn_elem` (`parser/init_common.c`) recognizes the `( <type> ) ident` pattern, verifies `ident` is a known function via `zero_cc_find_function`, and records `target_kind=3` with `target_extern_name=<fn>`. Pre-fix such elements fell into the scalar-constant path and evaluated to **0** — every `aSyscall[i].pCurrent` was NULL and the first VFS syscall jumped to address 0. (A cast STRING element is handled separately by `zc_probe_cast_str_elem`; the fn probe runs first and rejects non-function identifiers, so the string path is unaffected.)
- **Constant pointer/address expressions** (`src/zero_cc/jit/const_ptr_eval.h`, `zc_eval_const_ptr_expr`): built from `&global`, `&global[N]`, `&"str"[N]`, `(cast)` prefixes, `->`/`.` member chains, and integer pointer arithmetic; a pointer-pointer difference of the same base yields an integer. Emits the matching data reloc (kinds 0/1/2). Non-consuming on failure. The initializer dispatch strips a leading `(type *)` cast prefix on pointer targets (Sprint 65), so **cast-wrapped address expressions work**: `int *p = (int *)&((arr + 1)->m);` and, since Sprint 115i, bare parenthesized forms without `&` — `char *buf2 = (char *)(buf1 + 32);` (mempcpy-2: the CPE accepts a `(arr + N)` primary when the inside is a known-global address expression, element-scaled, and the integer-scalar branch emits a data reloc on a pointer CPE result instead of const-eval'ing it — pre-fix the array name const-eval'd to 0 and the pointer stored the bare offset, a guaranteed SIGSEGV at first use). The plain `char *q = p + 4;` (array decay + element-scaled offset, kind 1) and `int (*fp)(void) = foo;` (function designator, kind 3) forms have their own dispatch branches.
- **Address of another global**: `int *p = &x;` — 8 zero bytes plus a `ZeroCCDataReloc` (kind 1). The referenced global must be declared earlier (C rule).
- **Compound literals in global/aggregate initializers (Sprint 74)**: `T1 a[] = { { "", ((char *)&((T3) {1, (char *) 1})) } };` or `int *const v[1] = { &((struct S) { .s = 42 }).s };` — compound literals at file scope allocate static storage in `.data` (`__clit_anon_g_N`) with proper alignment, evaluate initializers via `zero_cc_emit_brace_init_global`, and record kind-1 relocations with optional member/index addends.
- **`const`/`volatile`/`extern`/`static`** qualifiers are accepted; `static` maps to `ELF_STB_LOCAL`.

## ZeroCCDataReloc (`src/zero_cc/types/type_system.h`)

```c
typedef struct {
    size_t data_patch_offset;   /* byte offset within .data of the 8-byte pointer */
    int    target_kind;         /* 0 = .rodata + rodata_offset
                                  1 = .data + target_data_offset
                                  2 = object defined in another TU (target_extern_name)
                                  3 = a function symbol by name (target_extern_name)
                                  4 = absolute offset within this TU's .data (address of an object)
                                  5 = code label address (&&label, target_label_name)
                                  6 = static code label difference (&&l1 - &&l2, target_label_name - target_label_name2) */
    size_t rodata_offset;
    size_t target_data_offset;
    int    target_global_idx;   /* index into global_vars[] when kind == 1 */
    char  *target_extern_name;  /* kinds 2/3 (kind 3: function-pointer data initializers,
                                  e.g. `static struct test const tests[] = {{ fn, ... }}` —
                                  including local static functions of the same TU) */
} ZeroCCDataReloc;
```

Stored in `c->data_relocs[ZERO_CC_MAX_DATA_RELOCS]` / `c->data_reloc_count` (`src/zero_cc/types/symbols.h`).

### JIT Patching (`src/zero_cc/jit/execution.h`)

JIT memory layout is `[text][rodata]` on the code page (made RX after copy) and `.data` on a separate RW page at `data_offset = code_page_sz`. After the data `memcpy`, each `ZeroCCDataReloc` is patched with the **absolute 8-byte address** `(char*)mem + data_offset + target_data_offset` (kind 1) or `(char*)mem + text_section.length + rodata_offset + target_data_offset` (kind 0). The data page remains writable, so patching happens in place before the RX transition.

### AOT ELF Object (`src/main.c` `compile_object`, `src/zero_cc/jit/elf_writer.{h,c}`)

- **Kind 0** (rodata): `R_X86_64_64` at `.data + data_patch_offset` against the `.rodata` section symbol with addend `rodata_offset + target_data_offset`.
- **Kind 1** (`&global`): `R_X86_64_64` against the target global's `STT_OBJECT` symbol (value = its `data_offset`), addend 0.
- The ELF writer supports **multiple relocation sections**: `elf_writer_add_relocation(ctx, section_idx, ...)` records the target section per entry; at write time entries are grouped into one `.rela.<sec>` section per distinct target (`.rela..text`, `.rela..data`, ...), each with `sh_info` = its target section index. The section-index convention is ELF 1-based over `ctx->sections[]` (index 0 is the null section).
- Symbol indices are `uint32_t` end to end in the ELF writer (`reloc_symbol_indices`, `elf_writer_add_relocation`, the local/global symtab remap in both ELF32 and ELF64 write paths; Sprint 1633): objects with more than 65535 symbols keep relocation targets exact instead of wrapping modulo 65536. Section indices stay `uint16_t` (`ELF_MAX_SECTIONS` 4096).
- The `-S` path emits `.data` and symbolic relocation directives. For AArch32 function pointers (kind 3), Sprint 620 emits `.long symbol` and advances four bytes, matching `R_ARM_ABS32` in raw ELF. Remaining bytes are emitted at their existing offsets. Sprint 629 uses `.long` for absolute RV32 references, matching `R_RISCV_32`. That consumes only the relocated word, keeping adjacent data intact. Integer label differences retain their recorded widths.

### Static initializer recording (Sprint 1065)

File-scope, brace, static-local, and compound-literal initializer producers
stage a `ZeroCCDataReloc` and commit it with `zc_record_static_init_reloc`.
A rejected or unresolved expression does not publish a partial edge. The
recording boundary preserves kind-specific fields; output placement, union
removal of overwritten edges and multi-TU remapping are unchanged.

### Named symbol addresses (Sprints 1093 to 1095)

The scalar and brace routes share one result for a complete external
object or named function address. Parentheses can surround `&` or its
operand. Object and function kinds stay distinct. Sprint 1094 extends
explicit address-of to checked external array indices, preserving each
selected element stride and the final byte addend. Sprint 1095 routes
external array decay through the same result. The final selected array's
element type determines the stride for subsequent pointer arithmetic.

### Static label addresses (Sprint 1092)

Brace leaves and static-local scalar pointers share label recognition and
relocation construction. A scalar accepts a plain, grouped or pointer-cast
label address only when the complete expression ends at its initializer
delimiter. Brace label differences still record the destination width.

### Grouped arithmetic before an arrow (Sprint 1083)

Sprint 1091 shares the grouped named-storage result across file scalar,
static-local scalar and brace initializers. The common result holds the
selected global or static local, byte addend, stride and first token after
the operand. Name lookup and any surrounding cast or pointer arithmetic
stay with their existing routes. Brace zero-addend global edges still
use the global-base marker where they did before.

Sprint 1090 normalizes a checked integer plus the named record array
before resolving the arrow. Both explicit address-of and array-member
decay use the same symbolic target and typed addend. Pointer subtraction
never enters that normalization.

Sprint 1089 routes direct `records->member` decay through the same
result as the grouped form. A file-scope scalar recognizes that shape
before the ordinary bare-name initializer route.

Sprint 1088 also consumes the typed arrow result when a grouped named
record-array expression selects an array member without `&`. The base
is still the enclosing object. Array-to-pointer decay sets the element
stride for subsequent offsets, without reading a scalar or pointer
member from storage.

Sprint 1087 allows the same typed path without leading arithmetic, as in
`&records->member[i]` and `&((records)->member[i])`, while keeping other
static address forms on their existing paths.

Sprint 1086 admits enum constants and integer products in the leading
offset. A checked operand boundary feeds the existing integer evaluator
without consuming later pointer additions or admitting runtime names.


Scalar and brace paths share a typed walk for an address of the form
`&((records + N)->member[i])`. The literal leading offset uses the
record stride. After the arrow, ordinary selectors use their selected
type and the existing relocation adapters consume the finished offset.
Unrelated casts, bare decay and commuted forms stay on existing paths.

### Static record values (Sprint 1082)

The static-local record brace writer diagnoses a bare, possibly grouped
read of a non-const automatic arithmetic object. Both regular brace lists and
compatible compound record copies use this check. This is not a general
constant-expression validator. Automatic aggregate initializers, enum
values, unevaluated operands and symbolic address routes are unchanged.
Const automatic operands stay on the existing path for GNU compatibility.

### Grouped named lvalues (Sprint 1080)

Scalar static paths share the typed lvalue walk for an address-of operator
applied to a parenthesized named object with member and array selectors.
The walk tracks the selected type and offset across closing parentheses;
existing caller-specific arithmetic and relocation rules still apply.
Grouped pointer arithmetic, arrow syntax and other symbol kinds stay on
separate paths.

### Named-object selectors (Sprint 1079)

`zc_init_object_selector` carries the current type, end cursor, and byte
addend for each member/index step. The direct file-scope pointer evaluator,
static brace address-of path, and static-local scalar pointer path use it.
Callers still own grouping, cast and arithmetic rules, symbol lookup, and
relocation recording. The existing mode-specific handling of irregular
selectors is preserved; this is not a new diagnostic policy.

### Symbolic string address atoms (Sprint 1077)

The file-scope pointer scanner, brace address-of path and static-local scalar
path share a literal token, encoding width, end position and byte addend in
`ZcInitStringAddr`. The file-scope constant pointer evaluator uses the same
atom for direct and grouped strings. It does not append bytes for tentative
string atoms or for a same-base expression that produces an integer. Accepted
relocation producers materialize the literal through `zc_init_string_reloc`.
The established cast/grouping walkers and per-kind relocation layout remain.

### File-scope compound record pointer leaves (Sprint 1078)

A pointer initializer that takes the address of a file-scope compound record
reserves the anonymous record's `.data` slot before running the shared brace
writer. The writer emits nested pointer edges against that slot, not against
its scratch buffer. The outer pointer targets the anonymous record and its
committed edges reach any nested record or literal. This replaces the old
scalar-only member loop, which could leave a null pointer or store a compiler
host address instead of a relocation.

### Baked static-local capture (Sprint 1076)

After completing a static-local initializer, `zero_cc_static_local_patch_init`
checks the new surviving kind-4 relocations for references to local backing
slots. Match the slot offset (absolute target minus byte addend) and synthetic
symbol before marking it address-taken. An overwritten union arm therefore
cannot disable a mirror. The AST prescan still handles runtime address-taking
and array decay. Deferred lowering retains the captured flags in saved locals.

### File-scope string decay (Sprint 1064)

A file-scope string pointer with a literal `+` or `-` offset uses the
address/addend walk already used for grouped array decay in static brace
initializers. Its base is the encoded literal in rodata; arithmetic uses the
literal element width unless a completed pointer cast changes the unit.
Grouped expressions retain the element scale inside the cast. Record the base
and byte addend separately in the existing kind-0 relocation.

### Grouped array decay (Sprint 929)

In a static brace initializer, a grouped array designator such as `(outputs)` is a symbolic address, including in a chained designator such as `.p.outputs = (outputs)`. The brace walker recognizes balanced grouping, pointer casts, and trailing constant offsets before scalar folding can read the compiler-process data buffer. The shared address-prefix walk preserves `(char *)(a + 1)` in element units and `((char *)a) + 1` in byte units. The existing data-relocation path writes the pointer at the selected leaf; no emitter changes are needed.

## Companion Conventions

- `OP_MOV_GLOBAL` (address of a global in code) emits `mov rdst, imm64(0)` + an 8-byte text reloc; the JIT patcher resolves it via `find_global_var` to the absolute data address (see [isa-backends.md](./isa-backends.md)).
- Reading a global float/double uses `ir_emit_vloadss`/`ir_emit_vloadsd` (not a 64-bit int deref); struct member loads detect floatness from semantic `TypeInfo` or, as fallback, the base struct's `members[]` tags **matched by offset** (`aux.alt`), never by name — the `s.str` union slot of `NODE_MEMBER` is overwritten by semantic analysis (see [frontend-and-types.md](./frontend-and-types.md)).
- Constant expressions at file scope (`zero_cc_eval_const_expr`, `src/zero_cc/parser/const_eval.h`) support `TK_CHAR_LIT` (value in `num_val`) in addition to numerics, `true`/`false`, `NULL` and parentheses; a no-progress guard in the aggregate-init loop prevents hangs on unrecognized tokens. `zero_cc_eval_const_expr` also now parses **casts** `(type) expr` (e.g. `(void*)0`, `((int)5)`) so initializer constant-expressions like `static void *p = (void*)0;` evaluate cleanly instead of erroring.

## Block-Scope `static` Locals (Sprint 37)

Block-scope `static` variables (including **unsized arrays** inferred from their initializer, per C99 6.7.9) share the same data-section + relocation machinery as file-scope globals, plus a per-call stack mirror so all accesses stay frame-relative (fast, no global-symbol indirection).

- **Declaration** (`src/zero_cc/parser/ast_stmt.h`): a static local is registered via `zero_cc_static_local_register` (a global entry with `static_local=1` plus a reserved `.data` slot) and a **stack mirror slot** is reserved with `zero_cc_add_local`. The initializer is baked into `.data` immediately at parse time by `zero_cc_static_local_patch_init` (the AST is never retained for static locals).
- **Sizing the unsized array up front**: an unsized `T arr[] = {...}` must be sized **before** `zero_cc_add_local`/`zero_cc_static_local_register`, or it is reserved at the 8-byte minimum and the real (larger) object overflows into the neighbour's slot. `zero_cc_measure_array_init_at` walks the initializer tokens **without consuming them** and returns the object byte size + element count; the declaration code applies it to `decl_type` before deriving `decl_ti`/`sym`. This is what makes multiple static-local arrays in one function (e.g. zerocc's own `gpr_names[]`/`xmm_names[]` in `live_range.h`, `sys_paths[]` in `preprocessor.h`) coexist without corrupting each other.
- **Pointer-to-string elements**: `static const char *names[] = {"a","b",NULL};` writes each string to `.rodata` and records a `ZeroCCDataReloc` (kind 0) per pointer slot, so both the JIT data-page patcher and the AOT `.rela..data` emitter resolve the pointers. `NULL` (and other constant expressions) evaluate via `zero_cc_eval_const_expr`. Char-array string initializers (`static char s[] = "hi"`) and braced char/numeric lists are written as raw bytes.
- **Static-local address targets (Sprint 797)**: kind-4 relocations retain the existing absolute `.data` offset for JIT and raw objects. For `-S`, the same relocation carries the static-local symbol and element addend so the text path can keep reachable backing objects and render symbolic data even if pruning or separate sections move the slots.
- **The per-call mirror** (`src/zero_cc/ir/lowering/core.c`, `static_local_mirror_in`/`_out`): at function entry the object is copied `.data` → frame, at every return the frame is copied back. Both directions copy **full 8-byte chunks** from data offset `O+off` to frame `fp + off - stack_offset` (i.e. element `i` lands at the same `fp - stack_offset + i*8` the body reads/writes). A prior bug stored chunk `off` at `fp - (stack_offset + off)` (wrong direction), scrambling multi-element arrays. The 8-byte-chunk copy is safe because the data slot and the frame slot are both allocated rounded-up-to-8.
- **Persistence**: the mirror-out runs on every return path (the epilogue helper `epilogue_for_return` is used by all return exits), so a `static` counter/array survives early `return` mid-function.
- **Variadic `va_arg`** (`src/zero_cc/core/preprocessor.h`): the built-in `stdarg.h` fallback previously redefined `va_start`/`va_arg`/`va_end` as **no-ops**, silently breaking variadic functions (`test/abi/variadic_fn`). It now maps them to `__builtin_va_start`/`__builtin_va_arg`/`__builtin_va_end`/`__builtin_va_copy` (all four are registered as object-like macros in the built-in macro table alongside `va_*`).

## Shared Early Address Result (Sprint 1097)

`zc_eval_static_init_address` returns a typed address form and end token
before writing data or advancing the cursor. `zc_commit_static_init_address`
turns that result into a committed relocation. File and block scalar
adapters keep their slot width and allocation rules; brace adapters
advance the aggregate cursor. Unsupported forms still reach the existing
fallbacks, including brace label differences and compound backing storage.

## Reversed Pointer Subtraction Diagnostic (Sprint 1136)

The file scalar address stage rejects a grouped integer-minus-record-array
operand used for member selection. Recognizing the invalid expression
records the `-` token and the initializer terminator without evaluating
its operands. The commit stage emits the diagnostic and records no
relocation. Other scopes and valid pointer arithmetic keep their routes.

## Trailing Offsets of External Elements (Sprint 1135)

An explicit external array element carries the typed index addend into
the checked trailing arithmetic walker. A pointer cast changes the
stride only where it applies to the left operand. The finished expression
keeps its symbol and byte addend in the external-object relocation;
decay and non-array object handling are unchanged. The split-source
matrix checks file and block static pointers, brace leaves and automatic
controls across all optimization levels.

## Leading Offsets of External Arrays (Sprint 1134)

The checked leading addition route can resolve an external array when
no local or same-TU object binds the name. It scales the offset by the
declared selected type, including for a literal-indexed element and a
checked pointer cast. The result uses the existing external object
relocation with the symbol and byte addend. Trailing-only recognition
and unsupported syntax keep their previous paths.

## Visible Block Storage in Brace Pointers (Sprint 1133)

A static brace pointer initializer resolves a visible block static before
any same-named file object. Early named lvalue and array decay recognition
share this lookup with the brace address-of and decay compatibility paths.
This includes grouped record-array member addresses. Non-pointer brace
leaves and the conditions for admitting offsets keep their earlier rules.

## Shared Named Address Recognition (Sprint 1132)

The static initializer dispatcher recognizes a named address prefix and
resolves its storage once, before selecting an explicit lvalue or array
decay. Block scalars keep their static-local-first lookup, brace leaves
keep global-first lookup, and file scalars use globals. Each route keeps
its existing offset and shadowing rules and relocation marker. The grouped
record-array arrow and non-pointer brace compatibility routes still have
valid callers and remain separate.

## Division Offsets That Read a Local (Sprint 1131)

After resolving a named static address, the diagnostic scan can recognize
bounded division involving a mutable local integer, even if the local
shadows an enum. A complete initializer gets the nonconstant-initializer
diagnostic without evaluating the local or materializing a relocation.
Trailing decay, explicit element addresses and leading integer additions
use the same scan. Fixed `sizeof` reads the type only; automatic
initializers and unrecognized forms keep their previous paths.

## Checked Grouped and Enum Divisors (Sprint 1130)

Grouped integer arithmetic, builtin integer casts and resolved enums can
provide a divisor within a checked static offset. The usual atom and
operator scan must recognize the complete integer operand before the
shared checked evaluator runs. A valid quotient of zero still produces
the original address, while a divisor that evaluates to zero reports an
error and does not produce a relocation.

## Checked Minus-One Quotients (Sprint 1129)

A bounded integer offset with a recognized `-1` divisor evaluates
through the ordinary constant parser's checked mode. Integer promotions
and usual arithmetic conversions determine the operation width. Zero is
a valid result; division by zero and signed arithmetic overflow report
separate status from a value. A complete static address with a reported
error makes no relocation. Other constant expressions use the unchanged
ordinary route, and unsupported address syntax keeps its fallback.

## Fixed Rows of Variable-Length Arrays (Sprint 1128)

A literal subscript of a variable-length local array can select a row
whose type has a constant size. The checked `sizeof` path uses that
selected size for a static offset or divisor. A selected row still sized
at runtime is not accepted as a constant and keeps its diagnostic.

## Runtime Size in Static Offsets (Sprint 1127)

A diagnostic-only scan checks complete named static array offsets for
runtime `sizeof`. It uses the ordinary size query to distinguish a
runtime-sized array or selected row from a fixed-size value. As for a
known zero divisor, a recognized invalid offset produces a diagnostic
without recording a relocation. Automatic expressions keep their
runtime size path.

## Bounded Negative Divisors (Sprint 1126)

The checked offset scan can establish a negative literal or grouped
literal difference below minus one. Signed and unsigned quotient
semantics stay in the ordinary evaluator. Existing zero diagnostics
stay in place, and minus one does not enter the new stage because the
numerator has not been proved safe for that case.

## Unevaluated Postfix Sizes (Sprint 1125)

A fixed modifiable integer name or literal-indexed fixed array element
can have a single postfix increment or decrement inside checked
`sizeof`. The existing type walker confirms the complete operand and
its size without evaluating the increment or decrement. The same check
applies when the size is an offset divisor. Variable sizes and general
postfix expressions remain outside this route.

## Whole-Sum Pointer Casts in Leading Offsets (Sprint 1124)

When an integer pointer cast wraps a grouped leading sum, the inner
address uses the original leading offset route through its closing
parenthesis. The cast type sets the stride only for offsets outside
that parenthesis. The checked address suffix walker is shared.

## Right-Hand Pointer Casts in Leading Offsets (Sprint 1123)

For a named static array or literal element address, a complete cast to
an integer pointer can supply the stride in checked leading addition.
Element selection uses the array element type first. The outermost
right-hand cast supplies the scale only after its operand is complete.
A cast around the whole sum or a grouped right-hand operand with its own
arithmetic does not enter this route.

## Checked Named Sizes as Divisors (Sprint 1122)

The named static offset scan uses the same `sizeof` check for ordinary
integer operands and divisors. A resolved, positive fixed size lets the
ordinary evaluator compute the quotient. This does not admit VLA sizes,
other operand expressions, or named sizes on unrelated address paths.

## Checked Grouped Divisors (Sprint 1121)

A grouped plain integer literal or one grouped literal sum/difference can
supply a divisor if its result fits nonnegative `int`. The bounded check
establishes positivity before the ordinary constant evaluator runs, or
routes a checked named-array offset with a zero divisor to the existing
invalid result. This does not expand the general constant evaluator.

## Leading Offsets to Explicit Elements (Sprint 1120)

The leading addition stage accepts `n + &array[literal]` for a named
static array. It uses the existing typed element selector to produce the
initial byte offset, then applies the checked leading and trailing offsets
with the selected type's scale. It does not admit pointer casts or other
address-of shapes to this route.

## Invalid Checked Array Offsets (Sprint 1119)

A checked trailing offset that divides by integer literal zero gets an
invalid result from the named array route, not a miss. The shared
address commit reports a nonconstant initializer and does not write a
relocation. Unary signs and parentheses around zero are recognized.
This leaves arithmetic in other constant-expression contexts unchanged.

## Leading Integer Addition to Named Arrays (Sprint 1118)

The shared static address stage can recognize `n + array` in scalar and
brace destinations. The checked integer grammar supplies `n`; a named
file or block static array supplies its element scale. Only addition
commutes. Explicit address-of operands and pointer casts remain separate.

## Fixed Named Sizes in Offsets (Sprint 1117)

The trailing named address route accepts `sizeof(name)` and
`sizeof(array[literal])` for fixed-size local or global objects. The
regular unevaluated size lookup determines the value before scaling.
Variable-length sizes, general expressions, and new divisor forms
remain outside this route.

## Checked Positive Divisors in Named Offsets (Sprint 1116)

The trailing named address route can stage quotients with a visibly
positive plain `int` literal or a single-token builtin type size as the
immediate divisor. The existing multiplicative evaluator computes the
value before pointer scaling. Zero and general divisors remain outside
this staged route; subscripts, unnamed addresses, remainder, and
`sizeof(expression)` keep their earlier routing.

## Checked Builtin Integer Casts in Named Offsets (Sprint 1115)

Trailing named static pointer offsets recognize casts to simple builtin
integer types and use the existing constant evaluator for their arithmetic
and conversions. The offset is scaled only after conversion, so
`(a) + (unsigned char)257` selects one element past `a` on an 8-bit-byte
target. Casts to type aliases, pointer or floating types inside integer
offsets, and leading operands remain on their existing paths. Subscript
and runtime-local diagnostic admission are unchanged.

## Checked Builtin Type Sizes in Named Offsets (Sprint 1114)

Trailing named static address arithmetic can use `sizeof(char)` and
other single-token complete builtin scalar types as checked integer
atoms. The static evaluator reads the target type size through the same
constant-expression parser used elsewhere. The size probe does not
admit expression or VLA operands, casts, division, or leading offsets,
and does not change external symbols, subscripts or the runtime-local
read diagnostic probe.

## Checked Wrapped Static-Brace Lvalue Offsets (Sprint 1113)

A static pointer brace can stage `(&a[1]) + (2 * 1)` and grouped sums
through the checked named-address evaluator before its compatibility path.
The result preserves the selected object's relocation and any pointer-cast
stride. This does not change wrapped literal-only expressions, integer
casts in the offset, `sizeof`, or leading integer operands.

## Checked File-Scalar Wrapped Array Decay (Sprint 1110)

File-scope pointer scalars stage wrapped decay of a named array when the
checked offset contains a product or infix arithmetic inside an integer
group. The path preserves the cast scale, complete delimiter and typed
storage target. Bare decay, plain offsets and external arrays still use
their existing routes.

## Checked File-Scalar Named Address Offsets (Sprint 1109)

File-scope pointer scalars can stage address-of named lvalues with
checked products or grouped integer arithmetic through the common
address writer. Grouping and pointer casts preserve the scale at each
operator. Literal-only and enum-only compatibility paths, array decay,
and other constant pointer forms stay on their previous routes.

## Runtime Reads in Wrapped Block Scalar Offsets (Sprint 1108)

Before a wrapped static-local pointer initializer falls back to the
integer evaluator, reject a complete supported offset expression that
actually reads a runtime local after named array decay. The syntax probe
does not evaluate values and does not claim sizeof, conditionals, or
other unsupported operators. Shadowed enums are not constants here.

## Checked Offsets After Named Array Decay (Sprint 1107)

Static pointer braces and block pointer scalars can stage named array
decay with supported integer products, grouped sums, or enum offsets.
The same checked walker handles named lvalue offsets. Literal paths keep
their previous admission rules, and a shadowed name does not use the new
checked path. File scalars and external arrays are unchanged.

## Checked Groups on Named Lvalue Addresses (Sprint 1106)

On the address-of named lvalue path, static pointer braces and block
scalar initializers can consume checked products or grouped sums before
writing a relocation. The integer scanner accepts only supported integer
atoms and operators and must consume the entire expression. Literal-only
paths, file scalars, array decay and casts inside integer operands are
not widened by this change.

## Complete Named Array Decay (Sprint 1105)

Pointer brace leaves and wrapped static-local pointer scalars stage named
array decay through the shared address result. Grouping and pointer casts
control the scale of each literal offset; a complete delimiter is required.
Pointer-valued objects are not arrays and do not enter this route. The
file-scalar and irregular indexed forms keep their existing paths.

## Enum Offsets on Named Addresses (Sprint 1103)

Static-local pointer scalars and pointer brace leaves stage a complete
named address with an enum offset using the same checked integer operand
parser as grouped array selectors. An enum operand is accepted only when
visible and not shadowed by a local. Other address grammar keeps its old
compatibility path, and the pointer's operand type supplies offset scale.

## Wrapped Static-Local Named Addresses (Sprint 1101)

Stage a typed named relocation before the block-scope scalar integer
fallback when an outer group or pointer cast wraps `&name`. The shared
brace offset walk keeps the left operand's scale at each literal offset.
The route still looks up static locals before globals and commits only a
complete initializer. Non-pointer casts and unrelated address grammar
retain their existing paths.

## Static Compound Backing (Sprint 1100)

`zc_materialize_brace_compound` reserves the aligned data slot before
walking nested brace initializers, fills it from scratch storage, and
returns the anonymous global's index and offset. Scalar and brace
addresses share `zc_record_compound_address`; the caller keeps its name,
selector and destination rules. File-scalar compound arrays retain their
existing sizing and share the address writer.

## Complete Named Lvalues (Sprint 1099)

A complete `&name`, member selector or array subscript stages a named
address using the same typed selector walk in scalar and brace routes.
An initializer terminator must immediately follow the operand. The
brace route retains its base marker for a zero addend; the old paths
still handle outer casts and trailing arithmetic.

## String Literal Address Writer (Sprint 1098)

`zc_record_init_string_addr` materializes token-backed static string
addresses, including the file-scope constant-pointer and brace fallbacks.
It preserves the static-local scalar's folded rodata offset and the other
routes' split byte addend. Character arrays initialized by copying a
literal and generic constant values without a token are separate paths.

## Initializer Verification (Sprint 1096)

The generated [initializer matrix](../joint-3-initializer-inventory.md)
covers grouped named, external and label addresses at O0–O3. Split-source
cases check external relocation binding through raw objects, text assembly
and JIT. The LTO battery follows a live static pointer chain to a mutable
external array and verifies that the dead sibling is stripped.

## Related Concepts

- [Multi-ISA Backends & Linker/JIT](./isa-backends.md)
- [Frontend, Type System & Semantic Analysis](./frontend-and-types.md)
- [Pipeline & Two-Pass Architecture](./architecture-pipeline.md)
- [Build & Verification](./build-and-verification.md)
