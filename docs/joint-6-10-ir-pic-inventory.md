# Joint 6 & Joint 10: IR Symbol Binding/Visibility and PIC Address-Materialization Inventory

*Sprint 1479, 2026-12-30, read at `da65f9ca`. Plan:
[joint_hardening_plan.md](joint_hardening_plan.md) (Joint 6 & Joint 10).
No behavior change.*

## Part 1 — Joint 6: IR Symbol Binding & Visibility

Joint 10 Stage 1 (PIC-lite) is blocked on carrying symbol binding and visibility
in IR so the optimizer and both emitters can classify symbol references without
re-deriving frontend linkage flags.

### Current Symbol-Attribute Representations

| Layer | File / Symbol | What it carries today | Gaps |
|---|---|---|---|
| Frontend / Function | `src/zero_cc/types/type_system.h`: `ZeroCCFunction` | `is_static`, `is_external`, `is_prototype`, `is_weak`, `is_inline`, `is_dllimport`, `is_dllexport`, `section[64]` | No ELF visibility (`default`/`hidden`/`protected`). |
| Frontend / Global | `src/zero_cc/types/global_vars.h`: `ZeroCCGlobalVar` | `is_static`, `is_extern`, `is_weak`, `is_tls`, `is_rodata`, `is_bss`, `is_dllimport`, `is_dllexport`, `alias_target[128]`, `section[64]` | No ELF visibility (`default`/`hidden`/`protected`). |
| Parser / Lexer | `src/zero_cc/parser/`, `src/zero_cc/lexer/` | `__attribute__((weak))`, `static`, `extern`, `__declspec(dllimport/dllexport)` | `__attribute__((visibility("...")))` is not parsed. |
| Hosted ZIR Model | `src/zero_cc/ir/zir_print.h`: `ZcZirDecl` | `kind` (`GLOBAL`, `RODATA`, `EXTERN`, `FUNC`), `bool is_private` | Only `is_private` (`STB_LOCAL` vs `STB_GLOBAL`); no `weak`, no `hidden`/`protected` visibility, no `extern` global object decl. |
| ZIR Printer / Loader | `src/zero_cc/ir/zir_print.c`, `zir_load.c`, `zir_load_validate.c` | Prints/parses optional `private` prefix on `global`/`func` | No syntax or validation for `weak` binding or `hidden`/`protected` visibility. |
| ZIR Backend | `src/zero_cc/ir/zir_backend.c:229-232` | Maps `d->is_private` to `fn->is_static` / `gv->is_static` | Drops any richer binding/visibility. |
| IR Verifier | `src/zero_cc/ir/ir_verify.c:249` | `HOSTED_V1` checks `OP_LEA_RIP` / `OP_MOV_GLOBAL` / `OP_CALL` symbol name non-empty | No binding/visibility consistency checks (e.g. `private` + `weak` or `extern` + `private`). |
| ELF Writer | `src/zero_cc/jit/elf_writer.c:239`, `elf_writer.h:370` | `elf_writer_add_symbol` takes `ElfSymbolBinding` (`LOCAL`/`GLOBAL`/`WEAK`) | Hardcodes `sym->other = ELF_STV_DEFAULT`; no `ElfSymbolVisibility` parameter or helper. |

### Minimal Unblocking Slice Design (Joint 6.1)

1. **Hosted IR & ZIR**:
   - Add `ZcZirBinding` (`ZC_ZIR_BIND_DEFAULT`, `ZC_ZIR_BIND_PRIVATE`, `ZC_ZIR_BIND_WEAK`) and `ZcZirVisibility` (`ZC_ZIR_VIS_DEFAULT`, `ZC_ZIR_VIS_HIDDEN`, `ZC_ZIR_VIS_PROTECTED`) to `ZcZirDecl` (keeping `is_private` or deriving it cleanly).
   - Extend ZIR 1.0 declaration syntax with optional backward-compatible qualifiers (`private`, `weak`, `hidden`, `protected`) in `zir_print.c` and `zir_load.c`.
   - Add `ir_verify.c` / `zir_load_validate.c` checks rejecting invalid combinations (`private` + `weak`, `extern` + `private`).
