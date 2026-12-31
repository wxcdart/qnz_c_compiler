# Joint 5 — Driver / link-mode inventory (Sprint 1469)

Inventory first, no behavior change. Probe: `tools/verify/driver_mode_matrix.py`
(mode × feature, -O2, x86-64; exits nonzero on a *new* silent cell).
PIC/shared codegen is Joint 10 — the shared row here only records that it
diagnoses.

## Modes and where each is decided

| Mode | Spelling | Decision site | Link/runtime assembly |
| :--- | :--- | :--- | :--- |
| JIT | `--run` | `src/main.c` mode dispatch | in-process (`driver/jit_pipeline.h`); zero_rt helpers linked into zerocc |
| AOT (system ld) | `-o` default | `src/main.c` | raw ELF object + system linker; zero_rt.a auto-linked when present |
| Raw AOT | `ZC_RAW_AOT=1 -o` | `src/main.c` | raw emitter object + system linker |
| Text AOT | `-S` | `compile_object` (`emit_asm`) | asm text; user links with gcc (no zero_rt unless added) |
| Object | `-c` | `compile_object` | raw ELF object; user links |
| Own linker | `--zerocc-link` | `driver/link_pipeline.c` | own linker + zero_rt.a / bundled sysroot |
| Own-linker PIE | `--zerocc-link-pie` | `driver/link_pipeline.c` | static-PIE variant |
| Static | `-static` | `src/main.c` toolchain probing | forces own linker + bundled sysroot |
| PIE | `-fPIE -pie` | `driver_opts.h` (`disable_fib_loop`) | system linker; no PIC codegen (Joint 10) |
| LTO | `-flto` | `src/main.c` TU phase 1 + fat `.zc.lto` payload | whole-program recompile at link |
| Shared | `-shared` | `driver_opts.h` `is_shared` | **diagnosed** for ELF: "not supported yet (no PIC)" |
| PE / Mach-O | `--pe`, `--macho`, `--run-pe/macho` | `src/main.c` | own PE/Mach-O writers (not probed here) |
| Baremetal | `--baremetal`, `-T` | `driver/link_pipeline.c` | own linker + script (Joint 8; not probed here) |
| Partial link | `-r` | `ZC_ARGS_PARTIAL_LINK` | own partial linker |

Option parsing is one table-less chain in `driver/driver_opts.h`
(`CompileOptions`); mode *selection* is re-derived in `src/main.c`
(dispatch + toolchain probing + sysroot forcing) and again inside
`driver/link_pipeline.c` (archive/sysroot/section decisions). That
re-derivation is the joint: a feature supported in one mode is silent
in another unless every site remembers it.

## Matrix results (2026-12-30, -O2)

`ok` = right answer, `diag` = loud refusal, `SILENT` = rc 0, wrong answer.

| feature | jit | aot | raw | text | object | zlink | zpie | static | pie | lto | shared |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| ctor/dtor priority | SILENT | SILENT | SILENT | SILENT | SILENT | SILENT | SILENT | SILENT | SILENT | SILENT | diag |
| __int128 helpers | ok | ok | ok | diag | diag | ok | ok | ok | ok | ok | diag |
| __builtin overflow128 | ok | ok | ok | diag | diag | ok | ok | ok | ok | ok | diag |
| _Atomic __int128 | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | diag |
| TLS scalar | ok | ok | ok | ok | ok | diag | diag | diag | ok | ok | diag |
| TLS struct | ok | ok | ok | ok | ok | diag | diag | diag | ok | ok | diag |
| nested function | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | diag |
| _Complex _Float128 | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | diag |
| setjmp | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | diag |
| weak alias | diag | diag | diag | diag | diag | diag | diag | diag | diag | diag | diag |
| visibility hidden | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | diag |
| section+used | ok | ok | ok | ok | ok | diag | diag | diag | ok | ok | diag |

## Findings

1. **Silent, every mode: prioritized constructors and destructors are
   ignored.** `__attribute__((constructor(101)))` never runs (order
   stays 0 vs GCC 12); unprioritized constructors run (Sprint 890) and
   unprioritized destructors do not. `driver/elf_constructors.h` states
   the unprioritized-only scope in its header; nothing diagnoses the
   rest. This is the next fix slice: emit `.init_array.NNNNN` /
   `.fini_array` (own linker already places/runs them, Sprint 1443)
   or diagnose until then.
2. **Loud, acceptable shape:** text/object modes leave `zc_*` helper
   references for the user's link (undefined-reference at gcc link);
   own-linker modes reject `.tdata` (TLS) and custom sections by name;
   `-shared` rejects ELF outright (Joint 10); weak `alias` is a parse
   error in every mode (uniform, not mode-dependent).
3. **Stale plan evidence:** the Joint 5 evidence paragraph's
   `__int128` helpers undefined in plain AOT/`--zerocc-link`/`-S` no
   longer reproduces for AOT/own-linker when zero_rt.a is built
   (auto-linked); text/object still surface it at the user's link.
4. Type-tag diagnostic leak on `_Atomic __int128` JIT (stderr, correct
   result) — known class, not mode-silent.

## Next slices (in order)

1. Ctor priority + destructor emission (or diagnosis) — one decision
   site consumed by JIT/raw/text/own-linker.
2. Mode table extraction: one declarative row per mode (runtime
   archives, init/fini, TLS, sections) consumed by dispatch and
   link pipeline; unsupported = diagnostic from the table.
3. Wire `driver_mode_matrix.py` into CI heavy tier once slice 1 lands
   (known-silent ratchet already in the script).
