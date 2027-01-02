# Darwin neighborhood plan

Darwin (macOS) is a **target neighborhood**, not a joint: a platform
surface with its own driver modes, object format, runtime boundary,
headers, and execution evidence, comparable to an ISA backend and to
the [Windows neighborhood](./windows.md). The decisions inside it
that are re-derived at several sites belong to joints in the
[joint-hardening plan](./joint_hardening_plan.md); this page owns the
platform sequencing and the evidence required before Darwin support
is described as more than experimental.

This page is the Sprint 1593 inventory: every claim below was probed
by execution through the in-process foreign loader
(`zerocc --run file.macho`, x86-64) or by structural inspection of
the emitted Mach-O at `dcf9e785` (Sprint 1591). Foreign-loader
execution is not native macOS execution; it is the strongest local
evidence available on a Linux host, and it already refutes several
structural claims. Active and parked claims live in
[`IN-FLIGHT.md`](../IN-FLIGHT.md).

## Direction

- **libSystem is the C runtime.** Darwin programs link
  `/usr/lib/libSystem.B.dylib` dynamically; there is no static libc
  and raw syscalls are not a supported boundary. Imports route
  through dyld stubs (`__stubs`/`__la_symbol_ptr`) and, for data,
  GOT slots (`__got`) with bind opcodes.
- **Executable first, then dylib, then object interop.** A console
  Mach-O that starts, runs, and exits correctly on native macOS is
  the first product. `MH_DYLIB` follows the same relocation/binding
  classification; `MH_OBJECT` interop with Apple's `ld64` is the
  cross-check that the object writer's symbol and relocation
  encoding is honest.
- **x86-64 and arm64 are both targets; evidence differs.** The
  writer emits both cputypes today. x86-64 code executes locally in
  the foreign loader (shared SysV ABI with Linux). arm64 evidence is
  structural only until a native macOS runner or an arm64 foreign
  loader exists, and arm64 macOS additionally requires code signing
  (ad-hoc at minimum) before dyld will run an executable at all.
- **Native execution is the evidence bar.** Structural Mach-O
  checks, `file` identification, and foreign-loader runs are useful
  and none of them is native macOS execution. Support language in
  the README and OKF changes only when native runs are observed.

## Current state (probed Sprint 1593)

### What works

- **Driver spellings:** `--macho`, `-mmacho`,
  `--target=x86_64-apple-darwin`, `--target=aarch64-apple-darwin`,
  `.dylib`/`.macho` output-name detection, `--fat` universal
  packaging (x86-64 + arm64 slices), `--ar` static archives, and
  multi-object / mixed `.c`+`.o` / archive linking into exe and
  dylib shapes. `make test-macho` (`tools/verify/macho_tests.py`)
  covers headers, segments, load commands, stubs, fat binaries,
  archives, and `--gc-sections` structurally, plus foreign-loader
  execution of import-only programs.
- **Import-only executables run** in the foreign loader: `puts`,
  `printf` (including `%f`), `malloc`/`free`, `getenv`, `sqrt`,
  `getpid`, `dlopen`, `_exit`, argv with `--` arguments, varargs,
  struct returns, nested functions, cleanup attributes, and
  `errno` through the virtual headers all pass. The entry point is
  `main` directly via `LC_MAIN`; there is no CRT startup object.
- **Data model:** LP64 on both architectures (`long` 8, `wchar_t`
  4), `long double` is 80-bit x87 on x86-64 (16-byte storage) as on
  Darwin.

### Confirmed silent-wrong (bugs first)

Each row was reproduced by execution or byte inspection; none of
these diagnosed at compile time. Rows 1, 3, and 4 were resolved by
Sprint 1595 (row 4 now diagnoses; thread-vars remain stage 5 work)
row 2 by Sprint 1594, rows 5 and 6 by Sprint 1596, and rows
7 and 8 by Sprint 1597; the
table stays as the inventory record.

