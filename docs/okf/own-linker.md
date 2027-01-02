---
type: Concept
title: ZeroCC Own Linker (T2) - ELF Reader, ar Reader, Static ET_EXEC Output (all 5 ISAs)
description: ZeroCC's static ELF linker and archive tools for five targets, including relocations, entry stubs, static PIE, and the make test-linker gate.
resource: linker
tags: [linker, elf, ar, aot, x86-64, aarch64, aarch32, riscv64, riscv32, relocations, zero-rt, static-pie, thunks]
timestamp: 2027-01-02T00:31:39Z
generated: pi-agent
verified: engineering-lead
status: active
---

# ZeroCC Own Linker (T2)

`zerocc a.c b.c --zerocc-link -o app` uses ZeroCC's own linker to produce
a static ELF executable (`ET_EXEC`). By default it links the matching
freestanding [zero_rt](./zero-rt.md) archive without requiring a host C
library. If the inputs do not supply `_start`, the linker generates one.
`--no-zerocc-rt` omits the automatic runtime archive; the inputs must then
provide any runtime symbols they use.

| Target | ELF class | Default text address | Runtime archive |
| --- | --- | --- | --- |
| `x86-64` | ELF64 | `0x400000` | `zero_rt.a` |
| `aarch64` | ELF64 | `0x400000` | `zero_rt_aarch64.a` |
| `aarch32` | ELF32 | `0x8000` | `zero_rt_aarch32.a` |
| `riscv64` | ELF64 | `0x10000` | `zero_rt_riscv64.a` |
| `riscv32` | ELF32 | `0x10000` | `zero_rt_riscv32.a` |