2. **ELF Writer & Frontend**:
   - Add `ElfSymbolVisibility` (`ELF_STV_DEFAULT`, `ELF_STV_HIDDEN`, `ELF_STV_PROTECTED`) to `elf_writer.c` (e.g. `elf_writer_set_symbol_visibility` or extended `add_symbol`).
   - Parse `__attribute__((visibility("default"|"hidden"|"protected")))` onto `ZeroCCFunction` and `ZeroCCGlobalVar`, and propagate it to `elf_writer` on AOT `-c`.

---

## Part 2 — Joint 10: PIC / Address-Materialization Sites

Under Stage 0, `-fPIC`/`-fPIE` only set `disable_fib_loop` (`driver_opts.h:107-108`) and emit a warning; `-shared` is rejected.

### Current Decision & Emission Sites

| Component | Site | Current Behavior | Stage 1 Target |
|---|---|---|---|
| Driver options | `src/zero_cc/driver/driver_opts.h:107-108, 903-904` | Records `pic_flag` (`-fPIC`/`-fpic`/`-fPIE`/`-fpie`), sets `disable_fib_loop` | Keep `pic_flag`; forward `-shared` to host `ld` in Stage 1b. |
| Raw emitter (`OP_MOV_GLOBAL`) | `src/zero_cc/ir/lowering/mc/scalar.c:616-650` | x86-64 emits `movabs $0, %dst` (`R_X86_64_64` in `.text` -> `DT_TEXTREL` in `.so`); AArch64 `adrp+add`; RISC-V `auipc+addi`; AArch32 `movw+movt` | Query `ZcAddrMatClass`: x86-64 emits `leaq sym(%rip)` (`R_X86_64_PC32`) for local/hidden/defined, or `movq sym@GOTPCREL(%rip)` (`R_X86_64_REX_GOTPCRELX`) for undefined/GOT. |
| Text emitter (`OP_MOV_GLOBAL`) | `src/zero_cc/ir/asm_emitter.c:944-965` | x86-64 unconditionally emits `leaq sym(%rip), %dst` (diverges from raw `movabs`; `ld` rejects `PC32` against undefined symbols in `.so`) | Query the same `ZcAddrMatClass`: emit `leaq sym(%rip)` vs `movq sym@GOTPCREL(%rip)`. |
| Raw & text (`OP_LEA_RIP`, `OP_TLS_LEA`) | `mc/scalar.c:560, 652`, `asm_emitter.c:784, 967` | `OP_LEA_RIP` uses RIP-relative `.rodata`; `OP_TLS_LEA` uses `R_X86_64_TPOFF32` (local-exec) | Stage 1 keeps `OP_LEA_RIP` RIP-relative; Stage 2 handles TLS initial-exec for `.so`. |
| Calls (`OP_CALL`) | `isa/x86/x86_64_ctl.c:193-260`, `asm_emitter.c:992` | AOT emits `call sym` (`R_X86_64_PLT32`); JIT resolves/trampolines | Calls stay `PLT32` in Stage 1. |
| ELF reloc & JIT patcher | `jit/elf_writer.c`, `jit/execution.h:169-206` | `elf_writer` maps `ZeroCCReloc` to `R_X86_64_64` / `PC32` / `PLT32` / `TPOFF32`; `execution.h` patches JIT pages | Add `GOTPCREL` / `PC32` reloc kind support in `ZeroCCReloc` and `elf_writer`. |
| Optimizer queries | `opt/opt_row_base.c:27`, `opt/opt_loop_idiom.c:79`, `opt/opt_alias.c:140`, `opt/opt_escape.c:240`, `opt/opt_loop.c:326,351,660,964`, `jit/compile_unit.c:202,228` | Check `g->is_static`, `g->is_weak`, `g->is_tls` ad hoc | Query the shared classification function so Stage 3 preemption boundaries are respected uniformly. |

### Stage 1 Classification Interface (`ZcAddrMatClass`)