| # | Shape | Observed | Root cause |
| --- | --- | --- | --- |
| 1 | Any global variable access in an executable (`int g=40; main{return g+2;}`), data, bss, rodata pointer, common, section attribute, alias, ifunc | SIGSEGV, `movabs $0,%rsi` in the image | The exe/dylib writer patches call relocs and `__data_` rel32 relocs only. The imm64 global-address relocs (`OP_MOV_GLOBAL` in non-PIC mode) and all data-pointer relocs (`int *p=&x;`, `int (*p)(void)=f;`, `const char *s="hi";`) are dropped, leaving zero placeholders. `MH_PIE` is set with no `LC_DYLD_INFO` rebase stream, so even patched absolute addresses would break under dyld slide. Multi-TU and multi-object links segfault the same way. |
| 2 | `--target=*-apple-darwin` predefined macros | `__linux__` and `__unix__` defined; `__APPLE__`/`__MACH__` not defined | No Darwin target identity in the driver: `is_macho` only selects the writer. Real code keying on `#ifdef __APPLE__` takes the Linux path silently. |
| 3 | Extern data (`fprintf(stdout,...)`, `atexit`, `setjmp`, `pthread_create`) | SIGSEGV | Import collection only scans call relocs, so extern data gets no GOT/`__nl_symbol_ptr` slot and no bind; the address reloc is dropped per row 1. `setjmp`/`pthread` additionally need Darwin-sized `jmp_buf`/`pthread_t` in the virtual headers. |
| 4 | `_Thread_local` | SIGSEGV | TLS globals fall into the data/bss layout with no `__thread_vars`/`__thread_data` sections and no `_tlv_bootstrap` descriptor; nothing diagnoses. |
| 5 | `main(argc, argv, envp)`; `main` reading `argc` with no `--` arguments | `envp` garbage/NULL; `argc` 0 | The foreign loader calls the entry as `(argc, argv)` only and passes `jit_argc` verbatim (0 when no arguments). dyld's `LC_MAIN` contract is `main(argc, argv, envp, apple)`. |
| 6 | `-S` with a Darwin target | The `.s` file starts with a binary Mach-O object header, then assembly text | The object writer and the text emitter both write the output path. The text form also lacks Darwin symbol mangling (`leaq g(%rip)` for `_g`) and section directives. |
| 7 | `MH_OBJECT` symbol table | `_g` value 0 while `__data` sits at section address `0x40`; static and hidden symbols exported `N_EXT`; weak definitions carry no `N_WEAK_DEF` | Symbol values omit the section address; binding/visibility (Joint 6) is not consumed by the object writer. |
| 8 | `MH_OBJECT` relocations | imm64 global reloc typed `X86_64_RELOC_SIGNED` length 4 at the immediate; data pointer initializers carry no relocations; string reloc section ordinal hardcoded | Relocation kind is chosen from `is_call` alone, ignoring the address-materialization class; data relocs are not emitted. `ld64` would mislink these objects. |
| 9 | Darwin driver flags | `-arch`, `-install_name`, `-current_version`, `-undefined`, `-dead_strip`, `-exported_symbol`, `-bundle`, `-dynamiclib`, `-no_pie`, `-rpath`, `-bind_at_load` are unknown-option errors; `-mmacosx-version-min=` and `-flat_namespace` warn-and-ignore; `-framework CoreFoundation` warns, then treats the framework name as an input file | No Darwin flag surface in the driver mode table (Joint 5). Warn-and-ignore is silent-wrong for version-min, which must reach `LC_BUILD_VERSION`. |

### Loud today (diagnosed, not silent)

- Constructors/destructors refuse in Mach-O mode (Sprint 1482):
  `error: constructor is not supported in macho mode`. The Darwin
  mechanism is `__DATA,__mod_init_func` / `__mod_term_func`
  sections (`S_MOD_INIT_FUNC_POINTERS` / `S_MOD_TERM_FUNC_POINTERS`)
  that dyld calls; neither the writer nor the foreign loader
  implements them, and priority ordering must match the ELF
  contract (ascending, destructors exact reverse).
- arm64 executables refuse in the foreign loader (x86-64 only).

### Missing dyld metadata

The writer emits `LC_SEGMENT_64` (`__PAGEZERO`/`__TEXT`/`__DATA`/
`__LINKEDIT`), `LC_LOAD_DYLINKER`, `LC_LOAD_DYLIB` (libSystem),
`LC_MAIN`, `LC_SYMTAB`, `LC_DYSYMTAB` with old-style indirect
symbols for lazy stubs, and since Sprint 1608 `LC_UUID`
(deterministic, content-derived) and `LC_BUILD_VERSION`
(platform macOS, minos from `-mmacosx-version-min`, default 11.0).
It does not emit:

- `LC_DYLD_INFO_ONLY` (rebase/bind/weak-bind/lazy-bind/export
  tries) — required for PIE data pointers and extern data binding
  on modern dyld; chained fixups (`LC_DYLD_CHAINED_FIXUPS`) are the
  arm64-era replacement and a separate decision.
- `LC_SOURCE_VERSION`, `LC_FUNCTION_STARTS`,
  `LC_DATA_IN_CODE`, `LC_CODE_SIGNATURE`, `LC_ENCRYPTION_INFO_64`,
  `LC_RPATH`, `LC_LOAD_WEAK_DYLIB`, `LC_REEXPORT_DYLIB`.
