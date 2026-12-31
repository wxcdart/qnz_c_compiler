# Joint 14: Optimizer Memory/Trap & Strict-FP Contracts Inventory

*Sprint 1488, 2026-12-30, probed at `137d63b2`. Plan:
[joint_hardening_plan.md](joint_hardening_plan.md) (Joint 14).
No behavior change.*

## Probe Evidence (2026-12-30, gcc-15 -O2 oracle, AOT + JIT -O0..-O3)

A 30-case differential probe across scalar FP, vector reductions, LICM, DSE,
alias analysis, IVSR, loop fusion, SLP, branchless, and `setjmp` confirmed
two silent/crashing `-O2`/`-O3` bug classes (both pass at `-O0`/`-O1` and on
`gcc-15 -O2`, and fail at `-O2`/`-O3` in both AOT and JIT):

| Finding | Reproducer | `-O0`/`-O1` & `gcc-15 -O2` | ZeroCC `-O2`/`-O3` (AOT & JIT) | Root Cause |
|---|---|---|---|---|
| LICM speculative store promotion on 0-trip loop | `for (int i = 0; i < n; i++) *p = 99;` with `(NULL, 0)` | exit `0` | **`SIGSEGV` (`rc=-11`)** | `opt_licm_store_hoist` (`src/zero_cc/opt/opt_loop.c:1033`) emits an unconditional preheader load `accum = *p` and exit store `*p = accum` without proving non-zero trip count or safe dereferenceability. |
| LICM speculative store promotion on conditional store | `for (int i = 0; i < n; i++) if (flag) *p = 99;` with `(NULL, 4, 0)` | exit `0` | **`SIGSEGV` (`rc=-11`)** | `opt_licm_store_hoist` does not verify that the store executes unconditionally on every loop iteration; also introduces C11 data races on writable shared memory. |
| Auto-vectorized FP reduction reassociation without `-ffast-math` | `float sumf(const float *a, int n)` on `{1e8f, -1e8f, 1.0f, ...}` (32 elems) | `30.0` (`0x41f00000`) | **`16.0` (`0x41800000`)** | `vec_analyze.c` admits `is_reduction_fp` at default `-O2`/`-O3`, splitting sequential IEEE-754 additions across parallel SIMD lanes. |
| Auto-vectorized FP reduction signed-zero loss | `float s = -0.0f; for (int i = 0; i < 16; i++) s += a[i];` on `-0.0f`s | `-0.0f` (`0x80000000`) | **`+0.0f` (`0x00000000`)** | `vec_transform.c:347-359` seeds the vector accumulator with `OP_VXORPS` (`+0.0f`), and `+0.0f + (-0.0f) == +0.0f`. |
| Auto-vectorized unknown-alias (`rel == 0`) overlapping pointers | `for (int i = 0; i < n; i++) dst[i] = src[i] * 2;` and `dst[i] = a[i] + b[i]` with `dst == src + 1` | `1 32 65536` / `1.0 6.0 17.0` | **`1 16 32` / `1.0 3.0 2.0`** | `vec_analyze.c` only emitted runtime alias guards for `has_runtime_splat \|\| mixed_width` with `rt_bound`; all other `rel == 0` non-`restrict` loops (and multi-store WAW pairs) fell through vectorized without a guard (fixed in Sprint 1491). |

## Optimizer Pass Contract Map (`src/zero_cc/opt/opt_pass.c`)

