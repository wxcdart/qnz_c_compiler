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
