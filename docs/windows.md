# Windows neighborhood plan

Windows is a **target neighborhood**, not a joint: a platform surface with
its own driver modes, object format, runtime boundary, headers, and
execution evidence, comparable to an ISA backend. The decisions inside it
that are re-derived at several sites belong to joints in the
[joint-hardening plan](./joint_hardening_plan.md); this page owns the
platform sequencing and the evidence required before Windows support is
described as more than experimental.

This is a plan, not a queue. Each implementation slice needs its own claim
and maintainer pick. Active and parked claims live in
[`IN-FLIGHT.md`](../IN-FLIGHT.md).

## Direction

- **MinGW-w64 first.** The GCC-compatible Windows toolchain is the oracle
  and interop partner: `x86_64-w64-mingw32` naming, GNU attributes and
  inline assembly, COFF objects that GNU `ld` can inspect and cross-link,
  and `ms_abi` differential tests against GCC. MSVC compatibility is a
  later layer, not the first target; choosing MinGW first does not block
  it, but no MSVC-specific surface is promised by this plan.
- **UCRT is the C runtime direction.** New work targets the Universal CRT
  rather than treating legacy `msvcrt.dll` as the destination. That is a
  direction: Sprint 1586 moved ordinary C library imports to
  `ucrtbase.dll` with `__stdio_common_*` stdio wrappers (see Current
  state); startup objects, import libraries, CRT initialization and
  the exact DLL set remain explicit work below, gated by execution,
  not a rename.
- **Executable first.** A console `.exe` that starts, runs, and exits
  correctly on native Windows is the first product. GUI subsystem support
  already exists structurally and follows the same evidence bar. DLLs are
  sequenced after the import/export classification work described below;
  the structural DLL writer that exists today does not make DLL support
  a supported product.
- **Native execution is the evidence bar.** Structural PE checks, GNU
  binutils cross-checks, Linux `ms_abi` interop, and the in-process
  foreign loader are all useful and none of them is native Windows
  execution. Support language in the README and OKF changes only when
  native runs are observed in CI.

## Lessons from Go and Rust

Guidance that informs this plan. It adds no queued work.

