---
type: Architecture
title: DWARF 4 & 5 Debug Information Architecture (-g, -gdwarf-5)
description: DWARF 4 and DWARF 5 debug information generation in ZeroCC, mapping machine code to source line/column and emitting function, variable, and type DIEs for GDB and LLDB.
resource: architecture/dwarf
tags: [dwarf, debug, elf, gdb, lldb, dwarf5]
timestamp: 2026-12-14T09:57:56Z
generated: antigravity-agent
verified: engineering-lead
status: active
---

# DWARF 4 & DWARF 5 Debug Information Architecture (`-g`, `-gdwarf-5`)

ZeroCC implements standard **DWARF 4** (default with `-g`) and **DWARF 5** (enabled with `-gdwarf-5` or `-gdwarf5`) source-level debugging (and disabled with `-g0`). When active, the compiler emits ELF debug sections (`.debug_line`, `.debug_info`, `.debug_abbrev`, `.debug_str`, and for DWARF 5 `.debug_line_str` and `.debug_rnglists`) and populates corresponding relocation entries in the object file, enabling full source-level stepping, breakpoints, variable inspection, and backtraces in `gdb` and `lldb`.

## 1. Line Number Program (`.debug_line` & `.debug_line_str`)

The line table tracks machine code offsets throughout AST lowering and machine code emission:
- **Source tracking**: The AST lowering pass (`lowering/stmt.c`, `lowering/expr.c`) propagates line and column numbers from AST nodes onto each generated `Instr`.
- **Address-line mapping**: Machine code emission (`lowering/mc/mc.c`) calls `zero_cc_dwarf_add_line()` whenever machine code offset advances to record `(offset, line, col, is_stmt)`.
- **Directory and file tables**:
  - In **DWARF 4**: Directory and file tables are null-terminated strings and uleb128 tuples.
  - In **DWARF 5**: Directory and file tables are format-described arrays of `(content_type, form)` pairs (`DW_LNCT_path` via `DW_FORM_line_strp` pointing to `.debug_line_str`, and `DW_LNCT_directory_index` via `DW_FORM_udata`). Entry 0 is reserved for the compilation directory and primary source file respectively.
- **Prologue end marker**: `DW_LNS_set_prologue_end` is emitted at the first instruction after the function prologue, ensuring breakpoints placed on function names land directly on the first executable statement after argument stores.
- **Line program opcodes**: Generates standard DWARF 4/5 opcodes (`DW_LNE_set_address`, `DW_LNS_advance_pc`, `DW_LNS_advance_line`, `DW_LNS_set_column`, `DW_LNS_copy`, special opcodes, `DW_LNS_set_file`, and `DW_LNE_end_sequence`).

The separate `-S` text path registers `.file 1` before its first `.loc 1`, independent of symbol order. The assembler writes the line table; this does not change the raw ELF DWARF writer.

## 2. Debug Information Tree (`.debug_info`, `.debug_abbrev`, & `.debug_rnglists`)

The `.debug_info` section encodes the compilation unit DIE and its children using abbreviated encodings defined in `.debug_abbrev`:
- **Compilation Unit Header**:
  - DWARF 4: `unit_length` (4B) -> `version` = 4 (2B) -> `debug_abbrev_offset` (4B) -> `address_size` (1B).
  - DWARF 5: `unit_length` (4B) -> `version` = 5 (2B) -> `unit_type` = `DW_UT_compile` (0x01) (1B) -> `address_size` (1B) -> `debug_abbrev_offset` (4B).