Inputs must agree on ELF class and machine type. The `--zerocc-link-pie`
option selects the [x86-64 static PIE variant](#static-pie-on-x86-64).

On ARM32, the ELF reader decodes the in-place signed `R_ARM_ABS32`
addend from the target section of an `SHT_REL` record. `SHT_RELA` keeps
its explicit addend. The linker gate covers positive, negative, and zero
addends with both ordinary and garbage-collected links, including mixed
REL/RELA objects (Sprint 1200).

ZeroCC's own ARM objects carry no such attributes and their `e_flags` is the
EABI5 value from the target table (see [target-model](./target-model.md)).

For hosted ARM32 executables, the linker reads the public file-scope
`aeabi` build attributes from direct objects and selected archive members.
`Tag_ABI_VFP_args` declares base AAPCS, VFP AAPCS, or compatibility with
both. When GCC omits the base tag, a nonzero `Tag_ABI_FP_number_model`
without `Tag_nodefaults` supplies base-PCS evidence. Untagged inputs and
neutral assembly do not pick a PCS, and unused archive members do not
participate. A known base/VFP conflict reports both object names, and
unsupported toolchain-specific PCS declarations are diagnosed. ELF
executables carry EABI5 plus the matching float bit when a PCS was found;
no explicit float bit is set when no accepted input picks one. This does
not infer the PCS of historical untagged objects, change object emission,
or change bare-metal linking (Sprint 1201).

## Relocatable partial linking on x86-64

`zerocc -r first.o second.o -o combined.o` combines direct little-endian
x86-64 ELF64 relocatable objects into one `ET_REL` object. Without `-o`, it
writes `a.out`, still a relocatable object; give the output an `.o` name when
passing it to the ZeroCC driver for another link. It does not start a system linker,
add a runtime or entry point, or apply relocations to section data. Feed its
output into another partial link, the own static linker, or GNU `ld`.

The linker combines aligned same-name sections, keeps local symbols in their
input namespaces, resolves strong over weak definitions, retains unresolved
symbols, and rebases RELA offsets and section-symbol addends. Ordinary
`PROGBITS`/`NOBITS`, GNU stack markers, `.comment`, and simple `.eh_frame`
records are supported. Inputs need one ordinary symbol table. Archives,
linker scripts (977: symbol expressions evaluate multi-pass after layout — symbol refs, ABSOLUTE/ADDR/SIZEOF/LOADADDR/MAX/MIN/ORIGIN/LENGTH/ALIGN, unary/shift/bitwise; unevaluable = link error, never silent 0; `. += n` and `. = ALIGN(...)` after input sections diagnosed unsupported), other ISAs, groups/COMDAT, TLS, COMMON, LTO,
and section metadata or relocation forms that cannot be preserved
safely are rejected. GNU property notes merge as GNU `ld -r` does
(Sprint 1279, after the Dec 25 nightly `partial-empty-path` failure on
an ordinary GCC object): x86 FEATURE_1 (IBT/SHSTK) intersects, USED
properties union, both drop when any input lacks them, and NEEDED
properties union and survive inputs without a note. Malformed notes
and unsupported property types are rejected, never stripped.

## PE/COFF objects (1364)

COFF keeps the addend in the patched field, so the object writer clears every
RIP-relative field it emits a relocation for. Static initializers become
`.data` ADDR64 relocations, zero-initialized globals live in `.bss`, const
globals stay in `.data`, and internal-linkage symbols use the STATIC storage
class, which `zero_cc_pe_link_objects` never matches across objects. The direct
(single compilation) writer patches the same addresses itself. Both use
`pe_data_reloc_ref`, so a new `target_kind` is classified in one place.

## Repeated static archives

Sprint 818 coalesces input spellings that refer to the same physical archive and the same bytes. Identity comes from the opened file, so relative/absolute spellings and symlinks share one extraction state without suppressing same-named definitions from distinct archives. If file identity is unavailable, only identical path spellings and unchanged content are coalesced. The existing greedy fixpoint already revisits every input archive and is unchanged. The linker gate covers all three alias forms and a genuine conflict across distinct archives.

## Components (`src/zero_cc/linker/`)

| File | Role |
|---|---|
| `elf_reader.{h,c}` | Little-endian ELF32/ELF64 **ET_REL** reader: section headers, symbol and string tables, and relocation sections associated with their target via `sh_info`. Supports `EM_X86_64`, `EM_AARCH64`, `EM_ARM` and `EM_RISCV`; ELF32 is used for ARM and RV32. |
| `ar_reader.{h,c}` | Classic `ar` archive reader (GNU/BSD/LLVM ar): 60-byte member headers, long-name (`#1/NNN` BSD and `/offset` GNU via `//` member), index-member skipping (`//`, `__.SYMDEF`, `Sym64 Table`). Members are returned as views into the archive image. |
| `ar_writer.{h,c}` | Native `ar` archive writer (Sprint 148): creates standard deterministic GNU-format `.a` static archives with `/` ELF symbol index table (big-endian symbol count, offset array, and symbol names) and `//` long filename table for names > 15 characters. CLI driver `--ar` (`rcs`, `t`, `x`). Replaces host system `ar` in runtime archive generation (`zero_rt*.a`). |
| `pe_writer.{h,c}` | Windows PE/COFF native output writer (Sprint 246 & 249): standalone PE32+ console/GUI executables (`.exe`), dynamic link libraries (`.dll`, `-shared`) with `.edata` export table, relocatable COFF objects (`.obj`, `-c`), multi-DLL `.idata` dynamic imports (`KERNEL32.dll`, `msvcrt.dll`), and IAT indirect jump thunks. |
| `macho_writer.{h,c}` | macOS Mach-O 64-bit native output writer (Sprint 251 & 255): standalone executables (`MH_EXECUTE`), dynamic link libraries (`MH_DYLIB` / `.dylib`, `-shared`) with `LC_ID_DYLIB`, relocatable objects (`MH_OBJECT` / `.o`, `-c`), `__PAGEZERO`/`__TEXT`/`__DATA_CONST`/`__DATA`/`__LINKEDIT` segments (Sprint 1612: `__got`/`__mod_init_func`/`__mod_term_func` in `__DATA_CONST` with `SG_READ_ONLY`, per-segment bind/rebase indices; objects keep `__mod_init_func` in `__DATA` like clang), dynamic loader commands (`LC_LOAD_DYLINKER`, `LC_LOAD_DYLIB`), `LC_MAIN` entry point, deterministic `LC_UUID` + `LC_BUILD_VERSION` (Sprint 1608), and multi-TU object linker (`zero_cc_macho_link_objects`). |
| `macho_reader.{h,c}` | macOS Mach-O 64-bit object reader (Sprint 255): validates `MH_MAGIC_64` (`0xfeedfacf`), parses `LC_SEGMENT_64` section tables (`__text`, `__cstring`, `__data`, `__bss`), section relocation records (`ZeroCCMachORelocation`), and `LC_SYMTAB` symbol tables (`ZeroCCNlist64`). |
| `linker.{h,c}` | `zero_cc_link_exec(out, objects, archives, err)`: the static `ET_EXEC` / static-PIE pipeline below. |
| `linker_shared.{h,c}` | Joint 10 Stage 4 (Sprints 1520–1522): `zero_cc_link_shared()` x86-64 ELF64 `ET_DYN` shared-library builder (`linker_shared_internal.h` for ELF/hash helpers) — strict W^X RX (`PT_LOAD` #0) + RW (`PT_LOAD` #1) segments, `PT_DYNAMIC`, `PT_GNU_STACK`, `.dynsym`/`.dynstr` (unhashed undefs before bucket-sorted exported defs), `.gnu.hash` + SysV `.hash`, `.got` (`R_X86_64_GLOB_DAT`), `.rela.dyn` (`R_X86_64_RELATIVE` sorted first with exact `DT_RELACOUNT`, plus `R_X86_64_64`), eager-binding (`DF_BIND_NOW`) `.plt` (`endbr64; jmpq *slot(%rip)`) + `.got.plt` + `.rela.plt` (`R_X86_64_JUMP_SLOT` / `DT_PLTGOT`/`DT_JMPREL`/`DT_PLTRELSZ`/`DT_PLTREL`) for undefined external calls (Sprint 1521), `ET_DYN` input inspection (`zc_elf_dyn_inspect()` in `elf_reader.{h,c}`) for `-l<name>.so` / positional `.so` inputs emitting deduplicated `DT_NEEDED`, `.init_array`/`.fini_array` priority sorting, `-Wl,-soname,<name>` (`DT_SONAME`), and strict rejection of non-PIC read-only absolute relocations (zero `DT_TEXTREL`). Wired to `zerocc -shared --zerocc-link` and automatic empty-`PATH` fallback on x86-64 ELF (Sprint 1522, auto-linking `zero_rt_pic.a`). Gated in `make test-pic` (58/58 PASS) and `make test-sysroot` (28/28 PASS). |

Sprint 900: single-translation-unit `-fseh` records machine prologue
instruction ends and the actual GPR and XMM save slots before writing
`.pdata` and `.xdata`. RBP points at the caller's saved RBP. Large frames
probe and allocate the remaining area below the fixed RBP-anchored region,
which preserves the four-bit unwind frame offset and real frame walks.
Realigned bodies still restore RSP from RBP in a recognized Win64 epilogue.
The PE byte verifier checks metadata independently of objdump's annotations;
the Windows SDK fixture separately uses the native unwinder.

Sprint 1360: that path is the default for a PE image built from one source
file (`driver_opts.h`); `-fno-unwind-tables` and `-fno-seh` refuse it.

Sprint 1419: the same default covers COFF `-c` objects and multi-file
links. One builder (`pe_unwind.h`) decides which functions carry unwind
info and encodes their `UNWIND_INFO`; the single-unit writer adds section
RVAs, the COFF writer stores the entry fields as addends of
`IMAGE_REL_AMD64_ADDR32NB` relocations against the `.text`/`.xdata`
section symbols (the form GNU ld/MinGW place). `zero_cc_pe_link_objects`
merges input `.pdata`/`.xdata`, applies those relocations, sorts entries
by begin address, validates them (in `.text`, non-overlapping, unwind
field in `.xdata` or chained into `.pdata`) and publishes the exception
directory; a malformed table fails the link. `-fno-seh` at link time
drops input tables; objects compiled without them contribute none.
`--gc-sections` keeps a unit's entries exactly when its `.text` is live.
ELF output is unchanged; `-S` emits no `.seh` directives.

Driver integration (`src/main.c`): `--zerocc-link` (with `-o`) selects the
own linker; supports x86-64, aarch64, aarch32, riscv64, and riscv32 (rejected with a clear error otherwise).
`--zerocc-link-pie` selects the **static-PIE** variant (x86-64 only; see
below). Inputs may be `.c` (compiled to a temp `.o`), prebuilt `.o` (passed
through), or `.a` (archive extraction).

## Pipeline

1. **Load** all `.o` inputs.
2. **Resolve symbols** (first pass): builds the global name table including
   UND entries; strong/weak rules, `SHN_COMMON` merging (max size,
   materialized into `.data`), section symbols bound to their output
   section; duplicate **strong** definitions are a multiple-definition
   error.
3. **Extract archives** (greedy to fixpoint, the classic archive
   algorithm): a member is pulled in when it defines a symbol currently
   undefined in the loaded set; rescan rounds handle members whose
   definitions make new symbols undefined. Extraction markers use the
   stable member-data pointers.
4. **Resolve each accepted member immediately**: record its definitions
   and newly undefined symbols before probing later members. A later member
   that only offers an already satisfied symbol stays in its archive. Strong
   duplicates still fail when both objects are required for other symbols.
5. **Dead Section Elimination (`--gc-sections`, Sprint 190 & Sprint 213)**:
   When `--gc-sections` (or `-Wl,--gc-sections`) is requested, the linker performs
   mark-and-sweep garbage collection over all input object sections prior to layout:
   - **Roots**: Entry symbols (`_start`, `Reset_Handler`, `main`, script `ENTRY(...)`,
     CLI entry `-e <sym>` / `--entry <sym>`, driver `entry_wrapper`, `RT_ENTRY_WRAPPER`),
     undefined/keep symbols (`-u <sym>` / `--undefined <sym>`), non-discardable sections
     (`.init*`, `.fini*`, `.ctors*`, `.dtors*`, `.note*`, `.jcr`, `.isr_vector*`, `.vectors*`),
     and sections matching linker script `KEEP(*(pattern))` directives.
   - **Tracer**: BFS worklist follows relocations from live sections to identify referenced
     local sections, global definitions, and `SHN_COMMON` symbols (`ls->is_referenced`).
   - **Discards**: Unmarked input sections are omitted from output section layout (`ZcOutSec`),
     cursor calculations, and symbol VMA assignment. Undefined symbol references originating
     exclusively within dead sections are ignored (relocations skipped).
   - **Reporting**: `--print-gc-sections` logs each removed non-empty alloc section
     (`removing unused section '%s' in file '%s'`).
   - **Compiler Emission (Sprint 213)**: Direct ELF object generation (`-c`) supports
     `-ffunction-sections` (emitting `.text.<fn_sym>`) and `-fdata-sections` (emitting
     `.data.<name>`, `.bss.<name>`, `.rodata.<name>`), routing relocation sections
     (`.rela.text.<fn_sym>`, `.rela.data.<name>`) with offsets normalized to the individual
     section. `ELF_MAX_SECTIONS` scaled to 4096 to support fine-grained modular sections.
6. **Layout**: `.text` starts at the target's default address listed above unless a linker script or static PIE selects a different layout. `-T script` alone does not imply baremetal (Sprint 1003): a hosted canonical SECTIONS script keeps the hosted runtime/stub; baremetal is detected from MEMORY regions or a non-hosted `ENTRY(...)`, or explicit `--baremetal`/freestanding/target flags.
   `.rodata` follows it, `.data` is page-aligned (RW segment), and `.bss` follows
   `.data` (page-aligned when `.data` is empty). Input sections are
   merged **by name family** (`.text*`/`.rodata*`/`.data*`/`.bss*` —
   gcc-style `.data.rel.ro`, `.rodata.str1.1` fold in; `.eh_frame` is
   dropped for a static exec). **BSS merge invariant (Sprint 169):** the
   output cursor must advance for `SHT_NOBITS` input sections as well as
   `SHT_PROGBITS` (address space without file content) — otherwise every
   object's `.bss` lands at the same output offset and their symbols
   silently alias. It was latent for a year (only `stdio.o` ever had
   `.bss` in a zero_rt link) until `heap.o` gained `g_leak_ignore[64]`
   and `g_leak_ignore` overwrote `g_atexit_fns[0]` (a malloc'd pointer
   that `exit()` then called). The output `.bss` keeps `size = 0`, with
   `memsz` as its virtual size. The ET_EXEC writer gives `.bss` its
   conceptual file offset after `.data` and sizes the writable `PT_LOAD`
   through the end of `.bss`, including alignment gaps. This keeps
   post-link tools such as `strip` from dropping BSS from the load segment.
7. **Apply relocations** (per `e_machine`; all inputs must agree):
   - **x86-64**: `R_X86_64_{64, PC32, PLT32, 32, 32S, RELATIVE}`;
     `PLT32` resolves as `PC32` (a fully static link has no PLT stubs).
     **Far rel32 detour thunks**: a `PC32`/`PLT32` whose final delta
     exceeds ±2 GB used to be silently truncated to `int32`. Now a thunk
     pool (14 B per slot, reserved at the end of `.text` during layout) is
     used: for an out-of-range **`call` (`e8`) or `jmp` (`e9`)** site the
     site is re-aimed at a pool slot holding the detour sequence
     `ff 25 00 00 00 00` + 8-byte absolute target (target = `S+A+4`, the
     instruction after the far call); near sites are patched directly as
     before. A far **rip-relative data reference** is a hard error
     (`rip-relative data reference`) — executing a thunk is not a value
     source. Unclaimed pool slots stay zero and are never executed. The
     `test/linker/far_thunk.c` driver pins both behaviors with synthetic
     objects (~3 GB away target in a 4 GB `.bss`).
   - **AArch64**: `R_AARCH64_{ABS64, ABS32, ADR_PREL_PG_HI21,
     ADD_ABS_LO12_NC, CALL26}`. The PC-relative/absolute-field relocations
     patch **instruction fields** in place (the emitter emits zeroed imm
     fields): `ADR_PREL_PG_HI21` inverts `ADRP` (`imm21 = page(S+A) -
     page(P)`, encoded `imm21[20:2]` in bits [23:5], `imm21[1]` in bit 30,
     `imm21[0]` in bit 29 — a layout verified empirically against the
     cross toolchain, not the naive `<<5` form), `ADD_ABS_LO12_NC` writes
     imm12 to bits [21:10], `CALL26` writes `imm26 = (S+A-P)>>2` to bits
     [25:0] (branch-aligned, ±128 MB).
   - **RISC-V (RV64 & RV32)**: `R_RISCV_64` (2), `R_RISCV_32` (1), `R_RISCV_{ADD,SUB}{32,64}` (35/36/39/40), `R_RISCV_BRANCH` (16), `R_RISCV_JAL` (17, J-type `imm20 = (S+A-P)>>1`), `R_RISCV_RVC_BRANCH` (44, compressed `c.beqz`/`c.bnez`), `R_RISCV_RVC_JUMP` (45, compressed `c.j`),
     `R_RISCV_CALL` / `R_RISCV_CALL_PLT` (18/19, 8-byte macro pair auipc+jalr),
     `R_RISCV_GOT_HI20` (20, static relaxation of `auipc` + `lw`/`ld` to `auipc` + `addi`),
     `R_RISCV_PCREL_HI20` (23, `(Δ + 0x800) >> 12` into bits [31:12]),
     `R_RISCV_PCREL_LO12_I` (24, `(Δ + A) & 0xFFF` into bits [31:20]),
     `R_RISCV_PCREL_LO12_S` (25, `(Δ + A) & 0xFFF` into bits [31:25] and [11:7]),
     `__global_pointer$` synthesis (`.data + 0x800`), and no-op handling for `R_RISCV_{NONE, ALIGN, RELAX}`.
     *PCREL Pairing Invariant*: `LO12` references a local marker symbol placed at the companion `HI20`
     `auipc`. The linker collects all `HI20` delta values in a first pass, then looks up the delta
     keyed by marker symbol address to patch `LO12`.
   - **AArch32 (`EM_ARM` = 40, text base `0x8000`, `linker_reloc.h`)**: `R_ARM_NONE` (0), `R_ARM_V4BX` (40),
     `R_ARM_ABS32` (2), `R_ARM_REL32` (3),
     `R_ARM_PC24` (1) / `R_ARM_CALL` (28) / `R_ARM_JUMP24` (29) (`(S+A-(P+8))>>2`, ±32 MB),
     `R_ARM_MOVW_ABS_NC` (43) / `R_ARM_MOVT_ABS` (44) (ARM `movw`/`movt`),
     `R_ARM_THM_MOVW_ABS_NC` (47) / `R_ARM_THM_MOVT_ABS` (48) (Thumb-2 `movw`/`movt`),
     and `R_ARM_THM_CALL` (10) / `R_ARM_THM_JUMP24` (30) (Thumb-2 `bl`/`b.w`).
     The 16-byte `_start` stub supports ARM/Thumb interworking (`blx` when `main_vma & 1`, else `bl`).

   Unknown types are a hard error. Section symbols resolve to the final
   section VMA (+ value); UND symbols must be resolved or the link fails
   with `undefined symbol`.
8. **Emit ET_EXEC**: ELF header (all `Half`/`Word`/`DWORD` field sizes; RISC-V sets `EF_RISCV_FLOAT_ABI_DOUBLE` (4)),
   two `PT_LOAD`s with `p_offset ≡ p_vaddr (mod 0x1000)`, section headers,
   and the string tables placed **after** the shdr table (a leading NUL in
   both `.strtab` and `.shstrtab` is mandatory). Output is `chmod 0755`.

## Entry point

If an input defines `_start` (a CRT object), it is the entry. Otherwise
the linker **generates a `_start` stub** at the front of `.text`
(per ISA):

- **x86-64** (16 B):
  ```
  xor %rbp,%rbp ; call main ; mov %eax,%edi ; mov $60,%eax ; syscall
  ```
  with the `call` displacement patched once the target's final VMA is known.
- **AArch64** (12 B + `nop` pad): x0 holds the return value across `bl`:
  ```
  mov x8, #94   ; exit_group
  bl  <target>
  svc #0
  ```
  `bl` (not `b`) is essential: it sets LR so the target's `ret` falls
  through to the `svc`.
- **RISC-V64** (20 B stub):
  ```
  auipc t1, %pcrel_hi(target)
  addi  t1, t1, %pcrel_lo(target)
  jalr  ra, t1, 0
  li    a7, 93    ; __NR_exit
  ecall
  ```
  `jalr ra, t1, 0` sets RA so `main`'s `ret` falls through to the `ecall` exit syscall sequence.

This is why a zeroc object whose `main` ends in `ret` can be an entry
point: the stub supplies the return address. (ZeroCC programs use the
no-argument `main`.) **Target routing:** the call goes to `main`, *except*
when the linked set defines zero_rt's `zeroc_main_wrapper` (its archive
member is force-extracted) — then the stub calls the wrapper, which runs
`main` and then `exit()`, so the atexit list fires on a plain `return`.
A driver-requested wrapper overrides the auto-detection: `zero_cc_link_exec[_pie]`
takes an `entry_wrapper` parameter (Sprint 169) that both steers the
force-extraction probe and wins as the stub target when present in the
image (falling back to the normal auto-detect when absent) — e.g.
`-fsanitize=leak` requests zero_rt's `zeroc_leak_main_wrapper`, the
`zeroc_main_wrapper` variant that enables the freestanding atexit leak
report first. See [Zero_RT](./zero-rt.md) and
[sanitizer-roadmap](./sanitizer-roadmap.md) §4h. **Arguments (Sprint
978):** the stub loads `argc` from the initial stack and passes the
initial stack pointer as argument two on every ISA; the wrapper derives
`argv = stack + 1`, `envp = argv + argc + 1`, sets `environ`, and calls
`main(argc, argv, envp)`. Stub reservations grew accordingly (x86-64 32,
AArch64/AArch32 24, RISC-V 28 bytes).

## Static PIE on x86-64

`zero_cc_link_exec_pie` (CLI: `--zerocc-link-pie`) emits a **static
PIE** — an `ET_DYN` image with no `.dynamic` section that the kernel
may place at an arbitrary base (ASLR), instead of the fixed-base
`ET_EXEC`. x86-64 only, and the inputs must **not** define their own
`_start` (the linker's self-relocating stub is the relocation engine).

Mechanism, all in `src/zero_cc/linker/linker.c`:

1. **Layout from base 0**: sections are laid out starting at VMA 0
   (`.text` first, 16-aligned); a **`.rela.dyn` region** (8-aligned,
   24 B per slot) is reserved immediately after the RX content — one
   slot per `R_X86_64_64`, plus one per `PC32`/`PLT32` as a bound (a
   far rel32 thunk's 8-byte absolute target is itself a RELATIVE
   target). A single layout cursor places it after the final aligned RX
   extents and before the RW sections, even if there is no `.data`. Before
   emission, the linker checks that section extents remain frozen and that
   the relocation table fits its reservation.
2. **Relocation translation**: every `R_X86_64_64` becomes an
   `R_X86_64_RELATIVE` entry `{r_offset = site, r_addend = S+A}` — the
   site keeps its zero placeholder and the value is only known once the
   kernel has chosen the load base. `R_X86_64_{32, 32S}` are a hard
   error (32-bit absolutes cannot be expressed in a PIE image); the
   rel32/thunk logic is unchanged (near direct, far detour thunk).
3. **Emit**: `e_type = ET_DYN`, `e_entry = 0` (the stub), the first
   `PT_LOAD` is emitted **`PF_R|PF_W|PF_X`** (the kernel maps it
   `rwxp`), and a `SHT_RELA` `.rela.dyn` section header + content are
   added inside the RX segment.
4. **Self-relocating `_start` stub** (95 B, x86-64; assembled and
   verified, then embedded as a byte array with four patched fields —
   RX length, `.rela.dyn` rip-relative disp32, entry count, target
   call rel32):
   ```
   lea rdi,[rip-7]         ; rdi = image base
   mov r9, RX_LEN          ; mprotect length (link-time immediate)
   jmp reprotect              ; emitted instead of loading the table when N = 0
   lea rsi,[.rela.dyn]
   mov ecx, N
   loop: mov rax,[rsi]; mov rbx,[rsi+16];
         lea r8,[rdi+rbx]; mov [rdi+rax],r8   ; site = base + addend
         add rsi,24; loop
   mprotect(base, RX_LEN, RX)   ; drop W, keep X (page stays executable)
   mov rdi,[rsp]; mov rsi,[rsp+8]  ; argc/argv (kernel-provided)
   xor rbp,rbp
   call <target>           ; main or zeroc_main_wrapper
   mov edi,eax; mov eax,60; syscall
   ```
   The RWX first segment is the key: the stub **executes from the very
   pages it rewrites**, so they must be writable *and* executable while
   the loop runs (a plain RX segment faults on the write; an RW
   re-protection faults on the next instruction fetch — Linux W^X).
   The absolute write (`site = base + addend`, not `site += addend`)
   is required because the placeholder sites are zero, not the addend.

The `test/linker/pie_test.c` driver compiles a two-TU program (static
global, static string, function pointer into the other TU) with
`zerocc -c`, links it both ways, and requires: the EXEC build prints
the reference output, the PIE build is a real `ET_DYN` carrying a
non-empty `SHT_RELA` `.rela.dyn`, and prints byte-identical output —
which only happens if every absolute reference (including the function
pointer the call goes through) was fixed up at load time.
`make test-linker` also verifies two no-runtime PIE builds, one with
zero relocations and one with an initialized data pointer. Both must
restore the normal startup path and reach `main`.

## What the differential gate covers

`make test-linker` runs the [linker battery](../../tools/verify/linker_tests.py)
using fixtures in [`test/linker/`](../../test/linker/). It passed 57/57 on
Sprint 614's base. The main regression suite also runs two self-contained
driver tests built and run by the normal test suite (`test/linker/far_thunk.c`
for the far-rel32 thunk pool, `test/linker/pie_test.c` for the static-PIE
link). The Make target builds `build/lib/zero_rt.a` before running because
the stack-protector cases need the runtime's `__stack_chk_fail`. The battery covers:

- **Native x86-64:** cross-TU calls and data, archive extraction, static
  runtime behavior and errors such as duplicate or undefined symbols.
  Differential cases compare with a system `gcc -no-pie` link.
- **Cross-target:** call, data and archive cases for AArch64, RV64 and
  RV32 run under target QEMU and compare with static-musl references.
  Missing QEMU and static-musl reference wrappers are reported by name as
  `SKIP`, not `ok`. Use `make test-linker LINKER_TEST_FLAGS=--strict` when
  those cases are mandatory. Missing host `gcc`, `readelf`, or `strip`
  fails the preflight in either mode.
- **Other linker paths:** native archiver, section garbage collection,
  Fat-LTO objects and archives, stack protector and leak reporting.

## Latent emitter bug found by T2 (fixed)

The first no-`.text` object (a globals-only TU, e.g. `int target = 7;`)
exposed a real bug in the object **emitter**: `src/main.c` hardcoded
section indices (`.text`=1, `.rodata`=2, `.data`=2-or-3), which drift when
an earlier section is absent — the symbol `shndx` then pointed at
`.strtab` and **both** zerocc's own linker and the system linker
misresolved the global (segfault; ld bound it `ABS`). Fixed by
`elf_writer_section_index(ctx, name)` (1-based index of an already-added
section, 0 if absent) replacing every hardcoded position. Invariant:
**call sites that add symbols or relocations must resolve the section
index by name after the sections are added — never assume a position.**
This invariant is also relied on by `__attribute__((section("name")))` on
global objects (Sprint 107) and functions (Sprint 108) in `compile_object_single`
([`src/main.c`](../../src/main.c)), which emit dedicated `PROGBITS`/`NOBITS`/`EXECINSTR`
sections and bind each symbol's `shndx` via `elf_writer_section_index`.

## Self-Hosting Linker Capability (Sprint 184 Stage 4)

In Sprint 184 Stage 4, ZeroCC's own linker (`src/zero_cc/linker/linker.c`) was expanded from linking small freestanding `zero_rt` programs to linking the full 77-object compiler suite + static musl libc (`build/musl/lib/libc.a`) + libgcc into a standalone static compiler executable:

1. **Capacity & Performance Scale**:
   - `ZC_MAX_INPUTS` raised to 2048, `ZC_MAX_SYMS` raised to 65536.
   - Replaced linear symbol lookup with an open-addressing FNV-1a hash table (`sym_hash` + quadratic probing), turning $O(N^2)$ archive extraction over 65k symbols into near-instant link times (~0.5s for the entire compiler).
   - Driver CLI `ZERO_CC_MAX_INPUTS` raised from 32 to 512 with buffer expansion in `src/main.c`.
2. **Weak Symbol Resolution & Override**:
   - Undefined weak symbols (`sym->bind == ZC_STB_WEAK` with `sym->shndx == 0`) resolve to address 0 (`S = 0`) instead of halting with an undefined symbol error (required for libc runtime hooks like `_DYNAMIC`).
   - Strong definitions in archive members properly override existing weak definitions across all translation units (resolves musl's `malloc.lo` overriding `lite_malloc.lo`'s weak `__libc_malloc_impl`).
3. **Relocation & Relaxation Support**:
   - Added support for `R_X86_64_GOTPCREL` (9), `R_X86_64_GOTPCRELX` (41), and `R_X86_64_REX_GOTPCRELX` (42).
   - Implemented static instruction relaxation: detects `mov foo@GOTPCREL(%rip), %reg` (`0x8b`), converts it in-place to `lea foo(%rip), %reg` (`0x8d`), and resolves the displacement as standard PC32 relative to the symbol VMA.
4. **Boundary Special Symbols**:
   - Built-in synthesis in `layout_sections` for standard linker markers if referenced: `_end`, `__bss_start`, `_edata`, `__TMC_END__`, `_GLOBAL_OFFSET_TABLE_`, and `__dso_handle`.
5. **ELF Header Mapping & auxv AT_PHDR**:
   - Sized the first `PT_LOAD` segment starting from file offset 0 (`p_offset = 0`, `p_vaddr = 0x400000`, `p_filesz = rx_filesz + 0x1000`) instead of `0x1000`.
   - Ensures the Linux kernel's ELF loader maps ELF and Program Headers into memory and populates `aux[AT_PHDR] = 0x400040`, allowing musl's `__init_tls` to initialize thread-local storage without faulting.
6. **Section Alignment Preservation**:
   - Each output section tracks `max_align` across all contributing input sections.
   - Output section VMAs (`.text`, `.rodata`, `.data`, `.bss`) and section headers (`sh_addralign`) honor `max_align` (up to 16/32/64 bytes), preventing SSE `#GP` faults on 16-byte aligned vector instructions like `movdqa` in libc's `qsort_r`.
7. **Embedded Symbol Multi-Pass Convergence**:
   - `tools/toolchain/build_stage1.py` and `tools/verify/self_host_cycle.py` iteratively regenerate `embedded_syms.c` via `tools/toolchain/embed_symtab.py` and relink until fixpoint convergence ($N \le 3$).
8. **Bootstrap Fixed-Point Convergence**:
   - Stage 1 and Stage 2 built and linked with ZeroCC's own linker achieve 100% bit-for-bit identity across all 77 object files and the final standalone static binary (`53,553,224 bytes`, verified via `make test-self-host-ownlink`).
9. **Fat-LTO Object/Archive Integration (`-flto`, Sprint 195)**:
   - `-flto -c` emits a normal standalone ELF object plus a non-allocatable `.zc.lto` (`SHT_PROGBITS`, `flags = 0`) section carrying preprocessed source text.
   - `compile_and_link` under `-flto` inspects `.o` and `.a` inputs via `zc_elf_obj_load` / `zc_ar_open`, feeding Fat-LTO members into `ZeroCCLTOContext`, registering `SHN_UNDEF` symbols from non-LTO objects/members as `ext_roots`, and auto-enabling `--gc-sections` when invoked with `--zerocc-link` (unless `--no-gc-sections` is explicitly passed).
   - `write_compiled_object` skips `lto_eliminated` functions, globals, symbols, and dead `.data` relocations; `linker.c` ignores non-`SHF_ALLOC` `.zc.lto` sections automatically.

10. **PE/COFF & Mach-O Static Archive Ingestion (Sprint 282)**:
    - Extended native PE32+ (`-mpe`) and Mach-O 64-bit (`-mmacho`) linking to support static archives (`.a`).
    - Uses `zc_ar_open` from `ar_reader.h` to unpack member objects and feed them into `zero_cc_pe_link_objects` and `zero_cc_macho_link_objects`.
11. **Cortex-M Microcontroller Toolchain & Hardware Vector Table Generation (Sprint 283)**:
    - Limit: the reset entry reaches `main` only when the `zero_rt` startup is
      linked (`--baremetal` or a board triple, not `-nostdlib`); see
      [target-model](./target-model.md).
      The code generator has no Cortex-M profile yet.
    - Automatic hardware exception vector table generation at offset 0 of `.text` (FLASH base) when linking in baremetal mode with `-mthumb`:
      - Word 0: Initial Stack Pointer value (`_estack`, `_stack_top`, or default `0x20008000`).
      - Word 1: `Reset_Handler` entry address with Thumb LSB bit set (`| 1`).
      - Words 2..6: Core system exception vectors (`NMI_Handler`, `HardFault_Handler`, `MemManage_Handler`, `BusFault_Handler`, `UsageFault_Handler`).
      - Words 7..10, 13: Reserved words (0).
      - Words 11..15: `SVC_Handler` (or `SVCall_Handler`), `DebugMon_Handler`, `PendSV_Handler`, `SysTick_Handler`.
      - Offset 64: Dedicated 4-byte `Default_Handler` infinite loop stub (`0xE7FE` `b .`, `0xBF00` `nop`).
    - Weak fallback symbol generation pointing to `Default_Handler` for unprovided ISRs.
    - Explicit `.isr_vector` / `.vectors` section prioritization at offset 0 of `.text`.
    - Automatic default microcontroller memory map without `-T` (FLASH at `0x08000000`, 256KB; RAM at `0x20000000`, 64KB).
    - `zero_rt_baremetal_thumb.a` runtime target built and linked automatically under `-mthumb`.

12. **Dead Section Stripping (--gc-sections) for PE/COFF & Mach-O (Sprint 287)**:
    - Extended `--gc-sections` and `--print-gc-sections` dead code/data elimination to native Windows PE32+ and macOS Mach-O 64-bit multi-object linking:
      - **PE/COFF (`pe_writer.c`)**: Roots seeded from entry points (`main`, `_main`, `WinMain`, `_start`) and dllexport symbols; worklist BFS traverses relocations and external symbol definitions across objects; unreferenced `.text`, `.rdata`, `.data`, `.bss` sections are completely excluded from the output binary.
      - **Mach-O (`macho_writer.c`)**: Roots seeded from `_main`/`main`/`_start` (or exported symbols for dylibs); worklist BFS traverses symbol-index and section-ordinal relocations across objects; dead sections are stripped from `__text`, `__cstring`, `__data`, `__bss` and suppressed from pulling unused external symbols into `__stubs`.

13. **ARM synthesized GOT reservation (Sprint 920)**:
    - The GOT for `R_ARM_GOT_BREL` is reserved at the end of
      `.data` in `layout_sections` before VMA/LMA allocation, shared by the
      script and non-script paths, with the section content zero-extended
      to cover it. Reserving by cursor bump alone segfaulted `emit_exec`
      (`memcpy` from NULL) when no input contributed `.data`, over-read the
      heap when one did, and on the script path placed `_sbss` before
      `_edata` because region accounting ran before the reservation.

    - Sprint 1463 sizes the reservation from live `R_ARM_GOT_BREL`
      demand (one slot per relocation, an upper bound on distinct
      targets): the fixed 256-entry table silently wrote offset 0 for
      targets past the cap, and the unconditional 1 KiB reserve broke
      tight-RAM links with no GOT use. Regression:
      `arm32_got_demand_{300,0}` in `tools/verify/linker_tests.py`
      (synthesized ARM object, no cross tools needed).

14. **External SHN_COMMON allocation (Sprint 928)**:
    - Commons from external `-fcommon` objects merge by max size and max
      alignment (`st_value`), are exempt from the relocation undefined
      check, and are allocated zero-filled at the end of `.data` in
      `layout_sections` before VMA/LMA allocation (same shape as the
      Sprint 920 GOT reservation). Allocating them during symbol
      finalization, after `.bss` had its VMA, would leave `_sbss` below
      `_edata` with commons overlapping `.bss`; before this sprint the
      undefined check rejected them outright. Regression:
      `common_gccobj` in `tools/verify/linker_tests.py`.

15. **`.bss` memsz covers alignment gaps (Sprint 934)**:
    - `place_input_section` takes NOBITS `memsz` from the cursor, so
      the alignment gap before an aligned foreign `.bss` is counted in
      `sh_size`, LOAD `p_memsz`, `_ebss`, and script region advance,
      matching symbol offsets. Adding only the input size placed a
      page-aligned `big_bss` past `p_memsz` (segfault on first touch)
      when a small `.bss` preceded it. Content sections zero-extend
      through their alignment gap so gap bytes in the file are zeros,
      not uninitialized heap. Regression: `bss_gap_gccobj`.

16. **Unknown script region is an error (Sprint 935)**:
    - A script section assigned (`> REGION` or `AT> REGION`) to a region
      the MEMORY block does not define previously fell through VMA/LMA
      allocation with `vma` unset, placing symbols at offset-from-0 with
      no diagnostic. `layout_sections` now rejects it by name.
      Regression: `test_unknown_region_diagnostic` in
      `tools/verify/baremetal_test.py`.

17. **Explicit section VMA honored (Sprint 936)**:
    - The script parser never set `has_explicit_vma`, so
      `.text 0x08001000 :` silently placed at the region origin. The
      parser now reads the address expression before the colon, and
      layout advances the region cursor past the explicit extent
      (GNU ld semantics) so the next region section cannot overlap it
      and capacity checks see it. Regression: `test_explicit_vma`.

18. **NOLOAD canonical section accounting (Sprint 937)**:
    - `.data (NOLOAD)` flipped the output section to nobits with
      `memsz` still 0, so size/`_edata`/region advance vanished and
      `.bss` was placed over the reserved commons/GOT extent. The
      flip now takes `memsz` from the layout cursor, and end boundary
      symbols use `memsz` for any nobits section. Regression:
      `test_noload_canonical_data` (thumb, GOT reserve included).

19. **Layout-freeze invariant (Sprint 938)**:
    - All cursor/memsz growth (input placement, init arrays, thunks,
      commons, ARM GOT) runs before VMA/LMA assignment. That phase
      boundary is now mechanical: `outsec_derive_and_freeze` derives
      `size`/`memsz` once from the cursor and sets `layout_frozen`;
      `outsec_add`, `outsec_zero_extend`, and
      `outsec_nobits_extend` refuse growth on a frozen section.
      Direct cursor writes were funneled through those helpers, so a
      future reservation added in the wrong phase fails loudly
      instead of recreating the 920/928/934 shape. No public path
      triggers the guard today; baremetal/linker gates cover the
      unchanged layout paths.

20. **Static PIE placement derived from final ELF layout (Sprint 940)**:
    - Normal x86-64 static PIE (`ET_DYN`) output placement is derived
      from the final ELF layout rather than a separately maintained
      reservation, and frozen section/reservation bounds are checked
      before output — the same derive-once rule as item 19 applied to
      the PIE reservation. Strict own-linker gate 90/90.

20. **OVERLAY diagnosed, no parser hang (Sprint 948)**:
    - `OVERLAY` inside `SECTIONS` was misparsed as a section named
      OVERLAY; its nested braces left a stray `}` that the top-level
      unknown-token skip never advanced past, hanging the link.
      OVERLAY now fails with an unsupported-construct diagnostic, an
      unmatched top-level `}` is an error, and the top-level skip
      must always make progress. Regression:
      `test_overlay_diagnostic_no_hang` (timeout-guarded).

21. **Unsupported script constructs diagnosed (Sprint 950)**:
    - The script parser's skip-unknown design silently ignored
      `PHDRS`, `SORT_BY_NAME`/`SORT`, non-canonical input wildcards,
      `ASSERT`, `INPUT`/`GROUP`, `CREATE_OBJECT_SYMBOLS`,
      `OUTPUT_FORMAT`/`TARGET`/`SEARCH_DIR`/`VERSION` and friends,
      `LONG`/`QUAD`/`BYTE` data commands, `FILL`/`=fill`, `:phdr`
      assignment, non-`(NOLOAD)` section attributes, location-counter
      moves, and top-level symbol assignments. All now fail with an
      unsupported-construct diagnostic naming the construct; unknown
      section-body statements diagnose by token (covers file-specific
      patterns like `main.o(.text)`). Accepted as honored-by-canonical
      -placement: `*(.text*)`-style canonical patterns, `COMMON`,
      init/fini-array patterns, and `/DISCARD/` of note/eh_frame
      sections. Pattern/KEEP parsing also stops at the closing paren
      instead of swallowing a following same-line statement.
      Same-line end symbols after a pattern (`*(.data*) _edata = .;`)
      are now parsed, and end boundary symbols use `memsz` for any
      nobits section, not only `.bss`. Regression:
      `test_unsupported_script_constructs`.

22. **Alignment above page size (Sprint 1442)**:
    - The empty-`.data` branch in `zc_exec_place_sections` overwrote
      `.bss` `max_align` with page alignment, so an 8192-aligned
      `.bss` landed at `0x401000` (EXEC) / `0x1000` (PIE) despite
      `sh_addralign` 8192. It is now a floor, not an overwrite.
      Commons allocation likewise capped alignment above 4096 to 8;
      `_Alignas(8192)` `SHN_COMMON` now keeps its alignment.
      Segment `p_align` covers the largest section alignment in the
      segment (with `p_offset` congruent modulo `p_align`), because
      a PIE load bias is only guaranteed to `p_align`. Alignment
      that is not a power of two up to 16 MiB (the gap materializes
      in the output file) is a link error naming the section or
      common symbol, never a silent cap. Regression:
      `bss_align8192`, `bss_align8192_pie`, `common_align8192` in
      `tools/verify/linker_tests.py`.

23. **NOLOAD routing, section-type routing, startup arrays (Sprint 1443)**:
    - Script `(NOLOAD)` no longer routes inputs into `.bss`: it flips
      the canonical output section (`.text`/`.rodata`/`.data`/`.bss`)
      to `SHT_NOBITS` with the full reserved extent as `memsz`, in
      region and hosted layouts, and emit is memsz-aware (segment
      filesz/memsz, presence, file offsets). Before, `.text (NOLOAD)`
      segfaulted the linker and `.rodata (NOLOAD)` silently folded
      into `.bss`. `(NOLOAD)`/`ALIGN` on a non-canonical section that
      does not route to `.bss` is diagnosed. Script `ALIGN` is
      honored in hosted layout too.
    - NOBITS input into a content section zero-fills its file extent
      (was order-dependent heap garbage); nonzero PROGBITS input into
      `.bss` flips the output to PROGBITS and keeps its initializer
      (was silently dropped), as GNU ld does. Unsupported alloc
      section types and relocations into plain NOBITS sections fail
      loudly naming the section.
    - Foreign `.preinit_array`, priority `.init_array.NNNNN` /
      `.fini_array.NNNNN`, and `.fini_array` sections are placed at
      the end of `.data` in GNU order (prioritized ascending, then
      unprioritized) with `__preinit_array_start/end`,
      `__init_array_start/end`, and `__fini_array_start/end` bounds;
      zero_rt runs preinit, then init, and fini in reverse after
      atexit handlers. They are GC roots. A startup name/type
      mismatch is a link error, never a silent drop. Partial linking
      (`-r`) still rejects priority/fini/preinit arrays loudly.
      Regression: `startup_arrays`, `startup_arrays_gc`,
      `section_routing`, `hosted_rodata_noload`, `startup_mismatch`
      in `tools/verify/linker_tests.py`;
      `test_noload_canonical_sections` in
      `tools/verify/baremetal_test.py`.

## Known limitations (documented, not bugs)

- The own ELF linker emits static executables, including the x86-64
  static PIE path. It does not produce ELF shared libraries or provide
  a dynamic PLT or runtime symbol interposition.
- Support is limited to the implemented relocations and linker-script
  grammar. Unsupported relocations are rejected rather than ignored.

(The earlier cross-TU `int *p = &x;` limitation is closed in the same
sprint: the emitter now produces the correct object shape — a `.rela..data`
`R_X86_64_64` against the UND symbol, via a kind-2 by-name data reloc —
and all three paths (own linker, system linker, JIT merge) resolve it.
See [multi-tu.md](./multi-tu.md); the `cross_ptr` / `cross_ptr_gccobj` battery cases
cover both object shapes.)

### Offline installed-package CI consumer

The `package-neon` job and release workflow use a pinned Python slim image as an unprivileged, network-disabled consumer. Its read-only inputs are the two checksummed release artifacts, the producer's static AArch64 QEMU, install and gate scripts, and the required C fixtures. No package installation happens inside the consumer. The gate rejects GCC, system assemblers and linkers, and cross-toolchain directories. It runs the installed compiler with an empty PATH and uses ZeroCC's own linker with the shipped musl sysroots.

Sprint 930: `installed_neon_gate.py --stage-fixtures DIR` stages the inputs from the same inventory that the runner uses. Missing fixtures fail before any compilation. The gate covers AArch64 NEON and formatted stdio, bundled musl math on both targets, native numeric helpers, wide atomics on both targets, and native bundled ASan. A direct run from the repository does not exercise the container's fixture staging.

## Hosted startup arrays

Unprioritized GNU `constructor` functions are represented in raw and GNU-text ELF objects as `.init_array` entries with function-address relocations. The static linker appends these arrays contiguously in input order in the writable segment, gives the startup code `__init_array_start` and `__init_array_end`, and treats the entries as roots under `--gc-sections`. Musl's startup and the no-CRT ZeroRT wrapper use those bounds. JIT calls the equivalent marked functions after relocation and before `main`. This slice is limited to parameterless void constructors. Foreign priority `.init_array.NNNNN`, `.preinit_array`, and `.fini_array` sections are placed and run in GNU order since Sprint 1443 (item 23 above); non-ELF startup remains outside it.
