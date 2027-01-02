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

### Part 1b — Joint 6 Ratchet Closure (Landed Sprints 1506, 1526–1527, 1532, 1536, 1538–1541)

Following Sprint 1505 (Joint 6.1), the remaining incremental Joint 6 ratchet slices landed with no `Instr` layout change (`39` packed bytes / `16` fields) and no C IR builder API:

| Sprint | Change | Before → After (ratchet / count) |
|---|---|---|
| `1506` | Separate `REG_FLAGS` from `FLAGS_NONE`, add `ZC_V_FLAGS_RANGE` | `reg_flags_value: 255 → 1`, `stale_temp_none_comments: 1 → 0`, `reg_flags_distinct_from_none: True` |
| `1526` | Visibility redeclaration merging (Joint 6.1 remainder) | Explicit/default visibility merges cleanly across repeated decls |
| `1527` | `ZcTypeRef` API boundary & growable temp-tag table | `temp_tag_cap: 65535 → None`, `temp_type_ref: True` |
| `1532` | 5-bit `ZcOpSig` payload mask + `ZC_SIG_PAYLOAD_CALL` in `AOT_FULL` (`ZC_V_PAYLOAD`) | `payload_call_ops: [] → [OP_CALL]`, `payload_undeclared_ops: 545 → 544` |
| `1536` | `ZC_SIG_PAYLOAD_ALIAS` declaration & `AOT_FULL` containment | `payload_alias_ops: [] → 17 rows` (16 load/store + `OP_CALL`), `payload_undeclared_ops: 544 → 528` |
| `1538` | `ZC_SIG_PAYLOAD_WIDTH` declaration, `AOT_FULL` containment, stale-`width` cleanup in opt passes | `payload_width_ops: [] → 23 rows`, `payload_undeclared_ops: 528 → 506` (22 contracts) |
| `1539` | `ZC_SIG_PAYLOAD_COND` declaration, `AOT_FULL` containment, `binop.c` unsigned-mark reorder, stale-`cond` cleanup | `payload_cond_ops: [] → 172 rows`, `payload_undeclared_ops: 506 → 343` (23 contracts) |
| `1540` | `ZC_SIG_PAYLOAD_IMM64` declaration, `AOT_FULL` containment, stale-`imm64` cleanup | `payload_imm64_ops: [] → 97 rows`, `payload_undeclared_ops: 343 → 291` (24 contracts; all 5 bits closed) |
| `1541` | Retire legacy `0xFE` flags sentinel (`ir_verify.c`, `opt_gvn.c`, `ir.h`), clear stale `alias_group` in `vec_transform.c`/`opt_slp.c`, refresh `docs/joint_hardening_plan.md` | `flags_legacy_0xfe_allowed: False` (**25 contracts** at baseline in `ir_contract_check.py`) |

All 5 payload bits are now populated and enforced in `AOT_FULL`: a `0` payload mask forbids every packed payload field across all 545 opcodes (`HOSTED_V1` keeps its stricter producer rules; `INTERNAL` stays unchecked). Sprint 1552 adds `test/jit/bitfield_unsigned_divmod.c` to pin the Sprint 1539 `binop.c` unsigned-mark reorder on wide bit-field `/` and `%`.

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

### Stage 3 — Full PIC (Semantic Interposition + Dynamic TLS + Cross-ISA) (**Landed Sprints 1514–1517**)

1. ~~**Joint 10.3a — Preemption-aware classifier & optimizer boundary (x86-64)**~~ (**Landed Sprint 1514**):
   - Upgraded `ZeroCCOptionsState.pic_mode` from `bool` to `ZcPicMode` (`ZC_PIC_NONE`, `ZC_PIC_PIE`, `ZC_PIC_SHLIB_NO_INTERPOSE`, `ZC_PIC_SHLIB_INTERPOSE` under `-fPIC -fsemantic-interposition`).
   - Under `ZC_PIC_SHLIB_INTERPOSE`, `zc_func_binds_locally()` / `zc_global_binds_locally()` return `false` for `STB_GLOBAL STV_DEFAULT` definitions; enforced across `inline_candidate.h`, `call.c` (`lower_call_try_inline`, `lower_call_specialize`, LTO const-return folding), and optimizer passes.
   - Split `-fPIE` (`ZC_PIC_PIE`: strong TU-defined symbols emit `R_X86_64_PC32`, undefined externals stay `R_X86_64_REX_GOTPCRELX` avoiding copy relocations) from `-fPIC`. Gated in `make test-pic` via `-fPIE` reloc checks and `LD_PRELOAD` interposition differential vs `gcc -shared -fPIC -fsemantic-interposition`.