- **Compilation Unit DIE (`DW_TAG_compile_unit`)**: Attributes `DW_AT_producer` ("ZeroCC 0.1"), `DW_AT_language` (ANSI C99), `DW_AT_name` (`DW_FORM_line_strp` in D5, `DW_FORM_strp` in D4), `DW_AT_comp_dir` (`DW_FORM_line_strp` in D5, `DW_FORM_strp` in D4), `DW_AT_low_pc` / `DW_AT_high_pc` (`.text` range), `DW_AT_stmt_list` (offset 0 in `.debug_line`), and for DWARF 5 `DW_AT_ranges` pointing into `.debug_rnglists`.
- **Range Lists (`.debug_rnglists`) in DWARF 5**: Emits a DWARF 5 range list contribution with table header (`unit_length`, `version = 5`, `address_size`, `segment_selector_size = 0`, `offset_entry_count = 0`), followed by a `DW_RLE_start_length` entry relocatable to `.text` + 0, and terminated by `DW_RLE_end_of_list`.
- **Base Types (`DW_TAG_base_type`)**: Standard primitive integer and floating-point types (`int`, `unsigned int`, `char`, `unsigned char`, `short`, `unsigned short`, `long int`, `long unsigned int`, `float`, `double`, `_Bool`, `__int128`, `unsigned __int128`, `long double`) with appropriate byte size and encoding attributes. Sprint 535 added the exotic-FP base types selected by flavor flag in `dwarf_get_type_ref` (gcc naming/encodings): `_Decimal32`/`_Decimal64`/`_Decimal128` (4/8/16, `DW_ATE_decimal_float`), `_Float128` (16), `_Float16`/`__bf16` (2), `_Float32` (4), `complex float`/`complex double`/`complex long double`/`complex _Float128` (8/16/32/32, `DW_ATE_complex_float`). Before this, decimal objects masqueraded as `float`/`double` (a `_Decimal128` member/global/param/local pointed at the 8-byte `double` DIE), `__float128` as `long double`, `_Float16`/`__bf16` as `unsigned short`, and `_Complex T` as plain `T`. Member DIE construction copies the flavor flags (`is_decimal`/`is_half`/`is_bf16`/`is_complex`/`is_float32`) and array DIEs propagate an element flavor riding on the array type (array members, typedef'd arrays) to the element. Sprint 536 closed the sibling gaps: qualifier DIEs (`DW_TAG_atomic_type`/`const_type`/`volatile_type`/`restrict_type` wrapping `DW_AT_type`, gcc nesting — `const volatile T` is volatile(const(T)), `const _Atomic T` is const(atomic(T)), `const T *` is pointer(const(T))); fixed-underlying enums carry real `DW_AT_byte_size`, `DW_AT_encoding` and underlying base type (`enum : unsigned char` is 1-byte unsigned, `enum : long` 8-byte signed; signedness recorded on the type as `enum_unsigned` at underlying-application time; traditional enums stay 4-byte signed int, where gcc may pick unsigned int when all enumerators are non-negative); GNU vector types describe as `DW_TAG_array_type` with `DW_AT_GNU_vector` flag_present and a lanes-1 subrange (typedef/global/param/local/member — previously int or an anonymous struct); typedef'd scalar members stamped `TYPE_STRUCT` in the member record (complex, `_Float32`, vector, enum) describe via the full typedef type in `m->base`; function pointers describe as pointer to `DW_TAG_subroutine_type` with formal-parameter children; flexible/incomplete arrays get a subrange with index type and no upper bound. Remaining gaps: restrict on a pointer member is not recorded in the member record, `_Atomic T *` describes as atomic(pointer) rather than gcc's pointer(atomic(T)) (the type representation does not distinguish it from `_Atomic(T *)`), VLA subranges carry no bound expression, plain-enum unsigned choice, every enum DIE lists all enumerators in the TU (no per-enum association in the constant pool). Sprint 537 fixed the member base-record heap corruption 536 recorded: member `m->base` records (and every `ZeroCCType.base`) point into the global type pool, which was freed at the end of `zero_cc_compile_c99` while DWARF emission runs afterwards in `write_compiled_object` — a heap-use-after-free (ASan: `dwarf_get_type_ref` reading a vector typedef base freed by `zero_cc_type_pool_free`) that described garbage member DIEs (nameless 59-byte enum, vector member as `int`) or segfaulted the compiler, depending on heap reuse. The pool now outlives compilation and is released by `zero_cc_compiler_free`, the next compilation's start, or LTO cleanup; the combined atomic/decimal/enum/vector/complex/_Float32 member shape is a driver regression (`dwarf-combined-member-records`).
- **Pointers & Arrays (`DW_TAG_pointer_type`, `DW_TAG_array_type`, `DW_TAG_subrange_type`)**: Pointer types referring to base and compound types (with deduplication cache) and array types with upper bound subranges.
- **Structures & Unions (`DW_TAG_structure_type`, `DW_TAG_union_type`, `DW_TAG_member`)**: Complete emission for named and anonymous structures and unions, recording member byte offsets (`DW_AT_data_member_location`) and bitfields (`DW_AT_bit_size`, `DW_AT_bit_offset`). Self-referential and mutually-recursive structs (e.g. linked list nodes) register their DIE offsets immediately upon opening, preventing infinite recursion while resolving member pointer types.
- **Anonymous self-referential members (Sprint 309)**: a member whose pointee is a tag-less copy of the enclosing struct (`struct S { struct { S *s; }; int a; };`) used to re-emit a fresh anonymous DIE each level and overflow the stack under `-g` (c-torture compile/pr67106). Anonymous structs and unions with a member array are now keyed by that array's identity and registered before their members are walked, so the recursion stops at the first repeat. The pointee DIE is the anonymous copy, not a named `S`.
- **Enumerations (`DW_TAG_enumeration_type`, `DW_TAG_enumerator`)**: Enumeration types with `DW_AT_byte_size`, `DW_AT_encoding` and `DW_AT_type` naming the underlying base type (Sprint 536: fixed-underlying enums use their real size/signedness, traditional enums 4-byte signed int), and enumerator children with names and signed constant values (`DW_AT_const_value`), enabling symbolic evaluation in GDB/LLDB.
- **Typedefs (`DW_TAG_typedef`)**: Aliases from `c->typedefs` mapped to underlying base and composite types (`size_t`, `uint32_t`, etc.), enabling `ptype` and `whatis` commands.
- **Global & Static Variables (`DW_TAG_variable`)**: Emits `DW_AT_name`, `DW_AT_decl_file`, `DW_AT_decl_line`, `DW_AT_type`, and `DW_AT_location` (`DW_OP_addr <data_offset>`) with `.data` relocations.
- **Subprograms (`DW_TAG_subprogram`)**: Emitted for each non-prototype function definition:
  - `DW_AT_name`, `DW_AT_decl_file`, `DW_AT_decl_line`, `DW_AT_type`, `DW_AT_low_pc`, `DW_AT_high_pc`.
  - `DW_AT_frame_base`: Architecture-specific frame pointer register (`DW_OP_reg6` on x86-64, `DW_OP_reg29` on AArch64, `DW_OP_reg8` on RISC-V).
  - Formal Parameters (`DW_TAG_formal_parameter`): `DW_AT_location` via `DW_OP_fbreg: -offset`.
  - Local Variables (`DW_TAG_variable`): `DW_AT_location` via `DW_OP_fbreg: -offset`.

## 3. Frame-Pointer Preservation Invariant

To ensure reliable local variable and parameter evaluation across all optimization levels:
- When `-g` or `-gdwarf-5` is enabled and `-fomit-frame-pointer` has not been explicitly requested (`c->omit_frame_pointer < 0`), frame pointer omission (`omit_frame_pointer`) is disabled.
- Functions retain their standard prologue (`push %rbp; mov %rsp, %rbp` on x86-64), ensuring `DW_OP_fbreg: -offset` resolves correctly during GDB inspection.
- Leaf functions with no stack allocations maintain their frame pointer under `-g` instead of omitting it.

## 4. Multi-ISA and ELF Writer Integration

- Section headers `.debug_line`, `.debug_info`, `.debug_abbrev`, `.debug_str`, and for DWARF 5 `.debug_line_str` and `.debug_rnglists` are generated in `src/zero_cc/dwarf/dwarf.c` and integrated with `ElfWriterCtx` in `zero_cc_dwarf_emit()`.
- Relocations against `.text`, `.data`, `.debug_str`, `.debug_line_str`, `.debug_rnglists`, and `.debug_abbrev` are emitted using the active target ISA's relocation codes (`R_X86_64_32/64`, `R_AARCH64_ABS32/64`, `R_RISCV_32/64`).
- Relocation section names follow the canonical standard `.rela.<sec>` (GNU ld and readelf compatible).

## 5. Verification

- **Readelf validation**: `readelf -wl` confirms line program decoding and directory/file table structure; `readelf -wi` verifies compilation unit header (DWARF 4 vs DWARF 5 `DW_UT_compile`), struct/union/enum/typedef, and variable DIE hierarchy; `readelf -wR` verifies `.debug_rnglists` table formatting.
- **GDB regression suite**: Covered by automated driver tests in `tools/verify/driver_tests.py` testing breakpoints by function name, line stepping (`next`/`step`), scalar and struct variable evaluation (`print x`, `print pt.x`, `print pt`), enum symbol evaluation (`print st` -> `STATUS_BUSY`), type inspection (`ptype struct Point`), backtraces (`bt`), and `-g0` omission in both DWARF 4 and DWARF 5 modes. Cross-target emission verified for AArch64 and RISC-V 64.
- **Sprint 569 residuals**: member pointer qualifiers nest as gcc (`restrict(pointer)`, `pointer(atomic)`, `atomic(pointer)`; `int * _Atomic` members were previously dropped by the member parser, shrinking the struct); enum DIEs list only enumerators registered under that enum's tag (`ZeroCCEnumConst.enum_tag`), and a plain enum with no negative enumerators is unsigned; VLA locals emit `DW_AT_upper_bound` as an exprloc over the runtime-size slot (`*(fbreg -slot)/elem_size - 1`, slot offset snapshotted into `ZeroCCDwarfVar.vla_slot_off`). Regression: driver_tests dwarf569 checks.
