# Joint 13: Raw vs Text Emitter Decision Parity Inventory

*Sprint 1480, 2026-12-30, read at `e0a4ac35`. Plan:
[joint_hardening_plan.md](joint_hardening_plan.md) (Joint 13).
No behavior change.*

## Emitter Footprint

ZeroCC has two parallel code-emission pipelines over the same IR and regalloc
output — a direct machine-code emitter (JIT + raw AOT `-o`/`-c`) and a text
assembly emitter (`-S`):

| Role | Raw Machine-Code Path | Text Assembly Path |
|---|---|---|
| Core IR dispatch | `src/zero_cc/ir/lowering/mc/*.c` (14 files, 4,776 lines: `mc.c` 812, `scalar.c` 742, `call.c` 618, `avx512.c` 465, `sse.c` 372, `control.c` 371, `avx2.c` 252, `sve.c` 245, `v128.c` 239, `wide.c` 236, `rvv.c` 217, `fp.c` 195, `atomic.c` 178, `mask.c` 114) | `src/zero_cc/ir/asm_emitter.c` (3,349 lines) |
| Nested-function trampolines | Per-ISA emitters: `isa/aarch64/aarch64_tramp.c` (457), `isa/riscv/riscv64_tramp.c` (462), `isa/x86/x86_64_int128_atomic.c`, `isa/aarch32/aarch32_syscall_trap.c` | `src/zero_cc/isa/tramp_asm.c` (934 lines) |
| Per-ISA text helpers | Per-ISA raw files (`x86_64*.c`, `aarch64*.c`, `aarch32*.c`, `riscv*.c`) | `isa/aarch32/aarch32_asm.c` (1,256), `isa/x86/x86_64_asm_*.c`, `isa/aarch64/aarch64_asm_*.c`, `isa/riscv/riscv_asm_*.c` |
| Parity gate | `tools/verify/emitter_diff.py` (270 lines) + `tools/verify/emitter_diff_baseline.json` (12 entries) | Compares JIT/raw AOT vs `-S` across x86-64 and cross ISAs under QEMU |

## Decision-Parity Matrix (Raw vs Text)

Status tags: **Shared** (one decision function consumed by both),
**Duplicated-agreeing** (same rule hand-maintained in both paths),
**Diverged** (different behavior or encoding decision today).

| Decision Domain | Raw Site | Text Site | Status | Notes |
|---|---|---|---|---|
| Call metadata (`IRCallMeta`) | `mc/call.c:52-53` (`ir_call_meta_collect`) | `asm_emitter.c:1046-1048` (`ir_call_meta_collect`) | **Shared** | FP slot kinds & counts come from one helper. |
| Call arg stream unpacking (`OP_CALL` + `OP_CALL_ARG`) | `mc/call.c` (`zc_call_unpack_args`) | `asm_emitter.c` (`zc_call_unpack_args`) | **Shared** | Unified in `call_conv.h` (Sprint 1617). |
| Outgoing call stack alignment & `vzeroupper` | `mc/call.c:18-48` (`zc_call_wants_vzeroupper`, `aarch64_adjust_call_stack`) | Per-ISA `emit_call_asm` (`x86_64_asm_call.c`, `aarch64_asm_call.c`, `aarch32_asm.c`) | **Duplicated-agreeing** | Stack staging and upper-YMM/ZMM clean decisions are re-derived in text call helpers. |
| Global address materialization (`OP_MOV_GLOBAL`) | `mc/scalar.c:616-650` (x86-64: `movabs` + `R_X86_64_64`) | `asm_emitter.c:944-965` (x86-64: `leaq sym(%rip)` PC32) | **Diverged** | Owned by **Joint 10**: raw emits `DT_TEXTREL` in `.so`; text fails `ld` on undefined symbols in `.so`. |
| Rodata & TLS materialization (`OP_LEA_RIP`, `OP_TLS_LEA`) | `mc/scalar.c:560, 652` | `asm_emitter.c:784, 967` | **Duplicated-agreeing** | Both emit `TPOFF32` on x86-64; TLS model choice moves to Joint 10 in Stage 2. |
| Trampoline word plans (AArch32 & RV32 records) | `tramp_stub.h` (`zero_cc_tramp_a32_group_build`, `zc_tramp_rv32_build`) | `tramp_asm.c:88-103` | **Shared** | Both emitters consume `ZeroCCTrampPlan32`. |
| Trampoline unit placement (x86-64, AArch64, RV64, RV32 generic) | `x86_64_int128_atomic.c`, `aarch64_tramp.c`, `riscv64_tramp.c` | `tramp_asm.c` | **Shared** | Unified in `isa/tramp_plan.h` (`zc_tramp_build_plan`, Sprint 1617). |
| Sanitizer & overflow traps (`OP_OVF_TRAP`, `OP_ASAN_CHECK`) | `mc/scalar.c` / `mc/control.c` | `asm_emitter.c:244-435` | **Duplicated-agreeing** | Large inline trap/report emission blocks maintained separately. |
| Constructors / destructors (`.init_array`/`.fini_array`) | `driver/elf_constructors.h` | `driver/elf_constructors.h` | **Shared** | Unified in Sprint 1474. |
| Symbol binding / visibility directives | `jit/elf_writer.c` (`ELF_STB_*`, hardcoded `STV_DEFAULT`) | `asm_emitter.c:84` (`.globl` if `!is_static`) | **Duplicated-agreeing** | Visibility gap owned by **Joint 6**. |
| Known behavioral diffs (`emitter_diff_baseline.json`) | JIT (`--run`) passes | `-S` passes | **Shared** | **0 baseline entries** (Sprint 1617 fixed `x86_64_asm_call.c` `IRCallMeta` FP-slot loading; `builtin_apply.c`, `decimal32_test.c`, `decimal64_test.c` all pass at `-O0..-O3`). |

