---
type: Architecture
title: ZeroCC Compilation Pipeline & Two-Pass Architecture
description: End-to-end compilation pipeline from C source through AST arena, semantic analysis, two-pass IR, optimization passes, and JIT/AOT code generation.
resource: architecture/pipeline
tags: [architecture, pipeline, ast, ir, jit, aot]
timestamp: 2027-01-02T12:58:07Z
generated: antigravity-agent
verified: engineering-lead
status: active
---

# ZeroCC Compilation Pipeline & Two-Pass Architecture

C99/C11/C23 through one pipeline: **JIT** (`--run`) and **AOT** (`-S`, `-c`, `-o`).

## Pipeline stages

| # | Stage | Where | Notes |
| --- | --- | --- | --- |
| 1 | Lexer/preprocessor | `src/zero_cc/lexer/`, `core/` | `#include/#embed/#define/#if` (`cpp_expr.h`), virtual headers, `#pragma pack`/diagnostic (`pragma_state.c`). Expansion+dispatch `preprocessor.c` (`preprocessor_va_opt.h` for C23 `__VA_OPT__`); include/embed/dependency (`-MMD/-MF/-MT`)/pragma/`#if` eval/`#define` capture `preprocessor_directives.c` |
| 2 | Parser/AST arena | `src/zero_cc/parser/` | `ZeroCCASTArena` indexed by `ASTRef` (`uint32_t`) |
| 3 | Semantic analysis | `src/zero_cc/semantic/` | annotates `TypeInfo *` |
| 4 | AST→IR lowering | `src/zero_cc/ir/lowering/**/*.c` | linear `Instr` buffer (`IRArena`); aggregate value-representation inventory (Joint 12): `docs/joint-12-value-repr-inventory.md` |
| 5 | Optimization | `src/zero_cc/opt/opt_*.c` | via `opt_pass.c`, before regalloc |
| 6 | Live intervals/regalloc | `ir/live_range.h`, `ir/regalloc.h` | linear scan; ranges extend across backedges |
| 7 | Backend emission | `ir/lowering/mc/mc.c`, `ir/asm_emitter.c`, `isa/` | JIT machine code or AOT asm/ELF |

### 1–2. Preprocessor and parser

- `#warning` (C23 6.9.1, 133): `file:line: warning: #warning "text"` (raw text, splices merged); `#pragma GCC diagnostic` `-Wcpp/-Werror` suppress/escalate via `include_error` (only failure channel); inactive `#if` silent. `#error` (134, previously silently skipped): same channel, fails build.
- Parser files: declarations (`definitions.h`, `decl_struct.{h,c}`, `decl_enum.h`, `decl_local.c`), types (`type_parser.h`), statements (`ast_stmt.h`), const exprs (`const_eval.c`), C23 `constexpr` CTFE (`ctfe.c`), initializers (`init_common.c`), expressions (`ast_expr.c`). Sprint 114 converted `const_eval.h`/`init_common.h`/`ast_expr.h` monoliths to `.c` TUs + thin headers (one linked copy, not per-TU static-inline).
- Prototypes/symbol tables → `ZeroCCCompiler` (`jit/compile.c`, `jit/compile_unit.c`, `jit/const_ptr_eval.h`). Globals `c->global_vars` + name hash `c->g_name_hash` are compiler-instance owned (77).

### 3. Semantic analysis

- Live pass `sem_analyze_ref` per function body (from `zero_cc_compile_function`, `jit/compile.h`, after prior functions registered globally); diagnostics set `had_error`, stop compilation. Standalone `semantic_analyze()`/`DiagBuf` facade tested by `test/semantic/semantic_facade_test.c`.
- Enforced constraints (negative tests in `test/semantic/`): **6.7.5.3p6** arg count vs prototype (variadic ≥ named; `TypeInfo.function.is_prototype`/`ZeroCCFunction.has_prototype` distinguish `(void)` from unconstrained `()`/implicit); **6.8.4.3p1** goto label in enclosing function (pre-collected, forward ok); **6.5.2.1p3** struct/union member exists (was silent `int`@0); **6.8p10** truncated block reports `expected '}'`.
- "Did you mean" (`semantic/diagnostics.c`): candidates = scope chain (`scope_chain_names`) / field table; `diag_levenshtein` early-exit 3, qualify distance ≤2 and ≤`max(1,name_len/2)`, unique best only. `test/semantic/did_you_mean_test.c`.
- Walkers tag-aware: `aux.step/aux.alt` only on `NODE_FOR`/`NODE_IF`/`NODE_TERNARY`; elsewhere they alias `s.str/int_val` (goto name length in `aux.step`). Idiom: `zero_cc_ast_addr_of_param_impl`, `sem_collect_labels_impl`.
- Registration efficiency: `scope_lookup_current()` before `zero_cc_type_to_typeinfo`+`type_function` in function/global loops (`jit/compile.h`) — was O(n²); `memclr.c` (2048 statics) >5s→~2s JIT -O1+. Verified torture 0 regressions, test-opt 120/120 (historical counts).
- See [Frontend](./frontend-and-types.md).

### Nested functions / trampolines (GNU extension)