| Pass Group | Files | Memory / Trap / FP Contract Status |
|---|---|---|
| Local promotion / mem2reg / SROA | `opt_promote_locals.c`, `opt_mem2reg.c`, `opt_mem2reg_join.c`, `opt_escape.c` | Clean in probe (`opt_diamond_alias_mem2reg`, `opt_setjmp_volatile_local`, `opt_dse_escaped_ptr_call`). |
| Constant fold / peephole / SCCP / CSE / GVN / copy-prop | `opt_constant_fold.c`, `opt_peephole.c`, `opt_sccp.c`, `opt_cse.c`, `opt_gvn.c`, `opt_copy_prop.c`, `opt_extend.c` | Hardened `opt_gvn.c` (Sprint 1500): fixed `opt_gvn_pre` stale-index overwrite after `ir_insert_at` and critical-edge hoisting; enforced `flags_out == 0xFF`, `width`/`imm64` matching, `OP_OVF_TRAP` exclusion, hash verification + redef invalidation in local GVN, and stack-slot invalidation on `restrict` stores. |
| DCE / ADCE / DSE | `opt_dce.c`, `opt_adce.c`, `opt_dse.c` | Clean in probe: preserves escaped-pointer stores before calls, partial-width overlapping stores (`u32` then `u16`), and `volatile` stores. |
| LICM & store hoisting | `opt_loop.c` (`opt_licm`, `opt_licm_store_hoist`) | Load/div zero-trip guards and Sprint 1408 alias checks pass; `opt_licm_store_hoist` must-execute & non-zero-trip trap safety enforced (Sprint 1489). |
| Loop transforms | `opt_loop_unswitch.c`, `opt_loop_idiom.c`, `opt_loop_delete.c`, `opt_ivsr.c`, `opt_loop_fusion.c`, `opt_loop_collapse.c`, `opt_loop_unroll.c`, `opt_branchless.c` | Hardened `opt_loop_fusion.c` (Sprint 1491: exact `+1` step, matching init/cond/bound, pure setup, alias-query WAW/WAR/RAW disjointness); hardened `opt_loop_delete.c` (multi-exit, vector/volatile load, overlapping stack slots), `opt_loop_unswitch.c` (pure preheader seq, atomic/fence/trap), and `opt_branchless.c` (volatile/atomic/non-integer slot rejection) in Sprint 1500. |
| Auto-vectorizer & SLP | `simd/vectorize/vec_analyze.c`, `vec_ops.c`, `vec_transform.c`, `vec_alias.c`, `simd/slp/opt_slp.c` | Strict IEEE-754 FP reduction refusal (Sprint 1490) + generalized multi-pair/constant-trip runtime alias guards and refusal of unguardable `rel == 0` and store-store overlap pairs (Sprint 1491) + `opt_slp.c` barrier-free span, load/store alias safety, and load-only broadcast guard (Sprint 1500). |

## Joint 14 Contract & Gate

1. **No speculative memory access or trap**: No optimizer pass may introduce a load or store to an address that would not have been accessed on the original execution path (0-trip loops, conditional branches, read-only/NULL pointers).
2. **Strict IEEE-754 by default**: At `-O0..-O3` without an explicit fast-math flag, no pass may reassociate floating-point reductions or discard `-0.0` sign bits / NaN semantics.
3. **Alias soundness**: No loop vectorizer, SLP vectorizer, or loop fusion pass may reorder or chunk memory accesses with unknown aliasing without either proving disjointness or emitting a runtime overlap guard to a scalar fallback clone.
4. **Differential gate in CI**: `make test-opt-contracts` (`tools/verify/opt_contracts_diff.py`, wired into `Makefile`, `tools/verify/gate_select.py`, and `.github/workflows/ci.yml` in Sprint 1501) compiles and runs the optimizer-contract & strict-FP corpus against `gcc-15 -O2` across ZeroCC `-O0..-O3` (both AOT and JIT) and fails on any mismatch or crash.

## Sequenced Slices

1. **Sprint 1488**: Inventory and plan docs (`docs/joint-14-optimizer-contracts-inventory.md`, `docs/joint_hardening_plan.md`, OKF) — done.
2. **Sprint 1489**: Fix `opt_licm_store_hoist` must-execute & non-zero-trip safety (`src/zero_cc/opt/opt_loop.c`, `test/jit/opt_licm_store_hoist_safety.c`) — done.
3. **Sprint 1490**: Gate non-associative FP reductions in `src/zero_cc/simd/vectorize/vec_analyze.c`, add `test/jit/opt_vec_fp_strict.c`, and land `tools/verify/opt_contracts_diff.py` — done.
4. **Sprint 1491**: Enforce runtime alias guards or refusal for all `rel == 0` load/store and store/store pairs in `opt_vectorize` (`vec_alias.c`/`vec_analyze.c`/`vec_ops.c`/`vec_transform.c`) and harden `opt_loop_fusion.c` dependence/shape checks (`test/jit/opt_vec_alias_overlap.c`, `tools/verify/opt_contracts_diff.py`) — done.
5. **Sprint 1500**: Phase-2 pass hardening across `opt_slp.c`, `opt_gvn.c`, `opt_loop_delete.c`, `opt_loop_unswitch.c`, and `opt_branchless.c` (`test/jit/opt_passes_contract_safety.c`, `tools/verify/opt_contracts_diff.py`) — done.
6. **Sprint 1501**: Wire `make test-opt-contracts` into `Makefile`, `tools/verify/gate_select.py`, `.github/workflows/ci.yml`, and docs/OKF — **Joint 14 closed**.