- Single function taking `(compiler, symbol_name, is_call)` and returning:
  - `ZC_ADDR_RIP_REL` (`leaq sym(%rip)` / `R_X86_64_PC32`) — local, hidden, or defined under `-fno-semantic-interposition` (PIC-lite default)
  - `ZC_ADDR_GOT_PCREL` (`movq sym@GOTPCREL(%rip)` / `R_X86_64_REX_GOTPCRELX`) — undefined external global under `-fPIC`/`-fPIE`
  - `ZC_ADDR_PLT32` (`call sym` / `R_X86_64_PLT32`) — function calls
  - `ZC_ADDR_ABS64` (`movabs`) — non-PIC static/JIT fallback where needed

---

## Part 3 — Sequenced Sprint Plan

1. ~~**Joint 6.1**~~ (**Landed Sprint 1505**): Carry symbol binding (`default`/`private`/`weak`) and visibility (`default`/`hidden`/`protected`) in `ZeroCCFunction`/`ZeroCCGlobalVar`, ZIR (`ZcZirDecl`, `zir_print.c`, `zir_load.c`, `zir_backend.c`), `elf_writer.c` (`elf_writer_set_last_symbol_visibility`), text asm (`asm_emitter.c`, `driver_asm.h`), and `__attribute__((visibility(...)))` parsing (diagnosing unknown visibility strings). Joint 10 Stage 1 is now unblocked.
2. ~~**Joint 10.1a**~~ (**Landed Sprint 1509**): Implemented `src/zero_cc/ir/addr_mat.h` (`ZcAddrMatClass`: `ZC_ADDR_ABS64`/`RIP_REL`/`GOT_PCREL`/`PLT32`, `zc_symbol_binds_locally`/`zc_global_binds_locally`/`zc_func_binds_locally`, `zc_symbol_uses_pcrel_pic`) consumed by optimizer (`opt_row_base.c`, `opt_loop_idiom.c`, `matmul_nest.h`, `inline_candidate.h`) and both x86-64 emitters (`mc/scalar.c` raw, `asm_emitter.c` text) + `src/main.c` `R_X86_64_PC32`/`R_X86_64_REX_GOTPCRELX` emission (`STB_LOCAL`/`STV_HIDDEN`/`STV_INTERNAL` -> `PC32`, exported/weak/undefined -> `REX_GOTPCRELX`, matching `gcc -fPIC -fno-semantic-interposition` with zero `DT_TEXTREL`).
3. ~~**Joint 10.1b**~~ (**Landed Sprint 1510**): Enabled x86-64 ELF `-shared` (`-shared -Wl,-z,text`, omitting non-PIC `zero_rt.a`) and `-pie` forwarding in `driver_opts.h`/`link_pipeline.c`, accepted `-fno-semantic-interposition`, silenced the Stage 0 `-fPIC`/`-fPIE` warning on x86-64 ELF (kept for non-x86-64 ELF), updated `ZC_MODE_SHARED` in `driver_mode_table.h`, switched `x86_tramp_data_address` to `zc_x86_emit_mov_global_raw` under `pic_mode`, and added `make test-pic` (`tools/verify/pic_stage1_diff.py`, 22/22 checks: `readelf` zero `TEXTREL`/zero `R_X86_64_64` in `.text`, raw vs text parity, differential `.so` vs `gcc -shared -fPIC -fno-semantic-interposition`, system + `zero_rt/dlfcn/dynlink.c` `dlopen` smoke, `-fPIE -pie`, and driver flag contracts).

---

## Part 4 — Stages 2, 3, and 4 Scope & Slice Breakdown

### Stage 2 — Initial-Exec TLS + PIC `zero_rt` (**Landed Sprints 1512–1513**)

Closed all 4 remaining `diag` rows in `driver_mode_matrix.py` (`shared` column is now **13/13 `ok`**, **0 silent cells**):

1. ~~**Joint 10.2a — Initial-Exec TLS (`R_X86_64_GOTTPOFF`)**~~ (**Landed Sprint 1512**):
   - Added `ZcTlsModel` / `zc_classify_tls_model()` / `zc_x86_emit_tls_lea_{raw,asm}()` in `src/zero_cc/ir/addr_mat.h` (`mc/scalar.c` + `asm_emitter.c`), emitting flag-preserving `movq %fs:0, %dst; movq sym@gottpoff(%rip), %r11; leaq (%r11,%dst,1), %dst` (`R_X86_64_GOTTPOFF`, type `0x16`, addend `-4` in `src/main.c`), added `-ftls-model=local-exec|initial-exec` in `driver_opts.h`, and set `ZC_MODE_SHARED.tls = true`.