2. ~~**Joint 10.3b — General-Dynamic TLS (`R_X86_64_TLSGD` + `__tls_get_addr`)**~~ (**Landed Sprint 1515**):
   - Added `-ftls-model=global-dynamic` (`ZC_TLS_MODEL_GLOBAL_DYNAMIC`, `ZC_ADDR_TLS_GD`) emitting the canonical 16-byte relaxable `data16 leaq sym@tlsgd(%rip), %rdi; .value 0x6666; rex64; call __tls_get_addr@PLT` sequence with ordered `R_X86_64_TLSGD` (`0x13`, `-4`) + `R_X86_64_PLT32` (`__tls_get_addr`, `-4`) in raw (`mc/scalar.c`, `src/main.c`) and text (`asm_emitter.c`).
   - Modeled `__tls_get_addr` caller-saved call barrier in `live_range.h` and non-leaf 16B stack alignment in `core.c`. Gated in `make test-pic` via GD reloc parity + `dlopen` 4-thread `pthread` differential vs `gcc -shared -fPIC -ftls-model=global-dynamic`.
3. ~~**Joint 10.3c — AArch64 PIC-lite + `-shared`**~~ (**Landed Sprint 1516**):
   - Extended `addr_mat.h` (`zc_classify_addr_mat`, `zc_a64_emit_mov_global_{raw,asm}`) for AArch64 (`ADRP + ADD :lo12:` for local/hidden; `ADRP :got:` + `LDR :got_lo12:` / `R_AARCH64_ADR_GOT_PAGE` + `LD64_GOT_LO12_NC` for GOT; `BL` `CALL26`).
   - Enabled AArch64 `-shared`/`-fPIC`/`-fPIE` in `driver_opts.h` and `link_pipeline.c` (`aarch64-linux-gnu-gcc -shared -Wl,-z,text`); gated in `make test-pic` via raw-vs-text reloc parity + `qemu-aarch64-static` + `zero_rt/dlfcn/dynlink.c` execution checks.
4. ~~**Joint 10.3d — RISC-V 64/32 PIC-lite + `-shared`**~~ (**Landed Sprint 1517**):
   - Extended `addr_mat.h` (`zc_rv_emit_mov_global_{raw,asm}`) and `mc/scalar.c`, `asm_emitter.c`, `isa/riscv/riscv64.c`, `src/main.c` for RV64 and RV32 (`AUIPC + ADDI` `R_RISCV_PCREL_HI20`/`LO12_I` for local/hidden; `AUIPC + LD/LW` `R_RISCV_GOT_HI20` (`20`) + `R_RISCV_PCREL_LO12_I` (`24`) for GOT; `auipc ra, 0; jalr ra, 0(ra)` + `R_RISCV_CALL_PLT` (`19`) for PIC external/exported calls).
   - Enabled `riscv64` and `riscv32` `-shared`/`-fPIC`/`-fPIE` in `driver_opts.h`, `driver_sysroot.h` (`riscv64-linux-gnu-gcc` multi-arch probe for RV32), and `link_pipeline.c` (`-shared -Wl,-z,text`); AArch32 retains Stage 0 warning/refusal. Gated in `make test-pic` (51/51 PASS) via RV64/RV32 reloc parity, RV32 zero-`TEXTREL` `.so` build, and `qemu-riscv64-static` + `zero_rt/dlfcn/dynlink.c` execution checks.

### Stage 4 — Own-Linker `ET_DYN` Synthesis (Hermetic No-Host-`ld` `.so`, **Landed Sprints 1520–1522**)

