# Joint 7: Nested-Function Contexts & Trampoline Inventory

*Sprint 1481, 2026-12-30, read at `137d63b2`. Plan:
[joint_hardening_plan.md](joint_hardening_plan.md) (Joint 7).
Design docs: [nested_function_contexts.md](nested_function_contexts.md),
[ms_abi_nested_functions.md](ms_abi_nested_functions.md).
No behavior change.*

## Current Implementation Sites

| Layer | File & Lines | Current Behavior | Gaps |
|---|---|---|---|
| Opt-in switch | `src/zero_cc/isa/x86/x86_tramp_pool.h:12-17` | `ZC_X86_TRAMP_POOL=1` enables 8-slot W^X entry pool on Linux x86-64 SysV AOT | Off by default; not exposed as a driver flag or mode-table row. |
| Parser / registration | `src/zero_cc/parser/decl_local.c:852, 1139-1176` | Tracks `tramp_pool_parse_owner`, allocates static `tramp_ctx_name` (or 8-slot pool storage), skips `is_ms_abi` and `goto_pair_count > 0`; sets `has_variadic_chain` on 32-bit ARM/RV32 variadic nested functions | Captures every earlier local even if unused; rejects `ms_abi` with captures on address-taken (`zc_lower_fn_value`); pool disabled for nonlocal goto. |
| Enclosing owner tracking | `src/zero_cc/jit/compile.c:1267-1270, 1576-1579` | Records `tramp_pool_parse_owner` during enclosing/nested parsing so owner reserves pool cell tracking and suppresses tail calls | Not wired for JIT, LTO, or PIE/shared builds. |
| Raw x86-64 emitter | `src/zero_cc/isa/x86/x86_64_int128_atomic.c:536, 687, 722` | Emits 8 immutable pool entry stubs (`x86_tramp_emit_pool_entries`) when `nf->tramp_pool_owner`, else single static `tramp_ctx_name` global | Only x86-64 SysV AOT; no `ms_abi` `r10` static chain. |
| Text emitter | `src/zero_cc/isa/tramp_asm.c:545-565, 905-925` | Mirrors x86-64 pool entries (`leaq` / cell load) and AArch32/RV32 `has_variadic_chain` tail jump; other ISAs load static `tramp_ctx_name` | No pool support for AArch64, AArch32, RV64, RV32; no `ms_abi` `r10` static chain. |
| Non-x86 raw emitters | `isa/aarch64/aarch64_tramp.c:344`, `isa/riscv/riscv64_tramp.c:39-46, 349`, `isa/aarch32/aarch32_syscall_trap.c:641-647, 826` | Single static `tramp_ctx_name` per nested body (`has_variadic_chain` tail-jumps with chain reg on AArch32/RV32) | Two simultaneous live activations overwrite the single static context global. |
| Trampoline unit planner | `src/zero_cc/isa/tramp_stub.h` | `ZERO_CC_TRAMP_MAX_UNITS = 64`; shared word plans for AArch32 VFP groups and RV32 records | Variadic composite group path remains parked. |

## Feature & Mode Coverage Matrix

| Target / Mode | Single Static Context | W^X 8-Slot Pool | `ms_abi` Captures |
|---|---|---|---|
| x86-64 SysV AOT (`-c`/`-S`/`-o`, PIE, `-shared`, `--zerocc-link`) | Supported (default, `STB_LOCAL`) | Opt-in (`ZC_X86_TRAMP_POOL=1`, `make test-nested-pool`) | Refused on address-taken |
| x86-64 SysV JIT / LTO | Supported (JIT/LTO) | Unsupported (rejected) | Refused |
| x86-64 Win64 / `ms_abi` | Captures direct-only | Unsupported | Parked (`152` Win64 matrix rows) |
| AArch64 / RV64 / AArch32 / RV32 | Supported (`has_variadic_chain` on ILP32 variadic) | Unsupported | N/A |

## Sequenced Next Slices

1. **Slice 7.1 (x86-64 smoke before surface — landed Sprint 1614)**: Gave nested function bodies and trampoline stubs `STB_LOCAL` internal linkage (`decl_local.c`, `tramp_asm.c`), enabled `ZC_X86_TRAMP_POOL=1` for `-shared` (`src/main.c`), expanded `test/abi_interop/x86_wx_callback_pool/check.sh` across static ELF, `-fPIE -pie`, `-fPIC -shared`, multi-TU identical-name nested functions, `--zerocc-link`, edge cases (`edge.c`), and unsupported-mode rejections (`setjmp`, nonlocal `goto`, JIT/LTO/PE/Mach-O/msabi/baremetal), and wired `make test-nested-pool` into `Makefile` and `tools/verify/gate_select.py`.
2. **Slice 7.2 (`ms_abi` static chain)**: Implement the `r10` static chain per `docs/ms_abi_nested_functions.md` (mirroring `has_variadic_chain`) across `decl_local.c`, `core.c`, `call.c`, `x86_64_int128_atomic.c`, and `tramp_asm.c`, unlocking the parked Win64 `compile-nest` matrix rows.
3. **Slice 7.3 (Cross-ISA W^X pools & default-on)**: Extend the 8-slot W^X pool to AArch64, RISC-V, and AArch32, then evaluate making it default-on for AOT/JIT.