2. ~~**Joint 10.2b — `-fvisibility=hidden`, PIC `zero_rt_pic.a` / `libzero_rt.so`, & errno/malloc policy**~~ (**Landed Sprint 1513**):
   - Added `-fvisibility=default|hidden|protected|internal` (`driver_opts.h`, `decl_visibility.h`, `global_vars.h`, `type_system.h` with explicit-visibility prototype inheritance).
   - Built `build/lib/zero_rt_pic.a` (6 compiler-support modules `int128`/`soft_float`/`soft_quad`/`soft_decimal`/`complex`/`atomic` compiled with `-fPIC -fvisibility=hidden`, strictly excluding `heap`/`errno`/`stdio`/`exit`/`string`/`os`/`thread`) and `build/lib/libzero_rt.so` (zero `DT_TEXTREL`, zero libc-overlapping symbols).
   - Routed x86-64 ELF `-shared` links in `link_pipeline.c` to `zero_rt_pic.a` (never full `zero_rt.a`) and updated `ZC_MODE_SHARED` to `ZC_RUNTIME_ZERO_RT` (`driver_mode_matrix.py` `shared` column: **13/13 `ok`**). Extended `make test-pic` (`tools/verify/pic_stage1_diff.py`) with IE TLS `pthread` `.so`, `-fvisibility=hidden`, `zero_rt_pic.a`/`libzero_rt.so`, and `__int128` + host `malloc`/`errno` policy checks.

### Stage 3 — Full PIC (Semantic Interposition + Dynamic TLS + Cross-ISA) (~4–5 sprints)

Only needed for glibc-ecosystem `LD_PRELOAD` interposition, `dlopen`-loaded DSOs with `_Thread_local`, and non-x86-64 PIC:

1. **Joint 10.3a — Preemption-aware classifier & optimizer boundary (x86-64)**:
   - Upgrade `ZeroCCOptionsState.pic_mode` from `bool` to `ZcPicMode` (`ZC_PIC_NONE`, `ZC_PIC_PIE`, `ZC_PIC_SHLIB_NO_INTERPOSE`, `ZC_PIC_SHLIB_INTERPOSE` under `-fPIC -fsemantic-interposition`).
   - In `addr_mat.h`, under `ZC_PIC_SHLIB_INTERPOSE`, `zc_func_binds_locally()` / `zc_global_binds_locally()` return `false` for `STB_GLOBAL STV_DEFAULT` definitions; audit `inline_candidate.h`, `opt_row_base.c`, `opt_loop_idiom.c`, `opt_sccp.c`, `opt_gvn.c`, `opt_alias.c`, `opt_escape.c`, and `compile_unit.c` IPA so no pass inlines, clones, or const-folds across a preemption boundary.
   - Verify direct calls (`x86_64_ctl.c` / `x86_64_asm_call.c`) preserve symbol-indexed `R_X86_64_PLT32` so `ld -shared` routes preemptible calls through `.plt`. Split `-fPIE` (defined `STV_DEFAULT` may relax to `PC32`, undefined stays `REX_GOTPCRELX` to avoid copy relocations) from `-fPIC`.
   - Gate: `LD_PRELOAD` interposition differential vs `gcc -shared -fPIC -fsemantic-interposition` (interpose both functions and globals; verify inlining/const-prop does not bypass interposer).
2. **Joint 10.3b — General-Dynamic TLS (`R_X86_64_TLSGD` + `__tls_get_addr`)**:
   - Emit the exact 16-byte relaxable GD sequence (`66 48 8d 3d <TLSGD> 66 66 48 e8 <PLT32 __tls_get_addr>`) in raw (`mc/scalar.c`, `src/main.c` type 19) and text (`asm_emitter.c`) so GNU `ld` GD→IE→LE relaxation stays valid.
   - Model `__tls_get_addr` caller-saved register clobbers before register allocation (lower GD TLS as a call-like IR op/pseudo-call rather than hiding a call inside `OP_TLS_LEA` MC emission).
   - Gate: multi-threaded `pthread` + `dlopen` `.so` defining `_Thread_local` diffed vs `gcc -shared -fPIC`.