1. ~~**Joint 10.4a — `ET_DYN` dynamic tables, W^X segments & `.got` (x86-64)**~~ (**Landed Sprint 1520**):
   - Added `src/zero_cc/linker/linker_shared.{h,c}` (`zero_cc_link_shared()`): strict RX + RW `PT_LOAD` separation (`PF_R|PF_X` + `PF_R|PF_W`, `PT_GNU_STACK`), `.dynsym`/`.dynstr` (unhashed undefs before bucket-sorted exported defs, respecting `STV_HIDDEN`/`STV_INTERNAL`), `.gnu.hash` + SysV `.hash`, `PT_DYNAMIC` (`DT_GNU_HASH`/`DT_HASH`/`DT_STRTAB`/`DT_SYMTAB`/`DT_RELA*`/`DT_RELACOUNT`/`DT_INIT_ARRAY*`/`DT_FINI_ARRAY*`/`DT_SONAME`/`DT_FLAGS=DF_BIND_NOW`), `.got` (`R_X86_64_GLOB_DAT`), and `.rela.dyn` (`R_X86_64_RELATIVE` + `R_X86_64_64`), strictly rejecting non-PIC absolute relocs in read-only sections.
   - Gated in `make test-pic` via `readelf` structural audit + live execution under both glibc `dlopen` and `zero_rt/dlfcn/dynlink.c`.
2. ~~**Joint 10.4b — `.plt` / `.rela.plt` (`JUMP_SLOT`) & undefined external imports**~~ (**Landed Sprint 1521**):
   - Added eager-binding (`DF_BIND_NOW`) 16-byte `endbr64; jmpq *slot(%rip)` `.plt` stubs + `.got.plt` + `.rela.plt` (`R_X86_64_JUMP_SLOT`, `DT_PLTGOT`/`DT_JMPREL`/`DT_PLTRELSZ`/`DT_PLTREL`) in `linker_shared.c` (with internal ELF/hash helpers split to `linker_shared_internal.h`) for undefined external calls, alongside `.got` `R_X86_64_GLOB_DAT` and `.rela.dyn` `R_X86_64_64` for external data/func-ptr imports.
   - Gated in `make test-pic` by host `gcc` linking directly against an own-linked `.so` that calls back into host symbols, host globals, and libc `strlen`/`malloc`/`snprintf`/`free`.
3. ~~**Joint 10.4c — `ET_DYN` input reader & driver wiring**~~ (**Landed Sprint 1522**):
   - Added `zc_elf_dyn_inspect()` in `src/zero_cc/linker/elf_reader.{h,c}` reading `ET_DYN` `.dynamic` (`DT_SONAME`) and `.dynsym` for `-l<name>.so` and positional `.so` inputs, emitting deduplicated `DT_NEEDED` entries.
   - Lifted the x86-64 ELF `-shared --zerocc-link` refusal in `driver_opts.h`, parsed `-Wl,-soname,<name>`, wired `pipeline_link_zerocc()` in `link_pipeline.c` (auto-linking `zero_rt_pic.a` and resolving `-l` `.so`/`.a`), and enabled empty-`PATH` own-linker fallback for x86-64 `-shared` in `src/main.c`.
   - Gated in `make test-pic` (58/58 PASS, multi-`.so` `DT_NEEDED` chain + empty-`PATH` hermetic `.so`) and `make test-sysroot` (28/28 PASS, empty-`PATH` x86-64 `-shared`).
4. ~~**Joint 10.4d — Cross-ISA own-linker `ET_DYN` (`aarch64`/`riscv64`)**~~ (**Landed Sprint 1621**):
   - Extended `linker_shared.{h,c}` + `linker_shared_internal.h` + `linker_shared_isa.h`, `link_pipeline.c`, `driver_opts.h`, and `src/main.c` to synthesize ELF64 `ET_DYN` shared libraries for **AArch64** (`EM_AARCH64`, 64 KB page alignment, `adrp+ldr+add+br` 16B PLT stubs, `R_AARCH64_{GLOB_DAT,JUMP_SLOT,RELATIVE,ABS64}`, `ADR_GOT_PAGE`/`LD64_GOT_LO12_NC`) and **RISC-V 64** (`EM_RISCV`, `EF_RISCV_FLOAT_ABI_DOUBLE` propagation/checking, `auipc+ld+jr+nop` 16B PLT stubs, `R_RISCV_{64,JUMP_SLOT,RELATIVE}`, `GOT_HI20`/`PCREL_HI20`/`PCREL_LO12_{I,S}`), with hermetic empty-`PATH` `-shared` fallback on x86-64, AArch64, and RISC-V 64. Verified by `tools/verify/pic_stage1_diff.py` Stage 4d (`65/65` passed, including live `qemu-aarch64-static` and `qemu-riscv64-static` execution via `zero_rt/dlfcn/dynlink.c`).
   - Gate: `dlfcn_isa_diff.py` loading own-linked cross `.so` under QEMU.
