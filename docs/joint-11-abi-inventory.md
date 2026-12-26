# Joint 11 slice A: where ABI placement is decided

*Sprint 1288, 2026-12-25, read at `09dfae81`. Plan:
[joint_hardening_plan.md](joint_hardening_plan.md), Joint 11. No behavior
change.*

## Classifiers

| Classifier | Answers | Who asks |
|---|---|---|
| `ir/abi_classify.h`: `abi_classify_struct`, `zero_cc_classify_arg`/`_return` (also behind the backend `classify_arg`/`classify_return` hooks) | x86-64 eightbyte classes; size rules elsewhere | Only the sret and in-memory queries (`zero_cc_abi_type_uses_sret*`). No boundary takes register classes from it. It reads direct member tags only, so a nested all-`double` record comes out INTEGER, which those two queries never look at. |
| `ir/lowering/sysv_eightbyte.h`: `zc_struct_unit_is_fp` (on `ZeroCCType`), `zc_typeinfo_unit_is_fp` (on `TypeInfo`), `zc_sysv_sse8` | Is this x86-64 eightbyte SSE | Callers, callee entry, return, `va_arg`, x86 stubs and value consumers, each with its own size guard. Two walkers for one rule at the time of reading; Sprint 1299 put one rule over `abi_view.h`. |
| `ir/lowering/abi32.{h,c}`: `abi32_assign`, `abi32_ret`, pair rules | ILP32 placement | `abi32_assign`: `a32_vfp_call_slots.h`. `abi32_ret`: `ret_regs.h`, `complex_abi.c`. Pair rules: caller, `va_start`, `va_arg`. |
| `ir/lowering/abi_value_layout.h` | Complex, HFA, group, scalar-pair and short-vector layouts | `call.c`, `core.c`, `stmt.c`, `varargs.c`, `ret_regs.h`, `complex_abi.c`, `quad.c`. This is the closest thing to the target interface: it is per shape, so each boundary still chooses which shape to ask about. |
| `isa/tramp_stub.h`: `zero_cc_tramp_unit_is_fp`, unit counting, AArch32 and RV32 plans | Nested-function stub placement | All stub emitters. A record is integer words unless a special case says otherwise. |

## Sites by boundary

"Target branches" counts lines naming an `ISA_` constant or
`zc_target_is_32bit`. "Size tests" counts lines comparing a size with 4, 8, 16
or 32. Both are pattern counts that show where rules live, not a count of
distinct decisions.

| Boundary | Site | Lines | Target branches | Size tests |
|---|---|---|---|---|
| Caller, arguments | `ir/lowering/call.c:970-2348` | 1379 | 26 | 15 |
| Caller, call driver | `ir/lowering/call.c:2349-3842` | 1494 | 31 | 0 |
| Caller, small and vector results | `ir/lowering/call.c:797-969` | 173 | 2 | 5 |
| Callee entry | `ir/lowering/core.c:382-1305` | 924 | 29 | 6 |
| Return statement | `ir/lowering/stmt.c:1398-2757` | 1360 | 26 | 19 |
| Return registers | `ir/lowering/ret_regs.h` | 296 | 5 | 4 |
| `va_start` | `ir/lowering/varargs.c:19-308` | 290 | 19 | 3 |
| `va_arg` | `ir/lowering/varargs.c:309-1197` | 889 | 16 | 10 |
| Stubs, plan | `isa/tramp_stub.h` | 577 | 5 | 5 |
| Stubs, x86-64 | `isa/tramp_asm.c` | 663 | 24 | 5 |
| Stubs, AArch64 | `isa/aarch64/aarch64_tramp.c` | 349 | 0 | 4 |
| Stubs, RISC-V 64 | `isa/riscv/riscv64_tramp.c` | 353 | 2 | 0 |
| Value consumers | `ir/lowering/internal.h:600-900` | 301 | 10 | 2 |

Not covered by this table: `ir/lowering/mc/call.c` (FP slot placement for the
machine-code route), the text emitters (`ir/asm_emitter.c`,
`isa/aarch32/aarch32_asm.c`), and the other stub emitters
(`isa/x86/x86_64_int128_atomic.c`, `isa/aarch32/aarch32_syscall_trap.c`).
Slices D to G read them when their target moves.

## Cohesion and coupling

| Area | Cohesion | Coupling |
|---|---|---|
| Caller | Low. Argument classification, temporaries and register assignment are interleaved in one file over 3,800 lines. | Shares cursor conventions with callee entry by agreement only. |
| Callee entry | Low. One block of `zero_cc_lower_ast` handles every target and shape in sequence. | Mirrors the caller's rules by hand. |
| Return | Medium. `ret_regs.h` and `abi_value_layout.h` hold part of it; `stmt.c` still branches on shape. | The caller's result capture and `ast_expr_is_struct_addr` re-derive the same thresholds. |
| `va_start` / `va_arg` | Medium for ILP32 (shared pair rules), low for the named-argument cursor, which recounts the signature. | Must agree with both caller and callee entry. |
| Stubs | Low for records. | Parallel unit counting, so a rule added to lowering does not reach them. |

## Is the struct-value representation inseparable?

No, as far as this reading shows. The classifier can say where a value goes
without changing whether lowering holds a record as a word or an address.
The one tie is at call results: `ast_expr_is_struct_addr` decides that a call
result is an address from its own thresholds, so it has to ask the classifier
that question. That is a query, not a new representation. The threshold that
is about representation (`zc_struct_value_max`) stays out of scope. Slice C
tests this claim first, on return paths.

## Silent wrong results found while reading

The stubs treat records as integer words. A probe of nested functions called
through a pointer, against GCC on x86-64:

| Record parameter | x86-64 | AArch64 | RISC-V 64 | AArch32 |
|---|---|---|---|---|
| `{double, double}` | right | right | wrong | right |
| `{float, float, float}` | right | right | wrong | right |
| `{double, long}` | right | wrong | wrong | right |
| `{float, float}` | right | right | wrong | right |

Direct calls of the same functions are right on those four targets. RV32 was
not probed. Under the plan's bugs-first rule these get their own sprint ahead
of the extraction, and they become rows of the slice B matrix. The other open
seed cases are listed in the plan.

## Sprint 1289: first fixes

The rows above are fixed for the stubs: each word of a two-word record now
comes from its own entry register, and `test/isa_qemu/184_nested_record_params.c`
covers it, including RV32. RV64 records with float members passed to a stub are
still wrong, because the stubs do not classify them for the FP bank.

The statement that direct calls are right covered only the probed shapes. On
AArch64 a 16-byte record or `__int128` starting at x7 was split between x7 and the stack,
which breaks calls to and from GCC. Caller, callee entry, `va_start` and the
stub now move it to the stack. Check it with
`python3 tools/verify/rv64_float_abi.py --aarch64 --gcc <aarch64 gcc> --qemu qemu-aarch64-static`.
Sprint 1290 added the AAPCS64 even-register rule for `__int128` and records with
a 16-byte-aligned member, in `ir/lowering/a64_pair.h`, used by caller, callee
entry, `va_start`, `va_arg` and the stub. It is the first shared query for the
AArch64 extraction.