3. **Joint 10.3c — AArch64 PIC-lite + `-shared`**:
   - Extend `addr_mat.h` for AArch64 (`ADRP + ADD :lo12:` for local/hidden; `ADRP :got:` + `LDR :got_lo12:` / `R_AARCH64_ADR_GOT_PAGE` + `LD64_GOT_LO12_NC` for GOT; `BL` `CALL26`).
   - Lift `aarch64` `-shared`/`-fPIC` guard in `driver_opts.h`; gate under QEMU via `pic_stage1_diff` + `dlfcn_isa_diff` on ZeroCC-built `aarch64` `.so`.
4. **Joint 10.3d — RISC-V 64/32 (+ AArch32) PIC-lite + `-shared`**:
   - RISC-V `AUIPC + ADDI` / `AUIPC + LD/LW` (`R_RISCV_GOT_HI20` + `PCREL_LO12_I`, `CALL_PLT`); AArch32 `R_ARM_GOT_PREL` / `GOT_BREL`.
   - Gate under QEMU via cross `.so` + `dynlink.c` differential.

### Stage 4 — Own-Linker `ET_DYN` Synthesis (No-Host-`ld` `.so`, reopens Joint 8) (~3–4 sprints)

Separable; needed only for hermetic/no-toolchain `zerocc -shared --zerocc-link` without host `gcc`/`ld`:

1. **Joint 10.4a — `ET_DYN` dynamic tables, W^X segments & `.got` (x86-64)**:
   - Extend `src/zero_cc/linker/linker.c` beyond `--zerocc-link-pie`: strict RX + RW `PT_LOAD` separation (replacing static-PIE's RWX `PF_R|PF_W|PF_X`), `.dynsym`/`.dynstr` (unhashed undefs before hashed exported defs), `.gnu.hash` (+ optional SysV `.hash`), `PT_DYNAMIC` (`.dynamic` with `DT_GNU_HASH`/`DT_STRTAB`/`DT_SYMTAB`/`DT_RELA*`/`DT_INIT_ARRAY*`/`DT_FINI_ARRAY*`/`DT_FLAGS=DF_BIND_NOW`), real `.got` slots (`R_X86_64_GLOB_DAT` instead of relaxing all `GOTPCRELX` to `LEA`), and `R_X86_64_RELATIVE` for internal `.data`/`.init_array` pointers.
   - Gate: `readelf -d/-l/-s/-r` structural audit + `dlopen` via both glibc `ld.so` and `zero_rt/dlfcn/dynlink.c` on a self-contained `.so`.
2. **Joint 10.4b — `.plt` / `.rela.plt` (`JUMP_SLOT`) & undefined external imports**:
   - Emit eager-binding (`DF_BIND_NOW`) `.plt` stubs (`jmp *slot(%rip)`) + `R_X86_64_JUMP_SLOT` entries in `.rela.plt` for undefined/preemptible `R_X86_64_PLT32` calls, and `R_X86_64_64` in `.rela.dyn` for external data pointers.
   - Gate: host `gcc` executable links & invokes a ZeroCC-own-linked `.so` that calls back into host symbols and libc.
3. **Joint 10.4c — `ET_DYN` input reader & driver wiring**:
   - Teach `src/zero_cc/linker/elf_reader.c` to read `ET_DYN` `.dynsym`/`.dynstr`/`DT_SONAME` for `-l<name>.so` inputs and emit `DT_NEEDED`/`DT_SONAME`.
   - Lift the `-shared --zerocc-link` refusal in `driver_opts.h`, wire `-Wl,-soname,...` in `link_pipeline.c`, and update `driver_mode_table.h`.
   - Gate: `pic_stage1_diff.py --own-linker` + `sysroot_gate.py` building a `.so` with empty `PATH`.
4. **Joint 10.4d (optional) — Cross-ISA own-linker `ET_DYN` (`aarch64`/`riscv64`)**:
   - Gate: `dlfcn_isa_diff.py` loading own-linked cross `.so` under QEMU.