- **Settle the CRT early.** Stay with UCRT and build nothing new against
  `msvcrt.dll`. Rust's [`windows-gnu`](https://doc.rust-lang.org/rustc/platform-support/windows-gnu.html)
  still defaults to MSVCRT; its UCRT option arrived as a separate
  [`windows-gnullvm`](https://doc.rust-lang.org/rustc/platform-support/windows-gnullvm.html)
  target.
- **Reuse MinGW-w64's runtime contract.** Rust links MinGW
  [`crt2.o`/`dllcrt2.o`](https://doc.rust-lang.org/stable/nightly-rustc/src/rustc_target/spec/crt_objects.rs.html)
  and import libraries. For ZeroCC that would supply the entry stub and
  `argc`/`argv` setup (use a UCRT build). Stack probing is still the
  compiler's job: a frame of a page or more must call a helper such as
  [`__chkstk`](https://learn.microsoft.com/en-us/cpp/build/prolog-and-epilog)
  (`___chkstk_ms` in libgcc).
- **LLP64 is the first correctness bar:** `long` 4 bytes, `wchar_t` 2, and
  `_WIN32` defined. Landed Sprint 1583: the PE/MinGW target (not `-mabi=ms`
  on Linux, which keeps LP64) has 4-byte `long`, 2-byte unsigned `wchar_t`
  with UTF-16 wide literals, `_WIN32`/`_WIN64`/`__MINGW32__`/`__MINGW64__`
  predefined, and no `__linux__`/`__LP64__`.
- **Entry `argc`/`argv` landed Sprint 1585:** both PE link paths parse
  `GetCommandLineA` in the entry stub (Windows quoting, page-probed argv
  array) and pass `argc`/`argv` to `main`; `--run-pe` builds the command
  line from its `--` arguments. Stack probing for large frames is inline
  in the prologue (no `__chkstk` helper call).
- **Run on real Windows from the start,** even for hello world. Structural
  checks do not show that a program starts.
- **Aim for complete SEH unwind data,** on by default. Go has emitted it on
  `windows/amd64` [since 1.21](https://go.dev/doc/go1.21). C interop needs
  foreign debuggers and unwinders to walk ZeroCC frames.

## Current state

Verified against the tree at Sprint 1324 claim time; recheck before
relying on any line.

- **PE/COFF writer exists** (`src/zero_cc/linker/pe_writer.{h,c}`,
  Sprints 246/249): PE32+ console and GUI executables, COFF `.obj`
  output, multi-object linking with COFF relocations, `.idata` import
  routing with IAT thunks, and a structural `.dll` writer with an
  `.edata` export table. Driver spellings include `--pe`, `-mpe`,
  `--target=x86_64-w64-mingw32`, `-mwindows`/`-mconsole`, and output-name
  detection for `.exe`/`.dll`/`.obj`.
- **Imports route to UCRT (Sprint 1586).** One classifier shared by both
  PE link paths routes C library symbols to `ucrtbase.dll`, with
  `KERNEL32.dll`/`USER32.dll` name tables. The virtual `<stdio.h>`
  wraps `printf`/`scanf` and `stdin`/`stdout`/`stderr` over
  `__stdio_common_*` and `__acrt_iob_func` under `_WIN32`, since
  ucrtbase exports none of those names; a user-declared `printf`
  without the header still imports the plain name. There is still no
  MinGW startup-object (`crt2.o`/`dllcrt2.o`) story, no CRT
  initialization in the entry stub, and no import-library
  (`.a`/`.lib`) consumption story for Windows system libraries.
  Native Windows execution remains the evidence bar; local evidence
  is structural import checks plus the foreign loader.
- **Microsoft x64 ABI exists** (`ABI_WIN64`/`ms_abi`, Sprint 253):
  positional `rcx`/`rdx`/`r8`/`r9` and `xmm0`–`xmm3` slots, 32-byte shadow
  space, no red zone, by-value record rules. Sprint 1322 fixed the
  callee-convention boundary inside `ms_abi` functions (calls follow the
  callee, via `zc_call_conv`) and hidden-pointer record copies dropping
  tail bytes. Sprints 1327–1346 then landed Win64 matrix rows and the `ms_abi`
  boundary surface: record/vector/complex/`__int128` arguments and
  results, cross-convention record returns, leading `ms_abi` on block
  and parameter declarations, and `xmm6`–`xmm15` preservation (1345).
  The Win64 matrix ratchet fell from 1,738 to 122 row directions, all
  the parked capturing-`ms_abi`-nested-function (`compile-nest`) case.
  `__builtin_ms_va_start`/`end`/`copy` landed Sprint 1584.
- **SEH unwind emission covers every PE output shape** (Sprint 900,
  default since 1360, `-c`/multi-file since 1419): SEH records real
  prologue instruction ends and GPR/XMM save slots into
  `.pdata`/`.xdata`, with an RBP chain that survives realigned bodies.
  COFF `-c` objects carry `.pdata`/`.xdata` sections whose
  `RUNTIME_FUNCTION` fields are `IMAGE_REL_AMD64_ADDR32NB` relocations
  against the `.text`/`.xdata` section symbols, so GNU ld/MinGW can
  place them; multi-file PE links (sources, objects, archives) merge
  the input tables, sort by function address, validate them against
  the merged sections, and publish the exception directory.
  `-fno-seh`/`-fno-unwind-tables` refuse the tables at compile time
  and drop them at link time. An object compiled without unwind
  tables contributes none — the linker does not fabricate prologue
  descriptions — so a mixed link's table covers only the units that
  carried one. Text assembly (`-S`) still emits no `.seh` directives.
- **Native unwind test (Sprint 917).** CI builds ZeroCC PE DLLs on Linux
  (default flags, `-O0` and `-O2`) and runs them with a GCC reference DLL through
  the Windows x64 unwinder on a `windows-2025` runner, using a pinned WinLibs
  GCC harness (`test/abi_interop/win64_unwind/run.py`). It covers six frame
  shapes in single-translation-unit DLLs. PE images, `-c` objects and
  multi-file links all carry `.pdata` by default (1360, 1419); the
  native evidence remains those six single-unit frame shapes, and
  `-c`/multi-file tables are structural (`make test-pe`) until a
  native run covers them.
- **Verification today is structural.** `make test-pe`
  (`tools/verify/pe_tests.py`) checks PE32+ headers, subsystems, import
  and export tables, section layout, COFF objects, CLI spellings, and an
  `-O0`..`-O3` sweep with `objdump` cross-checks. The README support
  matrix accordingly lists Windows PE/COFF (x86-64) as experimental,
  structural only. The one native exception is Sprint 917's unwind
  test on a `windows-2025` runner, above.
- **No Windows runtime neighborhood yet.** There is no freestanding
  Win32 `zero_rt` OS layer (the `zero_rt/` tree has Linux and baremetal
  layers plus a `dlfcn` Win32 shim header), no Windows header cohort in
  the Joint 4 coverage ledger, and no defined TLS, thread, or
  `errno` story for a Windows target.

## Internal joints

Windows work should not re-derive decisions that a joint already owns.
The mapping is the point of calling this a neighborhood:

| Windows surface | Owning joint | What the joint must supply |
| --- | --- | --- |
| `ms_abi` argument/return/`va_arg` placement, mixed-convention calls, LLP64 (`sizeof(long) == 4`, `sizeof(void*) == 8`, `L`/`UL` literal sizing) | Joint 11 — one ABI classification per target | Win64 rows in the type-by-boundary matrix and LLP64 type sizing; placement decided once, consumed by caller, callee entry, return, stubs, and both emitters |
| PE section layout, import/export directory construction, `.reloc` base relocations (`IMAGE_REL_BASED_DIR64`) for ASLR (`DYNAMIC_BASE`), reloc application order | Joint 8 analogue (own-linker layout ordering) | A freeze/derive contract for PE layout like the ELF one; reopen Joint 8 only if the same decision is genuinely shared, otherwise record the PE contract beside the writer |
| DLL import/export classification: which symbols are imported, exported, bound locally, or need thunks or indirect `__imp_<sym>` data loads; `dllexport`/`dllimport` handling | Joint 10 analogue (address-materialization / binding classification) | One classification function consumed by lowering, both emitters, and the PE writer; binding/visibility carried in IR (the Joint 6 slice) rather than re-read from declarations per site |
| Driver modes: `--pe`, `-mwindows`, `-shared` to `.dll`, subsystem and entry-point selection, unsupported-flag diagnostics | Joint 5 — driver/link-mode table | Mode rows with explicit diagnostics; no silent-ignore of Windows flags in ELF modes or ELF flags in PE mode |
| Windows headers and predefined macros (`_WIN32`, `__MINGW32__`, UCRT feature macros) | Joint 4 — virtual headers / sysroot precedence | A Windows cohort in the coverage ledger with parity-or-exclusion per name; header precedence decided once, not per include path |
| Raw vs text emitter agreement on Win64 prologues, shadow space, `___chkstk_ms`/`__chkstk` stack probing for frames > 4 KB, unwind metadata | Joint 13 — emitter decision parity | Shared decision layer for the Win64 frame/unwind/stack-probe decisions both emitters make |
| Aggregate argument/return representation at the Win64 boundary | Joint 12 — aggregate value representation | The address-form vs word-form contract, read by the Win64 boundary instead of re-derived there |
| Nested-function contexts and callbacks under `ms_abi` | Joint 7 — nested-function contexts | Activation-bound context evidence on Win64 before any default-on claim there |

Two consequences follow. First, a Windows bug whose root cause is a
placement, representation, or classification decision is fixed in the
owning joint, with a Windows regression row — not by a Windows-local
copy of the rule. Second, sequencing below can use joint progress as
entry criteria instead of restating it.

## Sequencing

Each stage is gated by the evidence named in it. Stages are ordered;
a later stage does not start by quietly absorbing an earlier stage's
unfinished evidence.

### Stage 0 — Inventory (read-only)

One inventory pass over the current PE surface: driver spellings and
mode interactions, LLP64 (`sizeof(long) == 4`) coverage across parser/semantic/headers,
stack-probe (`___chkstk_ms`/`__chkstk`) emission for frames > 4 KB, `.reloc`
base-relocation emission for absolute data pointers under ASLR, imported-data
`__imp_*` handling, import-name table coverage, entry-point and startup
assumptions, TLS and thread-local handling, section/reloc kinds the
writer accepts and rejects, and every place `msvcrt.dll` is assumed.
Output is a table in this file or a linked inventory, with each gap
assigned to a joint above or to the neighborhood itself. No behavior
change.

### Stage 1 — Native executable evidence

The first product claim: a ZeroCC-built console `.exe` runs on native
Windows in CI. Because `ucrtbase.dll` does not export `printf`, `fprintf`,
`sprintf`, or `scanf` as plain DLL symbols (UCRT headers define them as
`static inline` wrappers over `__stdio_common_*` and `__acrt_iob_func`),
Stage 1 is split so native Windows CI is not blocked on reinventing UCRT
startup/import-library plumbing in `pe_writer.c`:

- **Stage 1a (COFF `.obj` + MinGW-w64 UCRT link):** `zerocc -c` produces
  COFF `.obj` files linked by MinGW-w64 UCRT `gcc`/`ld` in a Windows CI
  job (hosted Windows runner) and executed natively: exit codes, stdout,
  argv, environment, file I/O through UCRT, LLP64 layout/literal checks,
  >4 KB stack-frame probing (`___chkstk_ms`), and a multi-translation-unit
  program.
- **Stage 1b (direct PE `.exe` + UCRT routing):** `zerocc -o foo.exe`
  replaces the `msvcrt.dll` name table with UCRT routing for the
  direct executable path: startup, import set, `.reloc` base relocations
  for ASLR, and runtime initialization decided in one place and covered
  by the same native CI runs. If UCRT startup requires objects ZeroCC
  does not produce, that gap is named here with the smallest honest
  bridge (for example linking MinGW `crt2.o`/import libraries) rather
  than papered over.
- Sprint 917's native unwind test is the unwinder evidence for those six
  frame shapes only; wider SEH claims stay structural.
- Exit criterion: native CI runs green on the exact landed tree, and
  the README/OKF support language is updated in the same sprint that
  first observes them — not before.

### Stage 2 — MinGW interop surface

Make ZeroCC objects and executables compose with the MinGW-w64
toolchain in both directions:

- Bidirectional MinGW-w64 interop: widening Stage 1a's COFF `.obj` →
  MinGW `ld` path so ZeroCC also links MinGW-produced objects and
  import archives (`.a`/`.lib`), with mixed-convention call fixtures,
  imported-data `__imp_*` loads, and >4 KB stack-frame probing.
- Win64 rows in the Joint 11 matrix (arguments, returns, variadic,
  callbacks) and LLP64 layout/API checks, so placement and data-model
  regressions are caught by the ratchet rather than by Windows smoke alone.
- Windows header cohort in the Joint 4 ledger: predefined macros and
  the declaration surface real MinGW programs use, parity-or-exclusion.
- A pinned real-program smoke built for Windows and run natively,
  chosen the way the existing smoke ladder chooses targets: small,
  C-only, and already understood on Linux.

### Stage 3 — DLLs, after classification

DLL support becomes a product only after the import/export
classification decision has one owner (the Joint 10 analogue above,
which itself waits on binding/visibility in IR from Joint 6 — the same
prerequisite as ELF PIC-lite stage 1). PE DLLs are not ELF shared
objects: imports are explicit, there is no semantic interposition to
decline, and export ordinals/names, `DllMain`, TLS callbacks, and
delay-load are PE-specific decisions that need their own rows.

- One classification function: local, imported (jump thunk for functions,
  indirect `__imp_<sym>` load for data), exported, and re-exported
  symbols, consumed by lowering, both emitters, and the PE writer —
  unifying the `__imp_<sym>` data loads already needed for UCRT/MinGW
  DLL globals with `dllexport`/`dllimport` for ZeroCC-built DLLs.
- Import library generation for ZeroCC-built DLLs and consumption of
  MinGW import libraries, verified by linking in both directions.
- Native CI evidence: a ZeroCC DLL loaded by a MinGW-built executable
  and a MinGW DLL loaded by a ZeroCC executable, including `DllMain`
  and TLS behavior actually claimed.
- Until this stage lands, `-shared` PE output stays structural/
  experimental and is described that way.

### Stage 4 — Host and packaging (separate decision)

Running `zerocc` itself natively on Windows — build system, path and
process handling, packaging, code signing — is a host-portability
decision, not implied by target support. WSL2 already runs the Linux
build. This stage starts only on an explicit maintainer pick, with its
own evidence bar (native build, test suite subset, and self-host
considerations stated separately).

## Non-goals

- No MSVC ABI or UCRT-as-MSVC compatibility claim in stages 0–3;
  MinGW-w64 + UCRT is the target, and MSVC interop is a later layer if
  ever.
- No 32-bit Windows (PE32/i386) target in this plan; x86-64 only, like
  the current writer. ARM64 Windows is likewise out until named.
- No Windows kernel, driver, or UWP/AppContainer surface.
- No silent fallback: an unsupported Windows mode, flag, or import
  shape diagnoses (Joint 5) instead of producing a plausible-looking
  binary.
- No support-language upgrade on structural evidence. Foreign-loader
  execution on Linux and `objdump` validation remain useful gates;
  they are not native execution and are never reported as such.

## Open decisions

Recorded here so they are taken explicitly, in claim scope, rather
than by whichever slice touches the code first:

- UCRT startup strategy: produce startup objects, link MinGW's, or a
  `zero_rt` Win32 layer that needs neither — with licensing and
  hermetic-toolchain consequences stated for the chosen route.
- Whether the PE layout contract extends Joint 8 or stands beside it.
- Windows CI shape: hosted runner per-push, nightly, or path-filtered,
  following the existing CI tier rules rather than a Windows exception.

## References

- [Development plan](./development_plan.md) — roadmap lanes and standing
  decisions; the portability lane points here.
- [Joint-hardening plan](./joint_hardening_plan.md) — Joints 4, 5, 6, 7,
  8, 10, 11, 12, 13 as mapped above.
- OKF: [host runtime and portability](./okf/host-runtime-and-portability.md),
  [own linker](./okf/own-linker.md),
  [build and verification](./okf/build-and-verification.md),
  [ABI](./okf/abi-sysv-x86_64.md).