## Sequenced Extraction Plan (After Joint 10)

Not in scope: an MCInst rewrite or unified instruction encoding. Raw direct
encoding stays as-is for JIT and own-linker speed; only **decisions** move
above the two emitters.

1. **Slice 13.1 (Gate expansion)**: Extend `tools/verify/emitter_diff.py` from
   execution-only diffs to explicit decision-coverage rows (nested stubs,
   call-arg staging, and symbol relocation kinds by binding class), and triage
   the 3 tests in `emitter_diff_baseline.json`.
2. **Slice 13.2 (Shared trampoline & call-unpack planners)**:
   - Extract one `zc_tramp_build_plan(...)` in `tramp_stub.h` (generalizing the
     existing AArch32/RV32 plan pattern to x86-64, AArch64, RV64, and RV32
     generic) so raw emitters and `tramp_asm.c` both emit straight from the
     same `ZeroCCTrampUnit[]` list.
   - Extract `zc_call_unpack_args(c, idx, ...)` shared by `mc/call.c` and
     `asm_emitter.c`.
3. ~~**Slice 13.3 (Relocation parity)**~~ (**Landed Sprint 1622**): Wire Joint 10's `ZcAddrMatClass` into
   both `mc/scalar.c` and `asm_emitter.c`, deleting the raw `movabs` vs text
   `leaq (%rip)` divergence.

## Slices 13.1 & 13.2 (Sprint 1617)

- **Zero-baseline burn-down (`x86_64_asm_call.c`)**: SysV FP register arguments
  now load from `IRCallMeta` (`OP_CALL_FPSLOT` frame slots) when `fp_count > 0`,
  matching `mc/call.c` and fixing all 12 baseline entries (`builtin_apply.c`,
  `decimal32_test.c`, `decimal64_test.c` at `-O0..-O3`; `emitter_diff_baseline.json`
  is now `{}`).
- **Shared call-arg unpacker (`call_conv.h`)**: Extracted `ZcCallArgs` and
  `zc_call_unpack_args()`, consumed by both `mc/call.c` and `asm_emitter.c`.
- **Shared multi-ISA trampoline planner (`isa/tramp_plan.h`)**: Extracted
  `ZeroCCTrampPlan` and `zc_tramp_build_plan()`, consumed by `tramp_asm.c`,
  `x86_64_int128_atomic.c`, `aarch64_tramp.c`, and `riscv64_tramp.c`.
- **Decision-coverage gate (`make test-emitter-diff`)**: Extended
  `tools/verify/emitter_diff.py` with `--decisions-only` (call/FP staging,
  nested trampoline stubs, and `-fPIC`/`-fPIE` relocation-kind parity) and
  wired `make test-emitter-diff` into `Makefile` and `tools/verify/gate_select.py`.

## Slice 13.3 (Sprint 1622)

- Text emitter (`zc_x86_emit_mov_global_asm`, `addr_mat.h`) now emits `movabsq $sym` (`R_X86_64_64`) for non-PIC x86-64 ELF, matching the raw emitter; `leaq (%rip)` remains for PIC/PIE and Darwin. `emitter_diff.py --decisions-only` gained a non-PIC row (0 failures); full `emitter_diff.py` 2242 same / 0 differ, `make test-asm` 132/132, `make test-project-diff` 36/36.