- `__const`/`__cfstring`/`__eh_frame`/`__unwind_info` sections;
  compact unwind and DWARF for Darwin frames; Objective-C sections
  (`__objc_*`) — ObjC is out of scope until named. (`__DATA_CONST`
  with `__got`/`__mod_init_func`/`__mod_term_func` landed Sprint
  1612; see Stage 4b.)
- Code signing: no ad-hoc signature, so arm64 executables cannot
  run natively even if every other row is fixed; x86-64 is more
  forgiving but Gatekeeper/quarantine still applies to downloads.

### Headers and runtime

- There is no `zero_rt/darwin/` OS layer and no Darwin header
  cohort in the Joint 4 coverage ledger; virtual headers are the
  Linux/musl-shaped set. Darwin-visible differences already known:
  `jmp_buf`/`sigjmp_buf` size, `pthread_t` as a pointer,
  `errno` as `(*__error())`, `stdin`/`stdout`/`stderr` as
  `__stdinp`/`__stdoutp`/`__stderrp` data imports, `environ` via
  `_NSGetEnviron`, `mach_absolute_time`, `os/log` and
  `dispatch` surfaces (out of scope until named).
- `zero_rt/dlfcn/dlfcn_darwin.h` exists for the hosted JIT story;
  it is not a target runtime.

## Internal joints

| Darwin surface | Owning joint | What the joint must supply |
| --- | --- | --- |
| Address materialization: defined vs extern vs weak, GOT vs RIP-relative vs stub | Joint 10 — PIC/address classification | One classification consumed by lowering, both emitters, and the Mach-O writer; Mach-O is always PIC, so the classification must not depend on ELF `-fPIC` spelling |
| Binding/visibility in `nlist` (`N_EXT`, `N_PEXT`, `N_WEAK_DEF`, `N_WEAK_REF`), common symbols | Joint 6 — binding/visibility in IR | The writer reads the IR decision, not declarations |
| Driver spellings and flag diagnostics (`-arch`, `-framework`, version-min, `-install_name`) | Joint 5 — driver mode table | Mode rows with explicit diagnostics; no warn-and-ignore for flags that change the image |
| Segment/section layout, load-command ordering, dyld-info derivation | Joint 8 analogue (own-linker layout) | A freeze/derive contract for Mach-O layout beside the writer, like the PE contract |
| Predefined macros and header cohort | Joint 4 — virtual headers | Darwin cohort in the coverage ledger, parity-or-exclusion per name |
| Raw vs text emitter agreement (`_symbol` mangling, section directives, `L` labels) | Joint 13 — emitter parity | Shared decision layer for Darwin asm spelling |
| Aggregate representation at the Darwin boundary | Joint 12 | The address-form contract, read not re-derived |
| Nested-function contexts under Darwin W^X | Joint 7 | Activation-bound evidence; no executable stack on arm64 |

## Sequencing

Each stage is gated by the evidence named in it. Sprints 1594–1597
are the claimed first pass; later stages need their own claims.

### Stage 1 — Target identity (Sprint 1594, landed)

Darwin predefined macros (`__APPLE__`, `__MACH__`, no `__linux__`),
an `is_darwin` target flag beside `is_windows`, `-arch
x86_64|arm64`, and `-mmacosx-version-min=` parsed and carried to
the writer. Gate: macro probes for both architectures in
`make test-macho`, driver tests for the spellings.

### Stage 2 — Relocations and binding (Sprint 1595, landed)

Mach-O routes through the Joint 10 classification unconditionally
(Mach-O has no non-PIC mode): defined symbols RIP-relative (x86-64)
or adrp/add (arm64), extern/weak data through `__got`, calls
through `__stubs`. The writer patches text and data relocations in
exe and dylib, emits `LC_DYLD_INFO_ONLY` rebase/bind streams, and
the foreign loader applies slide and binds GOT slots. TLS
diagnoses loudly until thread-vars land. Gate: the Sprint 1593
probe shapes (globals, bss, pointer initializers, extern data,
multi-TU, multi-object) execute in the foreign loader; structural
checks pin the dyld-info streams.

### Stage 3 — Startup and entry (Sprint 1596, landed)

`__mod_init_func`/`__mod_term_func` constructors/destructors with
ELF-matching priority order, foreign-loader entry called as
`main(argc, argv, envp, apple)` with a sane default `argc`/`argv`,
and `-S` producing Darwin assembly text only. Gate: ctor/dtor
priority, envp, and `-S` shapes in `make test-macho`.

