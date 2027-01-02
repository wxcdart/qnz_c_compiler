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
(`CompileOptions`). Since Sprint 1475 (slice 2), mode *selection* and
per-mode feature support are one declarative table,
`driver/driver_mode_table.h` (one row per mode: runtime archive,
init/fini, TLS, custom sections), consumed by `src/main.c` dispatch
and `driver/link_pipeline.c` (runtime-archive choice and
unsupported-feature diagnostics naming the mode). Toolchain probing
may still upgrade AOT to own-link/static before dispatch.

## Matrix results (2027-01-02, -O0..-O3; refreshed Sprint 1616)

`ok` = right answer, `diag` = loud refusal, `SILENT` = rc 0, wrong answer.

| feature | jit | aot | raw | text | object | zlink | zpie | static | pie | lto | shared |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| ctor/dtor priority | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| __int128 helpers | ok | ok | ok | diag | diag | ok | ok | ok | ok | ok | ok |
| __builtin overflow128 | ok | ok | ok | diag | diag | ok | ok | ok | ok | ok | ok |
| _Atomic __int128 | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| TLS scalar | ok | ok | ok | ok | ok | ok | diag | diag | ok | ok | ok |
| TLS struct | ok | ok | ok | ok | ok | ok | diag | diag | ok | ok | ok |
| nested function | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| _Complex _Float128 | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| setjmp | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| weak alias | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| visibility | ok | ok | ok | ok | diag | ok | ok | ok | ok | ok | ok |
| user_zc_proto | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| section+used | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |

## Findings

1. **Fixed Sprint 1474 (slice 1): prioritized constructors and
   destructors** were ignored in every mode. Now
   `driver/elf_constructors.h` is the one decision site: raw/object/
   AOT/own-linker emit `.init_array.NNNNN`/`.fini_array.NNNNN`
   (unprioritized `.init_array`/`.fini_array` last), text mode emits
   the same sections, and the JIT runs constructors ascending priority
   and destructors in exact reverse after atexit handlers. Malformed
   priorities and non-void/parameterized shapes diagnose. Matrix:
   0 silent cells; the known-silent ratchet is removed. Residuals:
   PE/Mach-O startup sections still do not run constructors (not
   probed here), and zero_rt had no `_exit`/`_Exit` (loud undefined
   symbol in own-linker modes; implemented Sprint 1483). Sprint 1482: PE exe/DLL constructors
   and exe destructors run from the CRT stub in priority order;
   Mach-O ctor/dtor, PE DLL destructors, and PE multi-object ctor/dtor
   diagnose by mode. Mach-O writable-data execution segfaults in the
   foreign loader even without constructors (pre-existing).
   Sprint 1484: custom sections orphan-place by flags in own-linker
   modes; x86-64 TLS runs in `--zerocc-link` (local-exec block+TCB);
   TLS own-PIE/static/other-ISA still diagnoses by mode.
2. **Loud, acceptable shape:** text/object modes leave `zc_*` helper
   references for the user's link (undefined-reference at gcc link;
   Sprint 1485 adds a compile-time note naming helpers + archive
   remedy, verified to resolve);
   own-linker modes reject `.tdata` (TLS) and custom sections by name;
   `-shared` rejects ELF outright (Joint 10); weak `alias` was a parse
   error in every mode (implemented Sprint 1486).
3. **Stale plan evidence:** the Joint 5 evidence paragraph's
   `__int128` helpers undefined in plain AOT/`--zerocc-link`/`-S` no
   longer reproduces for AOT/own-linker when zero_rt.a is built
   (auto-linked); text/object still surface it at the user's link.
4. Type-tag diagnostic leak on `_Atomic __int128` JIT (stderr, correct
   result) — known class, not mode-silent.

## Next slices (in order)

1. ~~Ctor priority + destructor emission~~ — done Sprint 1474.
2. ~~Mode table extraction~~ — done Sprint 1475.
3. ~~Wire `driver_mode_matrix.py` into CI heavy tier~~ — done
   Sprint 1476 (heavy.yml `driver-matrix` job; any silent cell fails).

## Bug probe (Sprint 1498)

Execution-probed 14 further features (weak/common/ifunc/retain/cleanup/
strong alias/naked/TLS model/protected visibility/custom rodata section/
alignment/packed/transparent union) across all 11 modes: no silent
cells (ifunc diagnoses everywhere). Flag probe found the silent class:
unimplemented `-f`/`-m` flags were ignored with only a verbose note,
and `-m32` silently produced a 64-bit binary. Now `-f`/`-m` warn and
`-m32` errors. Sprint 1485's helper note also fired on any user `zc_*`
prototype, breaking header coverage; it now matches exact helper names.

## Closure slice (Sprint 1616)

- Added `zc_driver_mode_validate()` and `zc_driver_mode_allows_wx_tramp_pool()`
  to `src/zero_cc/driver/driver_mode_table.h` (consumed by `src/main.c`) so
  mutually exclusive mode flags (`--pe`/`--macho`, `--baremetal`+`-shared`/`--run`,
  `--run`+`-c`/`-S`/`-E`/`-shared`/`--emit-zir`, `--emit-zir`+`-c`/`-S`/`-E`/`-shared`/`-flto`,
  `-c`+`-S`, `-static`+`-pie`) diagnose loudly instead of silently letting one win.
- Extended `tools/verify/driver_mode_matrix.py` with `--levels 0 1 2 3` and
  `check_mode_conflicts()`, and wired `make test-driver-matrix` into `Makefile`
  and `tools/verify/gate_select.py` (**0 silent cells** across `-O0..-O3`).
