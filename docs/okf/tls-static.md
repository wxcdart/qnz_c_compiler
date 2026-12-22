---
type: Concept
title: Static TLS (_Thread_local) Support
description: x86-64 local-exec thread-local storage in ZeroCC ELF output, the JIT single-slot fallback, declaration and IR paths, and verified fixture coverage.
resource: backend/tls-static
tags: [tls, thread-local, tdata, tbss, tpoff, x86-64, elf, jit, aot, abi]
timestamp: 2026-12-22T00:31:24Z
generated: antigravity-agent
verified: engineering-lead
status: active
---

# Static TLS (`_Thread_local`) Support

ZeroCC's x86-64 ELF AOT path uses **local-exec TLS** for the file-scope
`_Thread_local` definitions described here. The GNU spelling `__thread`
and the spelling `thread_local` are also recognized. The JIT (`--run`)
uses ordinary data-section storage instead: a variable has one slot in the
JIT image, not a separate instance per thread. A passing JIT test is not
proof of per-thread behavior.

## Declarations and storage

- `zero_cc_decl_thread_local()` in `src/zero_cc/jit/compile.c` handles the
  file-scope form. Its dispatch and the finalization call are in
  `src/zero_cc/jit/compile_unit.c`. The handler parses the type and optional
  constant initializer, calls `c->tgt.tls_backend->declare()`, and registers
  an ordinary `ZeroCCGlobalVar` marked `is_tls` plus a semantic-scope symbol.
- The declaration path rejects array declarators and object sizes outside
  1–8 bytes. The fixture below covers narrow integers, `long`, `int *`,
  and initialized `double`. A scalar `float` initializer is narrowed to
  `float` before packing its four bytes for JIT and AOT. These checks do
  not guarantee every type or initializer of that size. Address
  expressions in the initializer are not supported by this path.
- `ZeroCCTLSBackend` (`src/zero_cc/jit/backends.h`) defines `declare` and
  `finalize`; the default implementation is `src/zero_cc/jit/tls_backend.c`.
  The default backend rejects non-x86-64 targets. On AOT `declare` records
  the variable and returns a placeholder offset. At the end of the
  translation unit `finalize` packs initialized entries into `.tdata` in
  declaration order, then places uninitialized entries in `.tbss`, aligning
  their offsets relative to the end of `.tdata`. It patches each global's
  `data_offset` and records the image and layout in
  `c->out.tls_data_section`, `c->out.tls_bss_size` and
  `c->out.tls_block_align` (the recorded block alignment is capped at 8).
  On JIT `declare` appends aligned bytes to `c->out.data_section` and
  returns that offset; `finalize` does nothing.

## Address lowering and emission

`ir_emit_global_addr()` in `src/zero_cc/ir/lowering/internal.h` selects
`OP_TLS_LEA` for an AOT TLS global and the normal `OP_MOV_GLOBAL` for a
JIT TLS global. `ir_emit_tls_lea()` in `src/zero_cc/ir/ir_emit_inline.h`
puts the symbol name in `Instr.imm64`. Loads and stores then use the
ordinary width-aware operations on the resulting address.

For AOT, both the machine-code path (`src/zero_cc/ir/lowering/mc/scalar.c`)
and the GNU assembly path (`src/zero_cc/ir/asm_emitter.c`) use the thread
pointer and a link-time displacement. For example, with `%rax` as the
address result:

```asm
movq %fs:0, %rax
leaq var@tpoff(%rax), %rax
```

`R_X86_64_TPOFF32` applies to the `lea` instruction's 32-bit displacement.
There is no GOT load. Initial-exec is a different model: it uses a TLS
offset loaded through a GOT entry (`@gottpoff`/`R_X86_64_GOTTPOFF`).

## ELF output

The direct object writer in `src/main.c` uses `SHT_PROGBITS` for `.tdata`
and `SHT_NOBITS` for `.tbss`, both with `SHF_ALLOC | SHF_WRITE | SHF_TLS`.
It emits a symbol for each TLS global, at a section-relative offset, and
writes `R_X86_64_TPOFF32` for its recorded TLS relocations. On the raw path
these symbol entries are `STT_OBJECT`; GNU `as` marks the TLS labels as
`STT_TLS` when assembling the text path. The text writer in
`src/zero_cc/driver/driver_asm.h` emits `.tdata,"awT",@progbits` and,
when needed, `.tbss,"aw",@nobits`; GNU `as` recognizes `.tbss` as a TLS
section. Both paths keep these variables out of ordinary `.data`.

## Extern declarations (Sprint 975)

`extern _Thread_local T x;` (either specifier order) registers an
`is_tls`/`is_extern` global with no storage in the declaring TU, so
accesses emit `OP_TLS_LEA`/`R_X86_64_TPOFF32` against an undefined
`STT_TLS` symbol and alias the defining TU's slot. Defined TLS symbols
are emitted `STT_TLS` on the raw path too (previously `STT_OBJECT`,
which GNU ld rejects against a TLS reference). Before this, the extern
handler dropped `_Thread_local`, accesses used the absolute template
address (stale reads, invisible writes, `&x` fault). A definition after
an extern declaration in the same TU supersedes it. The own linker
still rejects `.tdata` sections. Regression:
`test/driver/tls_extern_{main,impl}.c` (`tls-extern2`).

Initializer encoding (Sprint 976): `_Complex` initializers (element
widths summing to at most 8 bytes) use the shared
`zc_encode_complex_init` encoder; `_Float16`/`__bf16` store
binary16/bfloat16 bits. Before this the scalar-double evaluation
summed complex parts into the real slot and truncated half/bf16
patterns. `_Complex double` and `long double` TLS remain diagnosed
(over the 8-byte limit). Regression `test/jit/tls_init_widths.c`.

## Verification

`test/jit/tls.c` checks initialized and zero-initialized variables declared
in mixed order, function round trips, and address-taking and stores
through a pointer. The focused Sprint 962 check compared JIT (`--run`),
direct ELF (`-c` then host `gcc -no-pie`), and GNU assembly (`-S`, assemble,
then host `gcc -no-pie`) at `-O0` through `-O3`. All three produced the same
output at each level. The default `zerocc -o` route and host GCC static
link were checked at `-O0`. This single-thread fixture does not test
per-thread isolation or promise shared-library TLS support.
`test/jit/tls_float_initializer.c` checks the exact bits of positive and
negative file-scope `float` initializers, including negative zero.