### Stage 4 — Object interop (Sprint 1597, landed)

Object writer symbol values, binding/visibility/weak encoding, and
text/data relocation kinds (`X86_64_RELOC_GOT_LOAD`,
`ARM64_RELOC_PAGE21`/`PAGEOFF12`/`GOT_LOAD_*`, unsigned data
relocs) so `ld64` and the own multi-object link agree. Gate:
structural relocation/symbol checks plus own-link execution;
`ld64` cross-link when a Darwin toolchain is available.

### Stage 4b — Apple arm64 variadic ABI and `__DATA_CONST` (Sprint 1612, landed)

Apple arm64 does not use the AAPCS64 variadic register model: every
variadic argument travels in 8-byte stack slots after the named
stack arguments, `va_list` is a plain pointer cursor, and there is
no register save area. Sprint 1612 implements that model in caller
lowering (register streams exhaust at the variadic boundary),
callee prologue (named stack-slot count recorded for `va_start`),
and `va_arg` (stack-object spans, 16-byte alignment for
over-aligned types, indirect pointer for >16-byte aggregates);
named arguments keep ordinary AAPCS64 placement, and nested
variadic functions keep the internal chain ABI. Linux AArch64
keeps the 32-byte AAPCS64 `va_list` cursor. Evidence is asm layout
against the clang arm64-darwin reference shapes plus structural
checks in `make test-macho`; native arm64 execution remains
Stage 5. Known model gap, unchanged: Darwin arm64 `long double`
is `double` in Apple's ABI, while ZeroCC's AArch64 model is
binary128, so `long double` variadic shapes are internally
consistent but not Apple-layout.

The same sprint splits the linked image's pointer sections into
`__DATA_CONST` (`__got`, `__mod_init_func`, `__mod_term_func`,
`SG_READ_ONLY`, so dyld drops write permission after fixups) ahead
of `__DATA` (`__la_symbol_ptr`, `__data`, `__bss`), with
bind/rebase streams addressing each segment by its own index.
Object files keep `__mod_init_func` in `__DATA`, matching clang
objects; `__DATA_CONST` placement is the linker's. The x86-64
twin image executes in the foreign loader (ctor/dtor, GOT bind,
variadic call), proving the split on a runnable image.

### Stage 5 — Native evidence (workflow landed Sprint 1608)

A ZeroCC-built console executable runs on native macOS in CI
(hosted macOS runner), x86-64 first, arm64 once ad-hoc code signing
exists. Sprint 1608 landed the workflow: Linux CI builds the
`test/abi_interop/darwin_native/` fixtures (globals/rebase, extern data,
printf %f, malloc, ctor/dtor priority, argc/argv/envp,
multi-object link, dlopen'd dylib) and the `darwin-native` job
executes them on `macos-15-intel`, mirroring the Sprint 917 Win64
split. `LC_UUID` and `LC_BUILD_VERSION` landed with it;
function-starts/unwind metadata remains later work. The native
result is evidence only once a CI run is observed green; until
then every Darwin claim stays structural or foreign-loader, and
is reported as such.

### Later, each on its own pick

- Thread-vars TLS (`__thread_vars`, `_tlv_bootstrap`).
- Ad-hoc code signing (`LC_CODE_SIGNATURE`, CodeDirectory) and
  chained fixups for arm64.
- Darwin header cohort (Joint 4) and `zero_rt/darwin/` OS layer.
- Frameworks, `-install_name`/rpath semantics, weak/re-export
  dylibs, exported-symbol lists, `-dead_strip` parity.
- Compact unwind (`__unwind_info`) and DWARF on Darwin.
- Host portability: running `zerocc` itself on macOS is a separate
  decision, not implied by target support.

## Non-goals

- No iOS/tvOS/watchOS target in this plan; macOS only, like the
  current writer. No Objective-C, Swift, or kernel-extension
  surface.
- No 32-bit Mach-O (i386/armv7); 64-bit only.
- No silent fallback: an unsupported Darwin mode, flag, or import
  shape diagnoses (Joint 5) instead of producing a plausible binary.
- No support-language upgrade on structural evidence.

## References

- [Windows neighborhood plan](./windows.md) — the shape this page
  follows.
- [Joint-hardening plan](./joint_hardening_plan.md) — Joints 4, 5,
  6, 7, 8, 10, 12, 13 as mapped above.
- [zero-rt plan](./zero-rt-plan.md) — runtime layering; no Darwin
  OS layer today.
- OKF: [host runtime and portability](./okf/host-runtime-and-portability.md),
  [own linker](./okf/own-linker.md),
  [build and verification](./okf/build-and-verification.md).