Accepted JIT x86-64 originally, now all 5 ISAs JIT+AOT. Parser registers signature in `c->functions`, saves body token range, skips body; after enclosing function lowered, body re-parsed/lowered/emitted as separate function in same text (`jit/compile.h`, `parser/decl_local.h`).

| Phase | Mechanism |
| --- | --- |
| 2 capture | enclosing locals = hidden leading params (captured_0..N, user_params) |
| 3a/3b by-ref | scalar ≤8 captures pointer-routed: hidden `T*`, call passes `zc_sym_addr` (multi-level mirror: pointer value, not slot addr); param `is_capture_mirror`, retyped to pointee (else `i++` steps by 4); accesses via `zc_sym_load/store/addr` (pointee width). Mirror-local model replaced: `&capture` must alias body variable |
| 3a-2 VLA dims | `int foo(char a[2][++N])`: non-const dims recorded both parser paths; pointee from inner dims, decay outermost only (`char a[2][N]` = `char(*)[N]`, `sizeof(a[0])=N`). 8B `vla_slot_off` runtime slot; param dims evaluated at entry (nested cloned to `param_dim_arena`, after mirror-in so `++N` on captures correct), innermost stored; `sizeof(expr)` loads slot (`NODE_VLA_SLOT`), `sizeof(type)` static |
| 3b trampolines | capturing fn: context object `__zf<N>_<name>_ctx` (32B/capture, filled at address-taking `zc_lower_fn_value`: by-ref/multi-level pointer, by-value words, >32B address) + stub with user signature rebuilding ABI stream (8B units/class, GPR/XMM slots, >16B sret first, 16B alignment) then `call` real fn. x86 encodings: `movaps`= `0F 28 /r`, `movabs r10`=`4D BA`, `push r/m64`=`FF /6`, stack args `[rbp+16+8m]` |
| 97/189 cross-ISA | stubs x86-64, AArch64, AArch32, RV64, RV32 (`isa/tramp_stub.h` unit model); `test/isa_qemu/15_nested_tramp.c` 80/80 (historical) |
| 99 nonlocal goto | hidden `(fp, sp-snapshot)` pair per ancestor (outermost first, after captures, before user params, `__nlgbp_i/__nlbsp_i`); `OP_NONLOCAL_GOTO` restores pair, jumps; FP snapshot/restore at landings, label offset recorded before restore. Computed goto to ancestor unsupported (GCC also rejects; frame-window scan reverted) |
| 100 | VLA-struct by-value (2-GPR pointer+size, [ABI](./abi-sysv-x86_64.md)) + 2-unit trampoline: `compile/nested-1.c` passes; all 11 former trampoline-target tests run |

Invariants (each from a miscompile):

- mem2reg off for nested (`has_capture_mirror`) and enclosing with by-ref captures (stable frame slots); param promotion off with capture mirror (`zero_cc_fn_has_capture_mirror`; all-capture fn `local_count==param_count` would leave pointer in vreg, `20030501-1.c`). Semantic scope registers captures with pointee type.
- Reset nested local table before re-parse (decl nodes bake `c->local_count` in `aux.step`); reset `c->current_stack_frame` before `zero_cc_add_local`; re-parsed body gets `sem_collect_labels`+`sem_analyze_ref` fresh param scope; `zero_cc_lower_ast` identity from `pending_lowering_fn_idx`; copy `fc->is_variadic`.
- Collisions: unique mangled `nested_sym_name=__zf<idx>_<name>`; resolve via enclosing chain (`zero_cc_resolve_callee`, innermost wins); name sites (AOT writer `main.c`, JIT patcher `execution.h`, x86-64/RISC-V JIT emitters) map back via `zero_cc_find_function_by_symbol`.
- Deferred loop must not restore/truncate `function_count` (discards inner nested fns `baz→nested→nested2` and stub record; `20061220-1`). Multi-level by-ref capture param renamed `__zc_cap<N>_<i>` (`enc_byref_captures`) so mirror owns source name. Global registration uses user-param prototype only, never `nf->param_count` with captures (`nestfunc-3.c`).

### 4–7. Lowering, opt, regalloc, emission

