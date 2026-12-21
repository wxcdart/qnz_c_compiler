---
type: Architecture
title: DWARF 4 & 5 Debug Information Architecture (-g, -gdwarf-5)
description: DWARF 4 and DWARF 5 debug information generation in ZeroCC, mapping machine code to source line/column and emitting function, variable, and type DIEs for GDB and LLDB.
resource: architecture/dwarf
tags: [dwarf, debug, elf, gdb, lldb, dwarf5]
timestamp: 2026-12-21T18:40:41Z
generated: antigravity-agent
verified: engineering-lead
status: active
---

# DWARF 4 & DWARF 5 Debug Information Architecture (`-g`, `-gdwarf-5`)

DWARF 4 default with `-g`; DWARF 5 with `-gdwarf-5`/`-gdwarf5`; off with `-g0`.
Sections: `.debug_line`, `.debug_info`, `.debug_abbrev`, `.debug_str`, plus
DWARF 5 `.debug_line_str`, `.debug_rnglists`, with relocations — stepping,
breakpoints, variable inspection, backtraces in gdb/lldb.

## 1. Line program

- Lowering (`stmt.c`/`expr.c`) propagates AST line/col onto each `Instr`; MC
  emission calls `zero_cc_dwarf_add_line()` on offset advance: `(offset,line,col,is_stmt)`.
- Tables: D4 null-terminated strings + uleb128 tuples. D5 format-described
  `(content_type,form)` arrays (`DW_LNCT_path`/`DW_FORM_line_strp` →
  `.debug_line_str`, `DW_LNCT_directory_index`/`DW_FORM_udata`); entry 0 =
  comp dir / primary source.
- `DW_LNS_set_prologue_end` at first insn after prologue (function-name
  breakpoint lands on first statement after arg stores).
- Opcodes: `DW_LNE_set_address`, `advance_pc/line`, `set_column`, `copy`,
  special opcodes, `set_file`, `DW_LNE_end_sequence`.
- `-S` path registers `.file 1` before first `.loc 1` regardless of symbol
  order; assembler writes line table; raw ELF writer unchanged.

## 2. Debug info tree

| Item | Encoding |
| --- | --- |
| CU header D4 | `unit_length`(4) `version=4`(2) `debug_abbrev_offset`(4) `address_size`(1) |
| CU header D5 | `unit_length`(4) `version=5`(2) `unit_type=DW_UT_compile 0x01`(1) `address_size`(1) `debug_abbrev_offset`(4) |
| CU DIE | `DW_AT_producer` "ZeroCC 0.1", language ANSI C99, name/comp_dir (`line_strp` D5, `strp` D4), low/high_pc (`.text`), `stmt_list`=0, D5 `ranges`→`.debug_rnglists` |
| Rnglists (D5) | header (`version=5`, addr size, segment 0, offset entries 0), `DW_RLE_start_length` relocatable `.text+0`, `DW_RLE_end_of_list` |
| Pointer/array | `DW_TAG_pointer_type` (dedup cache), `array_type`+`subrange_type` upper bound; flexible/incomplete: subrange + index type, no bound (536); VLA locals: `DW_AT_upper_bound` exprloc `*(fbreg-slot)/elem_size-1`, slot in `ZeroCCDwarfVar.vla_slot_off` (569) |
| Struct/union | member offsets `DW_AT_data_member_location`, bitfields `bit_size/bit_offset`; self/mutual recursion registers DIE offset on open |
| Enum | `byte_size/encoding/type` underlying (536/569 below), enumerator children name+`const_value` |
| Typedef | from `c->typedefs` to underlying (`ptype`/`whatis`) |
| Global/static | name, decl file/line, type, `DW_OP_addr` + `.data` reloc |
| Subprogram | non-prototype definitions: name, decl file/line, type, low/high_pc; `frame_base` `DW_OP_reg6` x86-64 / `reg29` AArch64 / `reg8` RISC-V; params/locals `DW_OP_fbreg:-offset` |

### Type DIE details (535–537, 569)

- **Base types:** primitives incl. `__int128`, `long double`. 535 exotic FP by
  flavor flag in `dwarf_get_type_ref` (gcc names/encodings): `_Decimal32/64/128`
  (4/8/16, `DW_ATE_decimal_float`), `_Float128` (16), `_Float16/__bf16` (2),
  `_Float32` (4), `complex float/double/long double/_Float128` (8/16/32/32,
  `DW_ATE_complex_float`). Before: decimal as float/double, `__float128` as
  long double, half/bf16 as `unsigned short`, complex as plain T. Member DIEs
  copy flavor flags; array DIEs propagate element flavor.
- **536:** qualifier DIEs (`atomic/const/volatile/restrict_type`, gcc nesting:
  `const volatile T`=volatile(const(T)), `const _Atomic T`=const(atomic(T)),
  `const T*`=pointer(const(T))); fixed-underlying enums real size/encoding/base
  (`enum:unsigned char` 1B unsigned, `enum:long` 8B signed, `enum_unsigned`
  recorded; traditional 4B signed int then); GNU vectors = `array_type` +
  `DW_AT_GNU_vector` flag + lanes-1 subrange; typedef'd scalar members stamped
  `TYPE_STRUCT` describe via `m->base` typedef; function pointers =
  pointer→`subroutine_type` + formal params.
- **569 residuals closed:** member pointer qualifiers nest as gcc
  (`restrict(pointer)`, `pointer(atomic)`, `atomic(pointer)`; `int *_Atomic`
  members were dropped by parser, shrinking struct); enum DIEs list only own
  enumerators (`ZeroCCEnumConst.enum_tag`); plain enum, no negative
  enumerators ⇒ unsigned; VLA bound above. Driver `dwarf569` checks.
  Remaining as of 536 (recheck): restrict on pointer member not in member
  record; `_Atomic T*` as atomic(pointer) not pointer(atomic(T)) in some
  representations.
- **Anonymous self-reference (309):** tag-less copy pointee
  (`struct S{struct{S*s;};int a;}`) keyed by member-array identity, registered
  before walking members (was unbounded DIE recursion, `pr67106`); pointee DIE
  is anonymous copy, not named `S`.
- **537 lifetime:** member `m->base`/`ZeroCCType.base` point into global type
  pool; pool freed at end of `zero_cc_compile_c99` while DWARF emits later in
  `write_compiled_object` ⇒ heap-use-after-free (garbage DIEs/segfault). Pool
  now released by `zero_cc_compiler_free`, next compilation, or LTO cleanup.
  Regression `dwarf-combined-member-records`.

## 3. Frame-pointer invariant

`-g`/`-gdwarf-5` without explicit `-fomit-frame-pointer`
(`c->omit_frame_pointer<0`) disables omission, incl. leaf/no-alloc functions,
so `DW_OP_fbreg` resolves at all opt levels.

## 4. Multi-ISA / ELF integration

Generated in `src/zero_cc/dwarf/dwarf.c`, integrated `ElfWriterCtx` via
`zero_cc_dwarf_emit()`. Relocations vs `.text/.data/.debug_str/.debug_line_str/
.debug_rnglists/.debug_abbrev` with target codes (`R_X86_64_32/64`,
`R_AARCH64_ABS32/64`, `R_RISCV_32/64`); sections `.rela.<sec>`.

## 5. Verification

`readelf -wl/-wi/-wR`; driver tests (`tools/verify/driver_tests.py`):
breakpoints by name, `next/step`, `print x/pt.x/pt`, enum `print st`,
`ptype struct Point`, `bt`, `-g0` omission, D4+D5; cross-target AArch64/RV64.