- IR: 545-opcode `Instr` (count checked `make test-opcode-table`; recheck before citing — registry grows). Call args/inline-asm operands in-stream `OP_CALL_ARG/OP_ASM_ARG/OP_ASM_LABEL` (side tables removed 151c/154).
- Lowering TUs: `core.c` frame/param saves, `stmt.c` blocks/decls/returns/asm, `ctrl.c` control flow, `expr.c`, `lvalue.c`, `call.c` ABI, `builtins/builtins.c` (+ SIMD vendor intrinsics per-family in `simd/builtins/ast_lowering_simd_{avx512vl,avx512,generic,common}.c` behind `g_simd_builtin_handlers`), `builtins/helpers.c`, `varargs.c`, `assign/assign.c`, `bitfield.c`, `binop.c`, `unop.c`, `cast.c`, `mc/mc.c`, `mc/call.c`, `asm_emitter.c`; coordinated `lowering/internal.h`, `asm_emitter.h`. See [IR & regalloc](./ir-and-regalloc.md).
- Opt passes/CFG (`cfg.{c,h}`) operate on explicit `ZeroCCCompiler *c`, no `g_compiler` TLS. See [Optimization](./optimization-passes.md).
- JIT: machine code → `CodeBuffer`, patch relocs/calls, map `PROT_READ|PROT_EXEC` (W^X), run `main`. AOT: `.s` via `*_asm.c` hooks or `.o` ELF + link. Driver `compile_and_link` stages over `ZcLinkPipeline` (`pipeline_init→compile_inputs→resolve_target→link_zerocc|link_system`); PE/Mach-O fat/Mach-O dispatched first to `link_pe_executable/link_fat_binary/link_macho_binary`. Driver mode selection, conflict validation, and W^X pool eligibility live in `driver/driver_mode_table.h` (`zc_driver_mode_validate`, `zc_driver_mode_select`, `zc_driver_mode_allows_wx_tramp_pool`), gated by `make test-driver-matrix` (`tools/verify/driver_mode_matrix.py --levels 0 1 2 3`). See [Backends](./isa-backends.md).

## Key source files

| Subsystem | Primary files |
| --- | --- |
| CLI/driver | `src/main.c`, `driver/link_pipeline.{c,h}` (325), `driver/driver_opts.h`, `driver/driver_asm.h`, `core/multi_tu.h`, `core/lto.h`, `jit/execution.h` |
| Preprocessor | `core/preprocessor.{h,c}`, `core/preprocessor_directives.c`, `core/virtual_headers.h`, `core/cpp_expr.h` |
| Types/symbols | `types/type_system.h`, `types/symbol_mgmt.h`, `jit/type_info.h` |
| Parser | `parser/definitions.h`, `decl_struct.{h,c}`, `decl_enum.h`, `const_eval.c`, `ctfe.c`, `type_parser.h`, `ast_stmt.h`, `decl_local.c`, `ast_expr.c`, `init_common.c` |
| Compilation unit | `jit/compile_unit.{h,c}`, `jit/compile.c`, `jit/const_ptr_eval.h` |
| Semantic | `semantic/visitor.c`, `expr.c`, `promote.c` |
| IR/lowering/regalloc | `ir/ir.h`, `ir/lowering/{core,stmt,ctrl,expr,lvalue,call,varargs,bitfield,binop,unop,cast}.c`, `builtins/{builtins,helpers}.c`, `assign/assign.c`, `ir/regalloc.h` |
| Optimizations | `opt/opt_pass.c`, `opt/opt_mem2reg.c`, `opt/opt_loop.c`, `simd/vectorize/opt_vectorize.c`, `core/lto.h` |
| Codegen/backends | `ir/lowering/mc/{mc,call}.c`, `ir/asm_emitter.c`, `isa/backend_registry.c`, `isa/x86/{x86_64.c,x86_64_int128_atomic.c,x86_64_common.h,x86_64_asm.c}`, `isa/aarch64/{aarch64.c,aarch64_asm.c}`, `isa/riscv/{riscv64.c,riscv32.c,riscv_common.h,riscv_asm.c}` |

(All paths under `src/zero_cc/` unless shown.)

## Neighborhoods, joints, and the Windows target

Neighborhoods are the cohesive subsystems (frontend/types, lowering/IR,
optimizer, ISA backends, object writing/linking, `zero_rt`, driver);
joints are the decisions re-derived across their boundaries, tracked in
the [joint-hardening plan](../joint_hardening_plan.md). Target platforms
are neighborhoods, not joints: Windows is the MinGW-w64 + UCRT target
neighborhood ([windows.md](../windows.md), Sprint 1324, executable-first,
LLP64/UCRT routing Sprints 1583–1586, native unwind execution proven in
CI for the Sprint 917 harness shapes, wider execution unproven), with
its seams as rows in Joints 4/8/10/11; Darwin is the same shape
([darwin.md](../darwin.md), Sprints 1593–1597/1612/1620, evidence
structural/foreign-loader, Sprint 1608 native CI smoke run unobserved,
arm64 native unproven). ABI placement reads the canonical type view
(`ir/lowering/abi_view.h`, Sprint 1299) over both type representations;
Joint 11 per-target adoption state is in the joint-hardening plan, not
restated here; the Joint 9 queue landed 2026-12-27/28, Joint 10 PIC
classification is complete through own-linker `ET_DYN` plus AArch32
Joint 10.5, Joint 12's record representation is decided in
`ir/lowering/record_repr.h`, Joint 13 emitter-parity Slices 13.1–13.3
and the Joint 7 W^X pool smoke have landed, and Joint 15 soft float
covers RV32 (including no-M and `_Complex`), ARM/Thumb and the
Cortex-M0 Thumb-1 backend (Sprints 1637–1649).

## Related Concepts
- Return to [Root Index](./index.md)
- See [Frontend, Type System & Semantic Analysis](./frontend-and-types.md)
- See [Two-Pass IR & Register Allocation](./ir-and-regalloc.md)
- See [System V AMD64 ABI & Struct Calling Conventions](./abi-sysv-x86_64.md)
