---
type: Concept
title: Optimization Passes & Safety Invariants
description: Active IR optimization pipeline (Constant Folding, CopyProp, CSE, GVN, DCE, Mem2Reg, LICM, Auto-Vectorization, and SLP) and their correctness invariants.
resource: middleend/optimization-passes
tags: [optimizations, mem2reg, licm, vectorization, slp, gvn, cse, dce]
timestamp: 2026-12-06T08:58:38Z
generated: antigravity-agent
verified: engineering-lead
status: active
---

# Optimization Passes & Safety Invariants

Optimization passes are registered in `src/zero_cc/opt/opt_pass.c` (`g_opt_passes`) and execute sequentially over `ZeroCCCompiler`'s `IRArena`.

IR-op properties are declared once in `src/zero_cc/ir/ir.h` (`ir_op_flags()` / `ir_op_has_flags()`): each opcode carries a property bitmask (basic/extended memory writes, memory reads, calls, atomics, barriers, traps, control flow, stack/frame ops, flag writes), and DCE, ADCE, LICM, loop deletion, loop unrolling and mem2reg compose the exact mask they need from these flags (`opt_mem2reg.c`'s `instr_invalidates_slots` includes `IR_OPF_VL_MASK_STORE`, and `src/zero_cc/simd/slp/opt_slp.c`'s `is_bb_boundary` includes `OP_V128_MASK_STORE`/`OP_V256_MASK_STORE`). Adding an IR op now assigns its properties in one place; the previous per-pass switch lists let a missing entry miscompile only at `-O2` (e.g. DCE deleting the AVX-512VL mask stores before they were registered there).

## Active Optimization Pipeline

1. **Constant Folding (`opt_constant_fold.c`)**
   - Evaluates constant binary/unary operations at compile time and replaces instructions with `OP_MOV_IMM`.
   - **DIV/MOD signedness from the shared tag reader (Sprint 119, Slice 2)**: the folded `is_unsigned` comes from `zc_div_is_unsigned` — the same source of truth the emitters use (present UAC mark wins; dest tag only when the mark is silent and width ≥ 4), so a folded constant and the emitted op can never disagree on signedness.
2. **Copy Propagation (`opt_copy_prop.c`)**
   - Propagates `OP_MOV_REG` and constant definitions across basic blocks, invalidating mappings at labels and redefinitions.
   - **Generic definition rule (Sprint 39)**: `instr_defines_temp` treats **any instruction with `temp_dest != TEMP_NONE`** as a definition (matching DCE's liveness convention), with `OP_CALL`/`OP_CALL_INDIRECT` excluded (their `temp_dest` is not a temp ID since C2b). The previous explicit opcode list missed the in-place ops (`OP_ADD_IMM`, `OP_SUB_INC`, `OP_INC`, `OP_DEC`, `OP_SEXT*`, `OP_ZEXT*`, `OP_LEA`, …), so an in-place redefine of a copy-mapped temp was not invalidated and later uses were replaced with the stale copy source (e.g. `t2 = t; t2 = t2 - 1; r = ~t2` miscompiled as `r = ~t`). Latent before Sprint 39 because lowering only ever emitted 3-operand forms for `x += c`; the branchless-select pass was the first emitter of in-place `SUB_INC` on a copied temp and exposed it.
3. **Common Subexpression Elimination (`opt_cse.c`)**
   - Eliminates redundant pure expressions within basic blocks while respecting flag-setting instructions (`REG_FLAGS`).
4. **Global Value Numbering (`opt_gvn.c`)**
   - Block-scoped hash-based value numbering: duplicate numberable expressions (`ADD/SUB/MUL/AND/OR/XOR/SHL/SHR/NEG/NOT/MOV_REG/MOV_IMM`) in a block are replaced with copies of the first occurrence; the value table resets at every `OP_LABEL`.
   - **Dominator-Tree Scoped Value Numbering (Sprint 226)**: Builds dominator trees (`opt_gvn_dom_tree`) from `cfg->idom`. Value numbers are inherited along dominator tree ancestor paths, allowing expressions computed in dominating blocks to be eliminated in dominated blocks.
   - **Diamond Hoisting (Sprint 226)**: `opt_gvn_diamond_hoist` detects if-then-else diamond structures where both branches compute identical pure expressions, hoisting the computation to the branch predecessor.
   - **Partial Redundancy Elimination (Sprint 226)**: `opt_gvn_pre` identifies expressions available on some predecessor paths, materializing them along non-computing paths to make the expression fully redundant and hoistable into a register copy.
   - A second scan does **restrict-aware redundant-load elimination / store-to-load forwarding** (`opt_restrict_memory_forward`): loads are keyed on (width, canonical address temp); loads from the same unmodified stack slot share a canonical temp; untagged stores clobber all pending entries, `restrict`-grouped stores only their own group; a 64-bit store forwards its value to later 64-bit loads of the same address.
   - **Implicit x87 state is an optimization barrier**: the appended `OP_FLD_M64REAL`, `OP_FSTP_M64REAL`, and `OP_FSTP_M80REAL` operations access frame memory and push/pop the implicit x87 stack. DCE/ADCE must retain them even without a virtual destination; GVN memory forwarding, LICM, loop fusion, and loop unrolling must not move, merge, or discard them. Otherwise `-O2/-O3` can delete the long-double ABI conversion/capture while leaving the external call in place.
   - **O(1) block reset (Sprint 38)**: the canonical-temp table (`g_canon`, full 16-bit temp-id space) uses **generation stamps** — `mf_reset()` bumps a generation counter instead of rewriting all 65536 slots (the rewrite ran at *every* block boundary — 447× per large function — and measured ~60 ms per function of the ~65 ms GVN total; now ~2.3 ms total per function at `-O2/-O3` on `synth_large.c`).
5. **Whole-Program Interprocedural Dead Function & Global Data Stripping (IPO) (`jit/compile_unit.c`, Sprint 228)**
   - Deferral and Reachability Analysis: Static function lowering is deferred at `-O2`/`-O3` into `tu_ast_arena`. At the end of compilation, `zero_cc_ipo_strip_dead_code` seeds a root set from exported symbols, entry points, address-taken functions (`fn->is_addr_taken`), named sections, and TLS/opaque assembly.
   - Demand-Driven Lowering: Reachable functions are popped from a worklist and lowered on demand; emitted relocations (`c->relocs`) and IR instructions (`OP_CALL`, `OP_MOV_GLOBAL`, `OP_TLS_LEA`) are scanned to discover newly reached symbols.
   - Dead Elimination: Unreached static functions and static global variables are marked `lto_eliminated = true`, omitting them from `.text`, `.data`, `.bss`, and symbol tables. Functions completely inlined at every call site with no address taken are completely stripped.
6. **Small Function Inlining & Devirtualization (`ast_lowering_call.c` / `ast_lowering_expr.c` / `jit/compile.c`)**
   - Automatically inlines static and `inline` leaf/helper functions at `-O2`/`-O3` (and LTO mode at `-O1`+), up to recursion depth 4 (Sprint 225).
   - AST node count budget expanded from 35 to 60 (and up to 100 for `-O3` or explicit `inline`, Sprint 225).
   - Candidate function bodies are cloned from function-local AST arenas into TU-level `tu_ast_arena`.
   - At call sites, argument expressions are evaluated to temporaries, bound to parameter identifiers, and the inlined body is lowered directly into caller IR, routing returns to destination temporaries without call instruction or stack frame overhead.
   - **Scalar Floating-Point Inlining (Sprint 225)**: Supports `float` and `double` parameters and returns. Arguments undergo automatic int-to-float (`cvtsi2sd`) or float-to-int (`cvttsd2si`) conversions if signature demands it; parameter substitution tracks `param_is_float[p]` to set `c->last_expr_is_float = 1`, and inlined return materialization emits `ir_emit_fmov` (XMM registers).
   - **Cross-TU and Higher-Order Devirtualization (Sprint 225)**:
     - Unwraps address-of and dereference unary chains on callees (`(&foo)(...)`, `(*foo)(...)`) into direct calls.
     - Tracks target function names for local function pointer variables (`sym->fn_target_name[128]`) across declarations and assignments.
     - Devirtualizes global function pointers (`gv->init_fn_target[128]`) via data reloc kind 3 entries.
     - Tracks function pointer targets passed into inlined higher-order functions (`param_fn_target[8]`). Calls through inlined parameters (e.g. `fn(x)` in `apply(square, 5)`) devirtualize to the concrete function (`square(5)`) and immediately inline within the same pass.
   - Subsequent passes (`mem2reg`, `licm`, `copy_prop`, `dce`) optimize seamlessly across the inlined boundary.
   - **Caller-Local Shadowing Invariant (Sprint 128)**: In `ast_lowering_call.c`, `c->local_lookup_bound` is cleared to `0` upon entering the inlined callee context (and restored upon exit). This ensures that identifier and member lookups (`zero_cc_find_local`) in the inlined body cannot accidentally bind to caller stack variables that share a parameter or local name (e.g. `sqlite3VdbeExec(Vdbe *p)` calling inlined `sqlite3VdbeCursorRestore(VdbeCursor *p)` accessing `p->uc.pCursor`).
   - **Result-Temp Definition Invariant (Sprint 153)**: `inline_res_temp` is returned as the call expression's value and read by expression contexts EVEN FOR VOID CALLEES (a ternary MOVs each arm's value into its result temp: `x ? f1() : f1()`), so it must be **defined on every path reaching the inline exit label** — the invariant the non-inlined path upholds by emitting `MOV res = VREG_0` after the `CALL` in all cases. Two materialization sites provide it, both `MOV …, VREG_0` (unspecified value, exactly matching the non-inlined case): the **fallthrough** (between the lowered body and the exit label — a body that can fall off the end without executing a `return`, a `noreturn` body or a missing return, both UB but accepted, never fires the inlined-REDIRECT: c-torture `compile/pr37913` `int i = bar();` for a noreturn `bar`, plus `compile/20080613-1`, `execute/20001124-1`) and the **inlined void return** (`lower_stmt_return` emits it before the jump to the exit label, which would otherwise skip the fallthrough: `compile/pr39394`, `x ? f1() : f1()` with inline void bodies, -O2 — "untracked temp 20 in function 'f2'"). Without both, the `opt_temp_renumber` untracked-temp backstop rejects the function. The materializations are dead code when every path returns a value.
   - **Sprint 35 Phase 1 audit — conservative candidate filters**: the call-site expander re-lowers the body in the CALLER's context, where the callee's parse-time state is unavailable or collides. `jit/compile.h` therefore rejects candidates whose signature or body has any of: **float/double param or return** (param substitution forces `last_expr_is_float=0`; FP params/returns misroute between GPR and XMM), **any local declaration in the body** (locals are registered at parse time in the callee's per-function table and reset per function, so body locals lower to `TEMP_NONE` at the call site), **any label/goto** (user labels resolve through a global name-based map, so a same-named caller label aliases the inlined target), or **`&param`** (value params bind to virtual registers with no address; `&param` lowers to an invalid LEA), or **a write to a value param** (`x = …` / `x op= …`: the store has no stack slot so it is dropped while a later read of the param still sees the original argument — `bump(int x){ x+=100; return x*2; }` would inline as `v*2`). The AST walkers `zero_cc_ast_has_local_decl`, `zero_cc_ast_has_label_goto`, `zero_cc_ast_addr_of_param`, and `zero_cc_ast_assigns_to_param` (`parser/ast_arena.h`) implement these checks (the last added in Sprint 41 when the `&&`/`||` fix started actually using the right operand, unmasking the dropped write). Verified-safe-and-still-inlined: expression-only leaf helpers, struct params/returns ≤8B, multiple returns, real calls from the inlined body, nested depth 2, same callee twice in one expression. Audit battery: `test/inline_audit/` (18 differential tests, part of `make test-opt`). Re-enabling bodies with locals (snapshot name+type before the callee's local table is reset, re-register into the caller's frame with a name-collision check) and FP signatures (carry param types through the inlining context) are the planned follow-ups.
6. **Local & Cross-Block Mem2Reg (`opt_mem2reg.c`)**
   - Forwards stack stores (`OP_MOV_MEM`) to subsequent stack loads (`OP_MOV`) to eliminate redundant stack traffic.
   - **Straight-Line & Fallthrough Optimization**:
     - Preserves slot tracking across conditional branches (`OP_JE`, `OP_JNE`, `OP_JL`, `OP_JLE`, `OP_JG`, `OP_JCOND`) along the fallthrough path.
     - Detects unreferenced labels (such as `loop_step` in for-loops without `continue`) and skips slot invalidation.
     - Preserves slot mappings across in-place sign/zero extensions (`OP_SEXT32`/`OP_ZEXT32`).
     - Tracks loaded temps so subsequent loads from the same slot in the straight-line path reuse the loaded temp.
    - **Sparse valid-slot list (Sprint 179)**: the local phase tracks validity through a packed list of currently-valid slots (`valid_slots[]`/`valid_count`, invariant: `slot_valid[s]` iff `s` is in the list) instead of scanning the full 256-slot array. Every value instruction previously cost an O(256) scan (invalidate slots holding its `temp_dest`), and every invalidation event (call/branch-target label/LEA/pointer store/VLA) a 256-wide clear; on a 1.2M-instruction TU like `sqlite3.c` that was ~300M wasted slot checks. The list walks make both O(valid_slots) (typically <<16). Measured (`--profile-opts`, median of 5, `sqlite3.c`): mem2reg **344.8 → 106.8 ms (3.2×)**, passes-only total 1249 → 947 ms (-24%); `synth_large` mem2reg 8 → 4 ms. Verified by **byte-identical `-S` output at `-O1/-O2/-O3`** across the bench corpus, churn, cJSON, deflate, and sqlite3 (30/30 files) — the promotion decisions are unchanged, only the bookkeeping data structure differs.
   - **Cross-Block Loop Promotion (`opt_promote_loop_carried`)**:
     - Detects natural loops with induction variables and accumulators that are not address-taken (`!slot_addr_taken`). **Loop structure comes from the CFG (Sprint 35 Phase 3)**: `cfg->loops[]` backedges, still restricted to unconditional `OP_JMP` backedges; the first exit is the earliest CFG successor of a loop block past the backedge (replaces the legacy function-wide jump-target pre-scan).
     - Converts preheader initialization stores (`MOV_MEM [S], T_init`) and backedge stores (`MOV_MEM [S], T_update`) into virtual register transfers (`OP_MOV_REG T_head, ...`), and replaces the in-loop load with `OP_NOP`.
     - **Conservative slot audit (Sprint 35 Phase 0)**: a slot is promoted only if the ENTIRE function is auditable - exactly one in-loop load and one in-loop store, exactly one out-of-loop store (the preheader init, strictly before the header), and every remaining load strictly after the loop exit. Other loads before the exit or any extra store disqualify the slot. ALL post-loop loads (until `RET`/`OP_EPILOGUE` or a store to the same slot) are forwarded to the head temp - forwarding only to the next label is insufficient because code after the loop (e.g. a post-loop print) still reads the stale slot.
     - **Loop entry-cleanness guard (Sprint 35 Phase 0; CFG-based since Phase 3)**: the loop is disqualified from promotion if any **explicit jump edge** from a block OUTSIDE the loop range (a non-adjacent target, or an unconditional `OP_JMP` into the next block) enters any loop block - fall-through from the preheader is not a jump and stays allowed. Such an entry skips the preheader init, leaving the promoted head temp uninitialised where the original in-loop load would have read the slot (see `test/jit/goto_into_loop.c`).
     - **Snapshot-use guard (Sprint 115j)**: pre-promotion, the in-loop load's destination (`head_temp`) is an *immutable snapshot* of the slot at the top of each iteration (`V_{k-1}`); every use reads that snapshot, even a use textually after the in-loop store (the store writes the slot, not the temp). The promotion turns `head_temp` into the live variable register, so a use **after the in-loop store** (same iteration) would read `V_k` instead of `V_{k-1}`, a use **before the in-loop load** (next iteration's header region) would read `V_{k-1}` instead of `V_{k-2}`, and a use **post-loop** would read `V_n` instead of the final snapshot `V_{n-1}`. The slot is therefore disqualified when `head_temp` appears in any `temp_src1`/`temp_src2` of an instruction in those regions (the load/store themselves and uses between them still see `V_{k-1}` and stay allowed). C `*u1++` lowers exactly this way - the dereference's address operand is the snapshot temp, used after the `u1 = u1+1` store (c-torture `execute/builtins/strncmp.c`: `c1 = *u1++, c2 = *u2++` compared the second characters at -O1).
     - Completely eliminates stack memory reads and writes from the inner loop body for promotable loop-carried variables (dropping loop-simple to 0 stores in the loop).
   - **Critical Safety Invariants**:
     - Only tracks 8-byte aligned stack slots (`offset % 8 == 0`) whose stored source is a virtual register (`temp_src1 >= 16`). Reserved physical registers (`VREG_0`..`VREG_15`, `< 16`) are never forwarded across instructions by `opt_mem2reg.c`, `opt_copy_prop.c`, `opt_cse.c`, or `opt_gvn.c` because their live ranges are not tracked by the general register allocator.
     - When a sub-8-byte or unaligned store occurs (e.g., writing a 4-byte struct field at `-68(%rbp)` via `OP_LEA` + `OP_STORE_32`), **both** overlapping 8-byte boundary slots (`(-offset)/8` and `(-offset + 7)/8`) must be invalidated so stale 64-bit values are never forwarded to subsequent 8-byte struct loads.
     - Invalidate any slot holding a temp whenever that temp is redefined (`temp_dest == instr->temp_dest`). An earlier attempt to exempt in-place sign/zero extensions (`in_place_ext`) was unsound: if a 64-bit stack slot held an aggregate (e.g. `struct { int x, y; }`) and the lower 32-bit field was loaded into a temp and sign-extended via `OP_SEXT32`, preserving the slot mapping caused subsequent 64-bit struct loads to reuse the clobbered temp whose upper 32 bits were replaced with sign extension.
     - Address-taken variables (`OP_LEA`), indirect writes (`OP_STORE_*`), and calls inside loops invalidate or disqualify loop promotion to maintain memory consistency.
7. **Loop-Invariant Code Motion (`opt_loop.c`)**
   - Identifies natural loops via **CFG backedges (Sprint 35 Phase 3)**: `detect_loops` iterates `cfg->loops[]` (header = `blocks[header].start`, body = `[blocks[header].start .. blocks[backedge_from].end)`); no private `label_to_idx` map remains. Note `detect_loops` may produce **multiple `LoopInfo` entries sharing one header** (several backedges into the same label, e.g. `continue` + main backedge).
   - Uses a **Two-Pass Rebuild** into a new `IRArena`: hoists pure loop-invariant instructions immediately before the loop header label, turns their in-loop originals into `OP_NOP`, and updates `c->ir_call_args` instruction indices.
   - **Fixed Register Protection Invariant**: Instructions whose destination is a fixed machine/ABI register (`temp_dest < VREG_USER_START`, e.g. `VREG_0` / `%rax` used for function return values) must **never** be hoisted by LICM (`instr_has_moving_side_effects`). Hoisting a return register assignment out of a conditionally executed branch in a loop clobbered the register before the loop started.
   - **Shared-Header Emission (Sprint 35 Phase 0)**: when several loops share a header, the rebuild must emit the UNION of all those loops' invariants before the header (deduplicated via `emitted_at_header`). Emitting only the first matching loop's invariants loses definitions: the in-loop copies of the later loops' invariants are still NOP'd, leaving the temps undefined (Sprint 33 regression: `MOV_IMM r51, 1` in `break_continue.c` hoisted for loop A but the in-loop copy NOP'd under loop B's marking).
   - **Stack Load & Extension Invariant Hoisting**: Detects read-only stack slots (loaded but never stored to in the loop body, no pointer aliasing, no calls) and hoists `OP_MOV` and downstream `OP_SEXT`/`OP_ZEXT` instructions out of the loop into the preheader (e.g. loop bound `n`).
   - **Call-Spanning Safety Invariant**: Does not hoist loop-invariant constants/expressions out of loops that contain `OP_CALL` or `OP_CALL_INDIRECT`, preventing hoisted temporaries from exceeding the 5 callee-saved GPRs on x86-64 and spilling into caller-saved registers across calls.
   - **In-Loop Definition Invariant**: An instruction is hoisted only if every definition of each source operand either lies outside the loop body before the header, or (within the body) is itself marked invariant. A source defined ANYWHERE in the body - including AFTER the candidate, which feeds back through the backedge on the next iteration - makes the candidate loop-dependent. This is what protects promoted induction variables: after mem2reg + copy propagation the increment is `ADD r_new, i, 1` with `i` defined by the backedge write-back at the bottom of the loop; without this check the ADD would be hoisted and `i` frozen. In-place self-references (`SEXT32 r, r`) are exempt when they are the body's only definition of that temp.
   - **Memory-write side-effect list (Sprint 126)**: `instr_has_moving_side_effects` now lists the scalar/vector stores `OP_VSTORE` / `OP_VSTORESS` / `OP_VSTORESD` alongside the integer `OP_STORE_*` and `OP_FSTORE` — a store writes memory and must never be hoisted regardless of operand invariance. Defensive: the LICM invariance switch (`instr_is_invariant`) already rejects those ops today, so this is a no-op as of Sprint 126, but it is correct-by-construction in case the switch is later extended to admit them. (Added while landing the Sprint 126 floating-point compound-assignment codegen, which is the first place these vector stores appear in large numbers in the sqlite corpus.)
   - **Dominator & Post-Dominator Analysis Integration (Sprint 149, Plan Item 8a)**:
     - Computes immediate dominators (`idom`) and post-dominators (`post_idom`) over the CFG via meet-over-predecessors bitset dataflow to fixpoint in `src/zero_cc/opt/cfg.c`.
     - Worklist seeded in reverse postorder (RPO) from entry; `idom(b)` selected as the deepest RPO member of $D(b) \setminus \{b\}$. Post-dominators computed identically on the reverse CFG using a synthetic entry node above all exit blocks.
     - Results cached lazily on `ZeroCCCFG` (`cfg_idom()`, `cfg_post_idom()`) and exposed via $O(\text{depth})$ tree-walk queries `cfg_block_dominates()` and `cfg_block_post_dominates()`.
     - `opt_loop.c`'s `detect_loops` invokes `loop_analyze(c, state)` to wire non-owning views into `LoopAnalysisState.dominators` and `LoopAnalysisState.post_dominators` for upcoming dominance-based invariant hoisting and loop unrolling passes.
   - **LICM Store Hoisting (`opt_licm_store_hoist`, Sprint 215 / Sprint 223)**:
     - Detects invariant memory store patterns (`*p = val`, `*p += ...`, `p->field += ...`, `a[k] += ...`) inside countable loops.
     - Invariant address resolution: verifies address operand is loop-invariant using `check_addr_invariant` and `is_same_addr`, tracking pointer addresses loaded from unwritten stack slots (`addr_slot`), matching frontend local pointer/parameter load patterns across loop iterations.
     - Purity check: loop must contain no calls, indirect calls, syscalls, clones, inline asm, setjmp/longjmp, or epilogues.
     - Allocates a dedicated accumulator temporary (`zc_alloc_temp`) in the preheader (`accum_temp = *addr_temp`), replaces in-loop loads and stores with register moves (`OP_MOV_REG`), and commits the final value to memory (`*addr_temp = accum_temp`) on loop exit blocks.
     - Multi-exit support: identifies all exit target labels and emits the committing store at every loop exit.
     - Preserves 0-trip loop semantics by loading the initial value before the loop and storing back on exit.
     - Downstream SIMD reduction integration: `src/zero_cc/simd/vectorize/opt_vectorize.c` traces register accumulators through `MOV_REG` definitions to identify the true loop accumulator register, NOP-ing scalar moves in the vector loop body while preserving scalar remainder execution.     - **Placement safety (Sprint 301)**: the candidate is refused when the header's first instruction is a label branched to from outside the loop body (the accumulator load would sit off the real entry path, e.g. a switch-case label), or when an exit label is branched to from outside the loop body (the commit store would run on paths that never entered the loop, with a garbage accumulator and a dead address temp, e.g. a shared epilogue label - c-torture `991016-1`).
     - Downstream SIMD reduction integration: `opt_vectorize.c` traces register accumulators through `MOV_REG` definitions to identify the true loop accumulator register, NOP-ing scalar moves in the vector loop body while preserving scalar remainder execution.8. **Loop Unswitching (`opt_loop_unswitch.c`, Sprint 216)**
   - Registered at priority 56 (`OPT_LEVEL_O3`), executing directly after LICM.
   - Detects loop-invariant conditional branches (`if (flag)`, `if (mode == 1)`) within loop bodies whose comparison operands are not defined inside the loop.
   - Clones the loop into two specialized loops: Loop True (where the branch is replaced by an unconditional jump to the taken label) and Loop False (where the branch is replaced by a NOP to fall through).
   - Emits a single preheader condition test outside the loops directing control flow to the appropriate specialized loop, eliminating per-iteration branch evaluation overhead and exposing straight-line loop bodies for downstream vectorization and unrolling.
   - Adds unswitch markers (`UNSWITCH_MARKER = 0x5EE7`) to prevent redundant re-unswitching across pass iterations.
   - **Guard must recompute the condition (Sprint 305)**: the preheader test copies the whole compare sequence (CMP, the COND_SET producing the branch's tested temp, the retargeted branch). Copying only CMP + branch left the branch testing a stale temp from before the loop, so every call took the same clone (c-torture `20100416-1`). The loop-peel 0-trip guard had the same shape and replays the test's COND_SET chain after its guard CMP the same way.
9. **Loop Peeling (`opt_loop_peel` in `opt_loop_unswitch.c`, Sprint 216)**
   - Registered at priority 66 (`OPT_LEVEL_O3`), executing before Loop Fusion.
   - Identifies countable loops with initial boundary conditions (e.g. `if (i == 0)` or `if (i == init)`).
   - Peels the first iteration ($i = \text{init}$) into the preheader, guarded against 0-trip loops.
   - Initializes the remainder loop at $i = \text{init} + 1$, converting boundary checks into constants that are completely folded by downstream constant folding and dead code elimination.
   - Adds peeling markers (`PEEL_MARKER = 0x5EE8`) to protect remainder loops.
10. **Loop Fusion / Jamming (`opt_loop_fusion.c`, Sprint 215)**
   - Registered at priority 67 (`OPT_LEVEL_O3`), running before SIMD auto-vectorization (priority 68) and loop unrolling (priority 70).
   - Merges adjacent loops with identical iteration spaces and compatible data dependencies into a single loop, eliminating redundant loop index increments, comparisons, and branch overhead, while exposing combined bodies to downstream GVN, SLP, and SIMD vectorization.
   - Analyzes loop headers, backedges, induction variable initializations, increment steps, and loop bounds.
   - Enforces dependency safety: verifies no write-after-write (WAW) or write-after-read (WAR) conflicts between Loop 1 and Loop 2.
   - Splices Loop 2's body right before Loop 1's induction step, remapping Loop 2's induction variable uses to Loop 1's induction variable. Hoists pure setup instructions between Loop 1 and Loop 2 into Loop 1's preheader, and redirects Loop 1's exit jump directly to Loop 2's exit label, NOP'ing out Loop 2.
11. **Loop Collapsing & Outer Loop Auto-Vectorization (`opt_loop_collapse.c`, Sprint 222)**
   - Registered at priority 67 (`OPT_LEVEL_O3`), executing right before SIMD auto-vectorization (priority 68) and loop unrolling (priority 70).
   - Detects perfectly nested countable 2D loops:
     ```c
     for (int i = 0; i < N; i++) {
         for (int j = 0; j < M; j++) {
             c[i * M + j] = a[i * M + j] + b[i * M + j];
         }
     }
     ```
   - When inner trip count $M$ is small or not a multiple of the SIMD vector width (e.g. $M = 2$ or $M = 3$), normal vectorizers fail to vectorize the inner loop due to insufficient loop trip count.
   - Loop collapsing flattens the two loops into a single 1D loop of trip count $K = N \times M$ with affine unit-stride access `c[k] = a[k] + b[k]`:
     - Updates the outer loop bound to $N \times M$.
     - Detects 2D index computations (`t_mul = out_ctr * M; t_idx = t_mul + in_ctr`) and replaces them with direct moves from the outer induction variable.
     - Eliminates the inner loop header, condition test, induction step, backedge, and exit label.
     - Allows downstream SIMD auto-vectorization (`src/zero_cc/simd/vectorize/opt_vectorize.c`) to vectorize seamlessly across outer loop boundaries without remainder loops or scalar stalls.
12. **SIMD Auto-Vectorization (`src/zero_cc/simd/vectorize/opt_vectorize.c`)**
   - Detects countable array arithmetic loops:
     - **Single-Precision Floats (`float[N]`)**: maps `OP_VLOADSS`, `OP_VSTORESS`, `OP_FADD`/`OP_FSUB`/`OP_FMUL`/`OP_FDIV` &rarr; 128-bit packed single vector instructions (`OP_VADDPS`, `OP_VSUBPS`, `OP_VMULPS`, `OP_VDIVPS`, `OP_VLOAD`, `OP_VSTORE`) with `vec_width = 4` (stride 4, `i += 4`).
     - **Double-Precision Floats (`double[N]`)**: maps `OP_VLOADSD`, `OP_VSTORESD`, `OP_FADD`/`OP_FSUB`/`OP_FMUL`/`OP_FDIV` &rarr; 128-bit packed double vector instructions (`OP_VADDPD`, `OP_VSUBPD`, `OP_VMULPD`, `OP_VDIVPD`, `OP_VLOAD`, `OP_VSTORE`) with `vec_width = 2` (stride 8, `i += 2`).
     - **32-Bit Packed Integers (`int[N]`)**: maps `OP_LOAD_32`, `OP_STORE_32`, `OP_ADD`/`OP_SUB`/`OP_MUL` &rarr; 128-bit packed integer vector instructions (`OP_VPADDD`, `OP_VPSUBD`, `OP_VPMULLD`, `OP_VLOAD`, `OP_VSTORE`) with `vec_width = 4` (stride 4, `i += 4`).
     - **Narrow Integers (8-bit `char` & 16-bit `short`, Sprint 220)**:
       - 8-bit `char[N]`: maps `OP_LOAD_BYTE`, `OP_STORE_BYTE`, `OP_ADD`/`OP_SUB` &rarr; 128-bit packed byte vector instructions (`OP_VPADDB`, `OP_VPSUBB`, `OP_VLOAD`, `OP_VSTORE`) with `vec_width = 16` (stride 1, `i += 16`).
       - 16-bit `short[N]`: maps `OP_LOAD_16`, `OP_STORE_16`, `OP_ADD`/`OP_SUB`/`OP_MUL` &rarr; 128-bit packed word vector instructions (`OP_VPADDW`, `OP_VPSUBW`, `OP_VPMULLW`, `OP_VLOAD`, `OP_VSTORE`) with `vec_width = 8` (stride 2, `i += 8`).
       - Transparent integer promotion traversal: `value_is_vec_chain` traverses `OP_SEXT8`/`OP_SEXT16`/`OP_ZEXT8`/`OP_ZEXT16` transparently so scalar arithmetic promoted to 32-bit ints by C rules correctly binds to narrow vector operations.
       - Multi-ISA lowered to x86-64 SSE2 (`paddb`, `psubb`, `paddw`, `psubw`, `pmullw`), AArch64 NEON (`add.16b`, `sub.16b`, `add.8h`, `sub.8h`, `mul.8h`), and RISC-V RVV 1.0 (`vsetivli zero, 16, e8, m1` / `vsetivli zero, 8, e16, m1` + `vadd.vv`, `vsub.vv`, `vmul.vv`).
     - Supports multi-ISA backend lowering across x86-64 SSE2/SSE4.1 (`paddd`, `psubd`, `pmulld`), AArch64 NEON (`add.4s`, `sub.4s`, `mul.4s`, `fadd.2d`, `fadd.4s`, `ldr/str q`), and RISC-V RVV 1.0 (`vsetivli zero, 4, e32, m1` / `vsetivli zero, 2, e64, m1`, `vadd.vv`, `vsub.vv`, `vmul.vv`, `vfadd.vv`, `vle32.v`/`vse32.v`).
     - **Induction Classification & Temp Mapping (Sprint 179)**: `classify_addr_temp` traces through sign/zero extensions (`OP_SEXT8/16/32`, `OP_ZEXT8/16/32`), vectorizing standard loops indexing arrays with 32-bit integer counters (`arr[i]`). The scalar-to-vector temp map covers the complete 16-bit temp space (65536 entries), ensuring later functions in multi-function translation units vectorize completely.
     - **Vector Register Allocator Decoupling (`REG_CLASS_VEC`, Sprint 179)**: Vector registers are decoupled from scalar FP (`REG_CLASS_XMM`), treated as caller-saved across function calls (`spans_call -> spill`), with reserved vector scratches (14/15) and 16-byte aligned 2-slot spill slots reloaded/stored via `emit_vload` / `emit_vstore`. Scalar FP instructions (`*SS`, `*SD`) remain strictly in `REG_CLASS_XMM`.
   - **Call-Safety Invariant (C11)**: a loop is only vectorized if its body contains **no `OP_CALL` / `OP_CALL_INDIRECT` / `OP_RET`** (`has_call` guard in `analyze_loop_for_vectorization_full`). The transform widens the induction step (`i += 1` → `i += vec_width`) and converts scalar loads/arith/stores to 128-bit lane ops - a call (or return) in the body cannot be replicated across lanes and would run only once per `vec_width` iterations, silently dropping loop iterations (pre-existing miscompile: `for(...) { float t = use2(1.0f); s += t; }` incremented `k` by 4).
   - **Mid-Body Conditional Hardening (Sprint 35 Phase 3, supersedes `5766bee`)**: a conditional jump is permitted only if it IS the backedge (block ending at `loop->exit_idx`) or it is the header block's loop test whose target lies outside the loop span; any other conditional in the span (an `if`/`else` in the body) rejects the loop. The legacy per-instruction span scan is gone - and with it its fatal over-rejection: the loop's own header test (a forward `JE`-to-exit inside the span) used to be flagged, so while-style loops were never vectorized and the pass was effectively dead. The increment rewrite only matches the loop counter (`loop_var_temp`), not any `OP_ADD` with constant 1.
   - **Loop-Bound Safety Prerequisite & Remainder-Loop Peeling (Sprint 35 Phase 3, Sprint 197 Track 1)**:
     - For exact-multiple loop trips (`(trip % vec_width) == 0`), the transform widens the induction step (`i += 1` → `i += vec_width`) and replaces scalar arithmetic/memory ops with packed 128-bit SIMD ops directly.
     - For non-multiple loop trips (`(trip % vec_width) != 0` with `v_trip = trip - (trip % vec_width) >= vec_width`), **remainder-loop peeling** clones the scalar loop after `end_idx` with a fresh header label `L_rem_head` and marked with `VEC_PEEL_MARKER` (`0x5E5E`). The vector loop induction step is widened to `vec_width`, its comparison tests against `v_bound = init + v_trip`, and its exit jump branches to `L_rem_head`. The peeled scalar remainder loop runs the remaining `trip % vec_width` iterations with step 1 to the original loop exit.
     - `VEC_PEEL_MARKER` prevents redundant re-peeling across subsequent pass iterations in `opt_run_passes`.
   - **Extended Vector Arithmetic & Bitwise Logic (Sprint 197 Track 1)**:
     - Expanded `is_vec_arith`, `value_is_vec_chain`, and `get_vec_op` to admit floating-point division (`OP_FDIV` → `OP_VDIVPS` / `OP_VDIVPD`) and integer bitwise operations (`OP_AND` → `OP_VANDPS`, `OP_OR` → `OP_VORPS`, `OP_XOR` → `OP_VXORPS`).
     - Position-aware constant bound resolution (`resolve_const_at`) handles loop bounds defined inside the loop header block, avoiding false rejection when bound temps are reused in later loop body instructions.
   - **Unit-Stride & Value-Chain Hardening (Sprint 42)**: the transform quarters the iteration count and widens each scalar access *at the same address* to a 16-byte `VLOAD`/`VSTORE`; lane `j` is exactly element `i+j` **only** when every access is affine with unit element stride (`addr == base + i*elem_size + const`). Two analysis-time guards in `analyze_loop_for_vectorization_full` reject otherwise (the loop stays scalar): (a) **stride** — `classify_addr_temp` traces each load/store's address def-chain (bounded depth) and requires exactly one use of the loop counter scaled to `elem_size` (via `OP_SHL`/`OP_MUL` by a resolved constant) plus invariants (`OP_LEA`/`OP_MOV` base, constants); a counter living in a stack slot and reloaded into fresh temps at each use is recognized via `counter_slot` (the increment's `OP_MOV` slot), so the canonical `arr[i]` pattern still vectorizes; non-unit strides (`v[2*i]`) and invariant addresses (`c[0] = a[i] + …`) reject. (b) **value chain** — `value_is_vec_chain` requires every stored value to be a pure element-wise arithmetic chain (`ADD/SUB/MUL`, `FADD/FSUB/FMUL/FDIV`) over the loop's own loads; anything the transform would "skip" as unmapped (integer `OP_DIV`/`OP_MOD`, `OP_CMP`/`OP_COND_SET`, shifts, invariant values) would run 1/`vec_width` times on quartered loops, so it rejects (integer div/mod also sets `has_int_divmod`). `resolve_const` covers shift/mul scales missing from the constant-fold map. The transform now also reuses the analysis-validated `vinfo->loop_var_temp` (last `i += 1`) rather than re-scanning for the *first* `ADD`-of-1, which could pick a different counter on multi-counter loops. Pre-existing miscompiles fixed: `r[i] = v[2*i]/v[2*i+1]` and `r[i] = v[2*i]+v[2*i+2]-10` at `-O3` (garbage lanes + OOB `VSTORE`).
   - **Optimization levels**: default is `-O1`. `-O1`: constant_fold, flag_dce, dce, copy_prop, mem2reg. `-O2`: + cse, gvn, licm, small-function inlining. `-O3`: + strength_reduction, branch_simplify, auto_vectorize (priority 68), loop_unroll (priority 70), branchless (Sprint 39). `-O0` runs no passes.
   - **Pass Inversion & Auto-Vectorizer Hardening (Sprint 196 Track 1)**:
     - Swapped execution priority so `auto_vectorize` (priority 68) runs before `loop_unroll` (priority 70). This prevents loop unrolling from destroying countable vector candidate loops (`1..8`) into scalar bodies before vectorization can analyze them.
     - Reordered `VectorizationStateFull` to place `loops[]` first, eliminating struct layout offset corruption.
     - Added multi-ISA backend validation (`x86_64_backend`, `aarch64_backend`, `riscv64_backend`) before attempting vectorization, falling back safely on unaccelerated targets.
     - Implemented position-aware definition scans (`zc_find_temp_def_before`) to prevent using future definitions, and automated sNaN canonicalization instruction stripping.
     - DCE memory-write safety: explicitly registered `OP_VSTORE*`, `OP_STORE128`, and `OP_STORE64` in `instr_has_side_effects` to prevent dead-code elimination of vector stores.
   - **Sprint 33 regression RESOLVED (Sprint 35 Phase 0, 2026-10-20)**: the `-O1`+ `break_continue`/`goto_loop` and `-O2`+ `loops_conditionals`/`test/licm/*` miscompiles stemmed from (a) `x86_emit_extend`/`x86_emit_extend_asm` emitting `MOVSXD`/`MOV` with the wrong source register in the ModR/M, (b) `x86_emit_cond_set_asm` hardcoding `%al` and clobbering live `RAX`, (c) the LICM shared-header invariant-loss bug above, (d) LICM hoisting loop-dependent `ADD`s (in-loop source check missing), and (e) DCE single-sweep liveness deleting backedge write-backs. Verified by `make test-opt` (88/88 at `-O0..-O3`, JIT + AOT).
9. **Dead Code Elimination (`opt_dce.c`)**
   - Marks unused temporaries and dead instructions as `OP_DEAD` / `OP_NOP` while preserving instructions with side effects (stores, calls, volatile loads, flag setters consumed by branches). The x87 long-double ABI operations (`OP_FLD_M64REAL`, `OP_FSTP_M64REAL`, `OP_FSTP_M80REAL`) are also roots: they have implicit stack effects and frame-memory accesses despite `temp_dest == TEMP_NONE`.
   - **Fixpoint Liveness (Sprint 35 Phase 0)**: liveness is computed by iterating the backward sweep over a MONOTONIC live set until it stops growing (bounded at 10 sweeps; on non-convergence DCE marks everything live and deletes nothing). A single backward sweep is unsound in the presence of loops: a temp defined at the bottom of the loop (a promoted induction variable's backedge write-back) and used at the top appears dead at its definition on the first sweep, so DCE would delete the update and turn the loop infinite. The pipeline's fixed-point iteration (`opt_run_passes`, up to 10 rounds) re-runs DCE after later passes create new loop-carried register values, which is why this bug only surfaced once CSE/GVN/LICM ran at `-O2`.
10. **Branchless Conditional Select (`opt_branchless.c`, Sprint 39)**
    - `-O3` only (priority 58: after LICM, before strength reduction). Converts ternary-lowering branch shapes into the branchless bitwise select `mask = (t ? -1 : 0); res = B ^ (mask & (A ^ B))` - exact for any 64-bit pattern (int, pointer, struct chunk), no new opcode needed.
    - **Matched shape**: `JE t, L_else` preceded by the condition definition, then arm `JMP L_end`, `L_else:`, else arm, `L_end:`. Each arm must be pure value plumbing - one of `MOV_REG res, A` / `[LOAD|copy] V + MOV_REG res, V` / `[LOAD|copy] V + SEXTn/ZEXTn V + MOV_REG res, V` - no calls, stores, or jumps. The copy form (`MOV_REG V, A`) appears after copy-prop replaces the arm's frame load with a copy of a live temp.
    - **Two condition forms**: (a) the preceding instruction is `OP_COND_SET` defining `t` (t is exactly 0/1; mask = `t * -1`); (b) the preceding instruction is flags-neutral and `t` is a provably GPR-resident arbitrary int (the register-form jump tests `t == 0`; mask = `((t == 0) ? 1 : 0) - 1` via `OP_CMP_ZERO` + `OP_COND_SET CC_EQ` - the same sequence lowering uses for `!x`).
    - **Mask opcodes are -S-safe by construction**: `asm_emitter.c` (the `-S` path) originally had no emitters for `OP_NOT`/`OP_INC`/`OP_DEC`/`OP_ADD_IMM`/`OP_SUB_IMM`/`OP_LNOT` (it emitted a `# UNKNOWN` comment - since **Sprint 40** all six have emitters on every backend). The mask/select therefore use only `OP_MOV_IMM`, `OP_MUL`, `OP_SUB`, `OP_XOR`, `OP_AND`, `OP_CMP_ZERO`, `OP_COND_SET`, all supported by both code paths.
    - **Safety invariants** (all enforced in `try_match_site`): CFG predecessor checks via the shared CFG layer - `L_else`'s block has exactly the JE-block as predecessor, `L_end`'s block exactly `{then-block, else-block}`; `res` is not read anywhere in the replaced span; `res`/arm values `!= t`; both arm values provably GPR-resident (definition walk over GPR-producing opcodes; float/double locals load via `OP_FLOAD` into XMM class and are rejected, as is any frame slot whose local type is `float`/`double`); the condition temp stays live (it feeds the mask); 4 fresh temps per site with a 16-bit temp guard. The two-pass arena rebuild (LICM recipe) splices the hoisted arm plumbing + mask + select and remaps `ir_call_args`.
    - **Flags are safe to clobber at the merge point**: every jump in the IR is register-form (`JE t` = `test t, t; je`), and the only flag-reading opcode is `OP_COND_SET`, which lowering always places adjacent to its `OP_CMP`/`OP_CMP_ZERO` - no lowered flag reader can straddle the splice.
    - **Select scratch temps are type-tagged (Sprint 119, Slice 2)**: the 4 fresh temps per site (mask, ±1 constant, XOR difference, AND select) are stamped `INT(8)` — full-register-domain scratch (the mask/select hold 64-bit bit patterns, not C99 N-bit values; a width-8 extend is a no-op, so no wrap semantics apply). The final select writes `sp->then.res`, the original lowering temp, which already carries the conditional's semantic tag — codegen's extend/DIV decisions on the select therefore ride on tags like any other value.
    - Verified by `test/jit/ternary_branchless.c` (part of `make test-opt`, all `-O` levels, JIT + AOT) and a gcc differential battery (plain/comparison conditions, negative/large values, pointer arms, SEXT arms, condition reuse, nested ternaries, loop-carried selects).
    - **Known non-matches (by design)**: ternaries whose arms are FP values (XMM guard), whose arms compute (e.g. `? -x :`), whose arms are bare immediates, and `char`/`short` *pointer* arms are fine but struct-by-value arms are out of scope (v2 candidates: immediate arms, struct chunks).
11. **Loop Unrolling (`opt_loop_unroll.c`, Sprint 150; Phase 2 Sprint 156)**
    - `-O3` only (priority 68: after `branch_simplify`, before `auto_vectorize`). Two modes: **full unroll** (constant trip count `1..8`, Phase 1) and **partial unroll + remainder peel** (runtime bound, Phase 2). Full unroll deletes the loop test and backedge, emits the body `T` times with per-copy label clones, and rewires jumps (backedge → first copy, `continue` targets → next copy's header or exit, exit branch → post-loop code). No induction-variable bookkeeping survives: the counter is advanced inline per copy, so later passes (CSE/GVN/DCE at the next pipeline round) fold and remove the now-dead test/increment plumbing.
    - **Loop structure**: reuses the CFG natural-loop model shared with LICM (`loop_detect`/`cfg->loops[]`): backedge must be an unconditional `OP_JMP` to the header label; the header must be a pure `CMP` + `COND_SET` + `JE`/`JNE` test (for-form `i < bound` with the counter on one side and a compile-time constant on the other; `CC_LT` → trip `= bound - init`, `CC_LE` → `bound - init + 1`). Down-counting forms under a `+1` step (`GT`/`GE`) are rejected (they would run forever).
    - **Counter forms**: (a) **stack-slot form** — the counter lives in frame slot `S`, initialized by the last `MOV_MEM [S], const` before the header (constant-fold-map traced), incremented by exactly one `+1` store inside the backedge block; the slot must not be address-taken (`OP_LEA`). (b) **temp form** (post-mem2reg) — the counter is a virtual temp with a constant definition before the header and exactly one in-span redefinition, the `+1` in the backedge block. The slot-form increment check is a **backward value trace** (`lu_trace_counter_load`, Sprint 156): from the store's source temp it walks defining instructions backward through copies / in-place extends / `+1` steps (position-aware `lu_resolve_const`) until it reaches a load of `S` *inside the loop* (`[H, store_idx)`). This tolerates CSE'd counter reloads — an earlier pass may have deleted the backedge's own load of `S` when the body already loads `S` (e.g. `s += i`), leaving backedge = copy-of-body-load, `+1`, store; body ops that merely *use* the counter value are irrelevant because only the store's own value chain is traced and the in-span store count is separately pinned to 1. (The pre-156 forward scan of the backedge block rejected such CSE'd shapes, which made firing depend on whether an unrelated pass had normalized the IR first — a file with nothing else to optimize hit the fixed point with the loop never unrolled.)
    - **Phase 2: partial unroll + remainder peel (Sprint 156)** — for loops whose bound is **not** a compile-time constant. Qualification: neither `CMP` operand is constant; the **counter** is the operand the span writes (its `+1` increment), the **bound** is the other, which must be loop-invariant — a stack slot never stored and never address-taken in the span, or a temp defined before the header and never redefined in `[H, E)` (a per-iteration reload, e.g. through a pointer, disqualifies); count-up only (`CC_LT`/`CC_LE`); and the loop must **not be enclosed** by another detected loop (`lu_is_enclosed`: no other span strictly containing `[H, E)`) — an enclosed loop is re-entered each outer trip with the counter carrying its prior run's final value (advanced by the loop's own backedge), so the prologue's constant-init assumption is stale after the first pass (c-torture `execute/20041213-2`, PR tree-optimization/18694, caught as a `-O3` MISCOMPILE on the first partial-unroll build). **Transform**: a prologue computes the main-loop bound `b2 = bound - r` with a *sign-aware* remainder `r` — unsigned: `r = (bound - init) % f` folded into `[0, f)`; signed: `r0 = bound % f - init % f` folded into `[0, f)` when `bound - init > 0`, else into `(-f, 0]` (the runtime sign branch makes this exact for negative trip counts, which yield `b2 < init` and a zero-trip main loop); the **main loop** tests `counter < b2` (or `<=` via `init_p = init - k`) and contains `f` verbatim copies of body+step (factor 4 when the span ≥ 16 insns, else 2 — all `f` remainder classes covered); the **original loop remains as the remainder** (at most `f-1` iterations) and carries an `OP_NOP` marker (`LU_MARKER`) in its header block so it is never re-peeled. Interior main-loop tests are provably true (monotone counter, `b2 <= bound`), so copying the body verbatim is exact for `break`/`continue`/early-return (a break targets the loop's final exit, skipping the remainder). Prologue arithmetic is intentionally left width-unmarked so it cannot introduce new signed-overflow traps.
    - **Span safety gate** (all must hold, else the loop is left alone): span ≤ 64 instructions for **full** unroll (×8 worst case), ≤ `LU_MAX_PARTIAL_BODY` 256 for partial (×2/×4 only); trip count `1..8` (full path only); single backedge entry (no side entries into `[H+1, E)`), no `OP_CALL`/`OP_CALL_INDIRECT`/`OP_RET`, no `OP_ASM`, no `OP_GOTO_INDIRECT`/`OP_GOTO_TABLE`, no volatile, no 128-bit/FP-128 ops, no atomics, no `setjmp`/`longjmp`, no `OP_VLA_ALLOC`/`VLA_FREE`, and no user label (nonlocal-goto target, Sprint 99) inside the span. Internal loop labels (if/else merges, continue targets) get fresh per-copy clones; jumps to `H` (continue) and to the step label are remapped to the per-copy equivalents.
    - **Arena rebuild**: two-pass rebuild into a fresh `IRArena` (LICM recipe) with an `old_to_new` index map; the index-keyed `IRCallArgs` and `IRAsmArgs` side tables are remapped through it (no entries exist in a qualifying span — calls/asm are rejected — but the remap is applied unconditionally, matching the arena-rebuild invariant of DCE/LICM/branchless). Fresh temps are not needed (the counter advances in place); fresh labels are allocated by advancing `c->ir_next_label`, which all emitters size at emit time (MC layer and name-based `.L<fn>_<idx>` text labels alike).
    - **Profiling**: `opt_profile_count_loop_unroll()` / `opt_profile_count_loop_partial_unroll()`; `--profile-opts` prints `Loops fully unrolled: N` and `Loops partially unrolled: N`. One loop is unrolled per pipeline invocation; the pipeline's fixed-point iteration (up to 10 rounds) picks up further loops.
    - Verified by `tools/loop_unroll_verifier.py` (`make test-loop-unroll`): 25 `test/jit/unroll_*.c` cases (Phase 1: for/while, break/continue, if/else, unsigned counters, macro/enum/`sizeof` bound forms, trip-count and body-size limits, side effects, structs/pointers, user labels, nested functions + nonlocal gotos; Phase 2 `unroll_part_*`: unsigned/signed/`<=`/64-bit runtime bounds, factor-4 bodies, `break` and `continue` inside peeled loops, mixed full+partial, and rejection cases — bound stored in the body, bound reloaded per trip, loop enclosed by another loop) differential-tested against host gcc at `-O0..-O3` JIT + `-O3` AOT, with both counters checked against `expect-unroll` / `expect-partial` markers. `make test-opt` stays green.
12. **Whole-Program Link-Time Optimization (`src/zero_cc/core/lto.h`, `-flto`, Sprint 195)**
    - Operates across translation units (`.c`, Fat-LTO `.o`/`.a`) in two phases before per-function IR passes run:
      - **Cross-TU inlining (`ast_lowering_call.c`, `type_info.h`)**: enabled at `-O1`+ under `-flto` for non-weak inline candidates without cross-TU local `static` symbol references (`lto_can_cross_inline`); resolves semantic `TypeInfo` entries through `lowering.inlining.perm_arena` and `c->lto_perm_arena` and propagates constant call-site arguments (`inlining.param_is_const`) into inlined bodies.
      - **Global Constant Propagation & 3-Round Fixpoint**: scalar integer globals that are never modified, address-taken, or relocated in `.data` become `lto_is_const_val`; 3 fixpoint rounds compute pure constant returns (`lto_is_const_ret`) and IPCP constant parameters (`lto_param_is_const`) across live reachable branches.
      - **Dead Branch & Demand-Driven Elimination (`ast_lowering_{ctrl,expr,stmt,call}.c`, `riscv64.c`, `x86_64.c`)**: constant-condition `if`/`?:` arms and unreachable post-terminator block statements (`lower_stmt_block`, guarding `NODE_LABEL`/`NODE_CASE`/`NODE_DEFAULT`) are skipped prior to IR/relocation emission, and only functions/globals reachable from program roots are lowered; unreached symbols are marked `lto_eliminated`. Note that direct-call emitters (`riscv64_emit_call`, `x86_emit_call`) check `(!fn->lto_defer || fn->lto_lowered)` before early-patching offsets so worklist lowering order stays relocation-safe.
13. **Auto-Vectorization (`src/zero_cc/simd/vectorize/opt_vectorize.c`, Sprint 174; Scalable Loop Auto-Vectorization Sprint 207)**
    - `-O3` only (priority 75: after loop unrolling). Transforms countable loops into SIMD vector operations.
    - **Fixed-Width Vectorization with Remainder Peeling**:
      - Targets 128-bit SSE/NEON/RVV, 256-bit AVX2, and 512-bit AVX-512.
      - Loops with constant bounds `trip` where `(trip % vec_width) != 0` (with `v_trip = trip - (trip % vec_width) >= vec_width`) are transformed into a vector loop bounded by `v_bound = init + v_trip` followed by a peeled scalar remainder loop that executes the remaining iterations with step 1.
      - Remainder loop headers are stamped with `VEC_PEEL_MARKER` (`0x5E5E`) to avoid re-peeling across optimizer passes.
    - **Advanced Horizontal Vector Reductions (Sprint 208)**:
      - Automatically vectorizes horizontal reduction loops (`sum += a[i]`, `sum -= a[i]`, min/max) for 32-bit integers, single-precision floats, and double-precision floats.
      - Recognizes accumulator load/store patterns from stack frame slots or scalar temporaries (`detect_loop_reduction`), tracking the reduction variable through loop body mutations.
      - Allocates a vector accumulator initialized prior to the loop (`OP_VXORPS`), accumulates in packed vector lanes (`OP_VPADDD`, `OP_VADDPS`, `OP_VADDPD`, etc.), and extracts the final scalar value at the loop exit block using horizontal reduction instructions:
        - Generic 128-bit SIMD: `OP_V128_HADD`, `OP_V128_HMIN`, `OP_V128_HMAX` across x86-64 (SSE3/SSSE3 `haddps`, `pshufd`, `movhlps`), AArch64 (NEON `addv`, `faddp`), and RISC-V RVV (`vsetivli`, `vfmv.s.f`, `vfredusum.vs`).
        - RISC-V RVV: `OP_RVV_VREDSUM`, `OP_RVV_VREDMIN`, `OP_RVV_VREDMAX` + scalar extraction (`vmv.x.s` / `vfmv.f.s`).
        - ARM SVE: `OP_SVE_UADDV` / `OP_SVE_ADDV`, `OP_SVE_SMINV`, `OP_SVE_SMAXV`, `OP_SVE_FMINV`, `OP_SVE_FMAXV`.
    - **Strided & Non-Unit Stride SIMD Auto-Vectorization (Sprint 211)**:
      - Expands `src/zero_cc/simd/vectorize/opt_vectorize.c` beyond unit-stride contiguous accesses (`a[i]`) to handle arbitrary constant non-unit induction strides (`stride != 1`), including interleaved data and Array-of-Structures (AoS) memory layouts (`a[2*i]`, `points[i].x`).
      - Added IR instructions `OP_V128_LOAD_STRIDED` and `OP_V128_STORE_STRIDED` with operand format `dst/src, base_addr_temp, byte_stride_imm`.
      - Lowered across all target ISA backends:
        - x86-64: SSE/AVX scalar element insertion and extraction sequences using `pinsrd`/`pextrd` (32-bit integer and float) and `pinsrq`/`pextrq` (64-bit double/integer).
        - AArch64: NEON structured lane memory operations using `ld1 {v.s}[k]` / `st1 {v.s}[k]` and `ld1 {v.d}[k]` / `st1 {v.d}[k]`.
        - RISC-V RVV: Hardware constant strided vector loads and stores via `vlse32.v` / `vsse32.v` (32-bit) and `vlse64.v` / `vsse64.v` (64-bit).
      - Integrates with both vector arithmetic loops and horizontal reduction loops (`sum += a[2*i]`), supporting peeled remainder loops when iteration counts are not multiples of the vector width.
    - **SLP (Superword-Level Parallelism) Vectorization (Sprint 212 / Sprint 224)**:
      - Implements straight-line basic block SIMD auto-vectorization without requiring loops (`src/zero_cc/simd/slp/opt_slp.c`).
      - Scans basic blocks for isomorphic operation groups across 128-bit vector lanes: 4x32-bit integer/float operations or 2x64-bit double operations.
      - Discovers contiguous memory store groups by resolving address base and monotonic offsets (`resolve_ptr_addr`), tracking through local frame slots and pointer arithmetic.
      - Supports vector memory copies (consecutive loads stored to consecutive addresses) and packed vector arithmetic (`OP_VPADDD`, `OP_VPSUBD`, `OP_VPMULLD`, `OP_VADDPS`, `OP_VSUBPS`, `OP_VMULPS`, `OP_VDIVPS`, `OP_VADDPD`, `OP_VSUBPD`, `OP_VMULPD`, `OP_VDIVPD`, `OP_VANDPS`, `OP_VORPS`, `OP_VXORPS`).
      - Supports scalar broadcasts (`OP_V128_LOAD_STRIDED` with stride 0) for operations with uniform scalar operands.
      - **Advanced SLP Tree Vectorization (Sprint 224)**: extends SLP to arbitrary-depth multi-expression DAG trees (`SlpTreeNode`). Recursively matches expression trees (`slp_build_tree`) across individual lane definition contexts, emits packed vector operations in topological post-order (`slp_emit_tree`), and automatically deduplicates shared contiguous vector loads (`find_existing_load_vtemp`) across expression branches (e.g. self-square `a * a + b * b`, FMA `a * b + c`, compound `(a + b) * (c - d)`, dual multiply-subtract `a * b - c * d`).
      - Employs in-place replacement of scalar instructions with vector loads, vector ALUs, and vector stores, NOPing out obsolete scalar loads, sign-extensions, and stores.
      - **IR insertion-index invariant**: When broadcast SLP inserts `OP_V128_LOAD_STRIDED`, it adjusts every cached instruction index at or after the insertion point, including sibling-lane load/intermediate/definition indexes and all later store candidates. Stale indexes can make a later SLP group rewrite the wrong lane operations and miscompile vector results at `-O3`.
    - **Indexed Gather & Scatter Auto-Vectorization (Sprint 218)**:
      - Expands `src/zero_cc/simd/vectorize/opt_vectorize.c` beyond contiguous and strided accesses to auto-vectorize non-contiguous, indirect array lookups and mutations (`dest[i] = src[idx[i]]` and `dest[idx[i]] = src[i]`).
      - Identifies address computation patterns (`is_indexed_add`) where the address is formed by `base + idx[i] * scale` and `idx[i]` is loaded from an array within the loop body.
      - Employs a pre-classification pass in `vectorize_loop_full` (`LoopAddrInfo`) that categorizes all address temporaries before modifying the IR, preventing mutation interference and temp clobbering.
      - Introduced IR opcodes `OP_V128_GATHER` and `OP_V128_SCATTER`, with live range rules (`live_range.h`) treating `OP_V128_SCATTER`'s `temp_dest` as a read use of the vector value to store.
      - Hardware vector lowering across all supported ISAs:
        - **x86-64**: Vector gather and scatter sequences using `pextrd`/`pinsrd` (32-bit int/float) and `pextrq`/`pinsrq` (64-bit double/int64) with address calculation and lane insertion/extraction in both JIT and text assembly.
        - **AArch64**: NEON vector gather and scatter via lane addressing (`smov`/`mov`, `add lsl`, and `ld1`/`st1` lane operations).
        - **RISC-V**: RVV 1.0 indexed vector loads and stores via `vluxei` / `vsuxei` (`OP_RVV_VLUXEI`, `OP_RVV_VSUXEI`).
    - **Scalable Loop Auto-Vectorization (Phase 13, Sprint 207)**:
      - Recognizes loop-invariant bounds even across stack frame slot storage (`is_temp_or_slot_invariant_bound`).
      - Emits dynamic vector length control without needing scalar remainder loop peeling:
        - **RISC-V RVV 1.0**: Emits AVL computation `avl = bound - counter`, followed by `OP_RVV_VSETVLI` configuring vector length dynamically to `vl`, advancing loop counter by `vl` each iteration.
        - **ARM SVE**: Emits predicate setup `OP_SVE_WHILELT` matching element size, followed by `OP_SVE_CNT` to determine active lane count, incrementing counter by `cnt` each iteration.
      - Vectorizes contiguous array loads/stores (`OP_RVV_VLE`/`OP_RVV_VSE` or `OP_SVE_LD1`/`OP_SVE_ST1`) and arithmetic (`+`, `-`, `*`, `&`, `/`).
      - **SIMD Remainder & Epilogue Vectorization (Sprint 217)**: Loop vectorization correctly handles non-multiple trip counts ($N = 7, 9, 14, 15, 33, 38$) across integer addition, float addition, float multiplication, and reductions without regressing scalar epilogues.

### 12. Function Cloning & Inter-Procedural Constant Propagation (IPCP, Sprint 217)
- Enabled at `-O2`, `-O3`, and whole-program `-flto`.
- Analyzes call sites calling static/internal functions with compile-time known constant arguments (`p_is_const`).
- Clones AST and parameter descriptors into specialized function variants (`callee.const_p<idx>_<val>`), allocating independent `lto_locals` copies to prevent heap sharing and double-free issues during cleanup.
- Substitutes parameter references directly with constants in cloned function bodies (`lto_param_is_const`), unlocking aggressive downstream dead branch elimination, constant folding, and loop unrolling within specialized callee bodies.
- Unreferenced original static functions whose call sites are all specialized are marked `lto_eliminated = true` during translation unit finalization if their address is never taken.
- **Sibling lists are walked iteratively (Sprint 326)**: `zero_cc_ast_clone` and the parser.c AST walkers (`node_count`, `has_call`, `walk`, `addr_of_param`, `member_on_param`, `assigns_to_param`) used to recurse along `->next` with `depth + 1`, so a block of about 245 statements hit the depth cap (256 for clone, 128 for the param scans, 64 for count and has_call). The clone silently dropped the tail of the body (SEGV at -O2 on a 246-statement loop body) and the param-write scan missed a write after about 120 statements, so the parameter was specialized as a constant and the loop never ended. Depth now counts nesting only. Tests: `test/jit/ast_clone_long_body.c`, `test/jit/ast_param_write_long_body.c`. Sprint 327 applied the same change to the LTO walkers (`core/lto.h`: dirty-global scan, cross-TU inline safety, pre-reachability, IPCP call collection), `zc_stmt_has_label_or_case` (`ir/ast_lowering_stmt.c`) and `zc_ast_splice_va_arg_pack` (`ir/ast_lowering_call.c`). The label/case scan gave up at 64 siblings, so in `-flto` a `case` after about 60 dead statements was lost and the case body dropped. Test: `test/jit/ast_lto_label_after_dead_tail.c`; `test/jit/ast_lto_long_body_reach.c` is coverage only (the old build also passes it).

### 256-bit AVX / AVX2 Vector Operations & Auto-Vectorization (Sprint 264)

Sprint 264 extends the compiler's vectorization subsystem with 256-bit AVX and AVX2 operations on x86-64:
- **AVX2 256-bit Integer IR Opcodes (`src/zero_cc/ir/ir.h`)**:
  - `OP_V256_PADDB`, `OP_V256_PSUBB`: 32x 8-bit packed integer add/sub (`vpaddb`, `vpsubb`).
  - `OP_V256_PADDW`, `OP_V256_PSUBW`, `OP_V256_PMULLW`: 16x 16-bit packed integer add/sub/mul (`vpaddw`, `vpsubw`, `vpmullw`).
  - `OP_V256_PADDD`, `OP_V256_PSUBD`, `OP_V256_PMULLD`: 8x 32-bit packed integer add/sub/mul (`vpaddd`, `vpsubd`, `vpmulld`).
  - `OP_V256_PADDQ`, `OP_V256_PSUBQ`: 4x 64-bit packed integer add/sub (`vpaddq`, `vpsubq`).
  - `OP_V256_PAND`, `OP_V256_POR`, `OP_V256_PXOR`: 256-bit packed bitwise boolean operations (`vpand`, `vpor`, `vpxor`).
- **x86-64 Hardware VEX Emitters (`src/zero_cc/isa/x86/x86_64.c`, `src/zero_cc/isa/x86/x86_64_asm.c`)**:
  - Raw binary VEX emitters: uses 2-byte VEX (`0xC5`) or 3-byte VEX (`0xC4`) prefixes with `L=1` (256-bit vector length) across YMM registers `%ymm0..%ymm15`.
  - Epilogue `vzeroupper`: automatically emitted in `x86_emit_epilogue` and `x86_emit_epilogue_asm` when `c->used_avx` is asserted, eliminating AVX-to-SSE transition penalties.
- **Loop Auto-Vectorizer Scaling (`src/zero_cc/simd/vectorize/opt_vectorize.c`)**:
  - Updated `get_vec_op` to route 8-bit, 16-bit, and 32-bit integer scalar arithmetic to 256-bit AVX2 opcodes when `is_256` is enabled.
  - Sized loop vectorization width to 32 (8-bit bytes), 16 (16-bit words), and 8 (32-bit dwords / floats) when target has `-mavx2`.
- **Verification**: `test/jit/avx2_vectorize.c` verified across `-O0..-O3` in both JIT and AOT modes.

### SIMD If-Conversion & Conditional Vectorization (Sprint 219)

Sprint 219 extends the loop auto-vectorizer (`src/zero_cc/simd/vectorize/opt_vectorize.c`) with conditional if-conversion and vector selection:
- **`OP_V128_CMP`**: Computes element-wise comparison masks across 32-bit/64-bit integer and floating-point vector registers (`pcmpeqd`/`pcmpgtd` on x86, `cmeq`/`cmgt`/`fcmgt` on AArch64, `rvv_vcmp` on RISC-V). Produces an all-1s (`~0`) bitmask in true lanes and all-0s in false lanes.
- **`OP_V128_SELECT`**: Universal bitwise select `(src_true & mask) | (src_false & ~mask)` using SSE2 `movaps`, `andnps`, `andps`, `orps` on x86-64, NEON `bsl` on AArch64, and vector bitwise blend on RISC-V RVV.
- **Diamond Pattern Matching & Vectorization**: Detects internal conditional diamonds (`CMP` -> `COND_SET` -> `JE` -> `then_arm` -> `JMP` -> `else_arm`) without rejecting the loop for mid-body conditional branches. Replaces the scalar branch sequence with a packed `OP_V128_CMP` and `OP_V128_SELECT`, completely eliminating conditional branching inside the loop body.
- **Liveness & DCE Integration**: DCE (`opt_dce.c`) tracks `OP_V128_SELECT`'s vector mask operand stored in `imm64`, preserving `OP_V128_CMP` across dead code elimination iterations.
- **Verification**: Verified via `test/jit/simd_cond_vectorize_test.c` across `-O0..-O3` in both JIT and AOT.

### `OP_ASM` — the inline-asm barrier contract (Sprint 135)

`OP_ASM` (GNU inline asm, Phase 1: x86-64 AOT text; see `ir-and-regalloc.md` for the `IRAsmArgs` side table) is **opaque to every pass** — the template can read/write any memory and clobber any named register. The invariant every pass must hold: *nothing computed before an `OP_ASM` may be reused, hoisted, or forwarded across it.*
- **`has_memory`** (`"memory"` clobber **or** `volatile`) makes the op a full memory barrier: DCE keeps it (`instr_has_side_effects`) and marks its side-table operand temps live (`mark_uses` reads `c->ir_asm_args`); LICM treats a loop containing asm as non-liftable (`instr_has_moving_side_effects` + the loop guard) so no memory op crosses it; GVN `mf_reset`s (forgets every load/value equivalence); mem2reg invalidates all slot tracking.
- **CSE and copy-prop reset their tables at `OP_ASM`** (the -O1 miscompile class): a copy or a pure result tracked across the asm lets a later use forward a *pre-asm* value whose register the template overwrote (digit-matched `dm` came back 11 instead of 12 at `-O1` until copy-prop reset at the asm). GVN's block-scoped value cache already reset at every `OP_LABEL` and now also at `OP_ASM`.
- **Operand liveness is side-table-driven**: the LRA (`live_range.h`) treats an `OP_ASM` as *def* of its `=r`/`+r` output temps and *use* of its input (`r`/`m`) temps, so DCE's liveness fixpoint keeps the materializing loads/LEAs alive. The side table is the single source of truth for the operand set — no pass may infer it from the packed `Instr` fields (all `TEMP_NONE`).
- **Clobber spill pass** (post-`regalloc_allocate`, in `ast_lowering.c`): after allocation, every non-operand interval live across the `OP_ASM` whose assigned register is in the operand's `clobber_mask` is marked spilled; `forbidden_mask` keeps operand temps out of clobbered registers *at allocation time* (see `ir-and-regalloc.md`). This is why a clobbered live value survives: it is reloaded from its frame slot on the far side of the asm.
- **Arena-rebuild remap**: LICM, branchless, and the DCE compaction each remap the `IRAsmArgs` `instr_index` entries through their new arena (the same invariant as `IRCallArgs`). Forgetting one (DCE's compaction was the first miss) silently drops the template from the `.s` while the post-asm store still writes the uninitialized output temp.
- **Gate**: `make test-asm` (`tools/asm_diff.py`) differential-tests the `-S` path at `-O0..-O3` against a host-`gcc -O2` reference; `test/jit/inline_asm_barrier.c` sweeps the JIT-safe empty-template forms in `make test-opt`.

### Tail Call Optimization (TCO & General Sibling Calls, Sprint 229 & 234)
- Automatically detects self-tail calls in `return fn(...);` and void tail calls in `ast_lowering_stmt.c`.
- Emits a dedicated entry label (`tail_call_entry_label`) at the start of the function body following parameter initialization.
- Evaluates arguments into temporary virtual registers and assigns them directly into parameter slots or promoted vregs (`arg_temps`).
- Emits an unconditional jump back to `tail_call_entry_label`, executing recursive algorithms with $O(1)$ stack consumption and avoiding stack overflow.
- **General Sibling Call Optimization (Sprint 234)**:
  - Extends TCO across distinct functions (`callee != cur_fn`) at tail position.
  - Verifies compatible return types and sizes, non-variadic callees, non-sret returns, and argument counts fitting registers ($\le 6$).
  - Recursively audits call argument expressions (`zc_expr_has_local_addr`) to guarantee no pointer to the caller's stack frame escapes to the callee.
  - Lowers sibling calls with `ZC_CALL_FLAG_SIBLING`: tears down caller's stack frame (restores callee-saved registers and stack pointer via `emit_leave` / `leave`) and emits a direct tail jump (`jmp <callee>` or JIT relocation via `emit_tail_jmp`).
  - Enables deep mutual recursion with $O(1)$ stack space.
- **Address-taken locals disqualify both paths (Sprint 300)**: if any local's address was taken anywhere in the function (the prescan's `addr_taken`), TCO is refused. A self tail call re-enters the body and reinitializes the same slots, so a pointer captured in the previous iteration silently aliases the new one (c-torture `20000412-2`); a sibling tail call tears the frame down before the callee runs, so an earlier-escaped pointer dangles (`20000706-4`, `20000706-5`).
- **alloca disqualifies TCO (Sprint 307)**: the `alloca` / `__builtin_alloca` lowering sets `vla.has_runtime_vla`, which already refuses TCO. A frame grown dynamically cannot be torn down for a sibling jump (GCC refuses too), and the jump made `__builtin_return_address(1)` in the callee read the wrong frame (c-torture 20010122-1). The flag also makes DSE skip the function.

### Classical Reverse-Mark Aggressive Dead Code Elimination (ADCE, Sprint 230)
- Registered at priority 54 (`opt_adce.c`), operating on CFG post-dominator analysis.
- Computes Control Dependence Graph (CDG) to establish control dependencies between basic blocks and branch predicates.
- Employs reverse-mark liveness: assumes all instructions are dead; seeds worklist with essential roots (stores, calls, returns, volatile ops, nonlocal gotos, setjmp guards).
- Propagates liveness backward to defining instructions and control-dependent branch conditions, replacing unmarked dead instructions and branches with NOPs to delete dead computation trees and dead loops.

### Full Intra-Function SROA & Dead Store Elimination (DSE, Sprint 231)
- **Scalar Replacement of Aggregates (SROA)**:
  - Scans local variable declarations in `decl_local.c` and `ast_lowering.c` for non-escaping, non-address-taken structs (`is_sroa`).
  - Replaces aggregate struct allocations with individual 8-byte aligned scalar member slots (`sroa_offsets[m]`).
  - Lowers member accesses, stores, and increments directly to scalar slots, exposing fields to Mem2Reg, CopyProp, CSE, and GVN.
  - Excludes structs with bit-field members (Sprint 297): a bit-field is read-modify-write on a shared storage unit with width masking and sign extension, so an independent slot miscompiles it (c-torture execute/921016-1, execute/20031211-2, execute/compndlit-1).
- **Dead Store Elimination (DSE)**:
  - Backward dataflow analysis (`opt_dse.c`) on CFG over non-escaping scalar locals and SROA slots.
  - Slices stores overwritten by subsequent stores to the same slot without an intervening read.
  - Guards loop-carried induction slots (`slot_in_loop`) to maintain correctness across unrolling and auto-vectorization.

### Loop Idiom Recognition & Memcpy/Memset Synthesis (Sprint 232)
- Registered at priority 57 (`opt_loop_idiom.c`), executing at `-O2` and `-O3`.
- Analyzes natural countable loops detected by CFG loop analysis.
- Identifies loop induction variables, trip limits, step sizes, and zero-trip guards (`guard_cond`).
- **Memset Idiom Recognition**:
  - Detects loops writing invariant/constant values into contiguous memory buffers (`dst[i] = val`).
  - Synthesizes optimized calls to `memset(dst, val, n * elem_size)`.
- **Memcopy Idiom Recognition**:
  - Detects loops copying contiguous elements between distinct base memory buffers (`dst[i] = src[i]`).
  - Synthesizes optimized calls to `memcpy(dst, src, n * elem_size)`.
  - **Same-width elements only (Sprint 304)**: the load and store must move elements of identical width. A widening or narrowing copy (`short d[N]; char s[N]; d[i] = s[i];`) is per-element conversion, and `memcpy` would pack source bytes contiguously and over-read the source (c-torture `pr51933`).
- Replaces entire loop bodies and backedge branches with synthesized libc calls, dramatically reducing instruction counts and branch penalties.

### Intra-Function Escape Analysis & Heap-to-Stack Promotion (Sprint 233)
- Registered at priority 43 (`opt_escape.c`), executing at `-O2` and `-O3`.
- Analyzes intra-procedural dynamic allocations via `malloc(size)`.
- Traces allocation sizes backward through constant evaluation to determine static size bounds ($\le 4096$ bytes).
- Implements backward-search origin tracking (`escape_traces_to_malloc`) immune to virtual register ID reuse across basic blocks.
- Verifies pointer non-escape invariants: ensures pointer is not returned, not stored to global memory or memory dereferences, not passed to non-`free` functions, and not used in indirect calls/asm.
- **Heap-to-Stack Promotion**:
  - Replaces non-escaping `malloc(size)` with stack frame allocation (`c->current_stack_frame`) and `OP_LEA dest, [rbp - slot]`.
  - NOPs all matching calls to `free(ptr)`.
- **Dead Allocation Elimination**:
  - Detects promoted buffers with zero memory reads or writes and eliminates both allocation and deallocation without consuming stack space.

### Loop Induction Variable Strength Reduction (IVSR, Sprint 235)
- Registered at priority 60 (`opt_ivsr.c`) under `opt_pass_strength_reduction`, executing at `-O3`.
- Detects natural loops with primary induction variables `counter` and addressing computations `addr = base + counter * scale` (`OP_SHL` / `OP_MUL` + `OP_ADD`).
- Performs Two-Pass Arena Rebuild:
  - Preheader: materializes induction pointer `ptr = base`.
  - Loop body: replaces address computation with direct pointer `addr = ptr` and eliminates dead shifts/multiplications.
  - Latch: advances pointer at loop backedge `ptr += step * scale`.

### Type-Based Alias Analysis (TBAA, Sprint 236)
- Implemented in `opt_alias.c` / `opt_alias.h` and integrated into `opt_gvn.c` memory forwarding.
- Implements ISO C99 6.5p7 strict aliasing rules:
  - Disjoint scalar types (e.g. `int*` vs `double*`, `short*` vs `int*`) cannot alias.
  - Character types (`char`, `uint8_t`, `int8_t`) universally alias any type.
  - Distinct C99 `restrict` groups cannot alias.
  - Distinct stack slots and disjoint global variables/rodata cannot alias.
- Integrated into `opt_restrict_memory_forward`: stores only invalidate conflicting loads, preserving independent loads across stores.

### Sparse Conditional Constant Propagation (SCCP, Sprint 237)
- Registered at priority 48 (`opt_sccp.c`), executing at `-O2` and `-O3`.
- Implements Wegman-Zadeck 3-level lattice (`TOP`, `CONST`, `BOT`).
- Simultaneously evaluates constants through arithmetic/comparisons and discovers executable control flow edges across basic blocks.
- Folds constant branches (`OP_JE`/`OP_JNE` with known boolean conditions) into unconditional jumps or NOPs.
- Prunes unreachable basic blocks with `OP_NOP` while respecting functions with computed gotos (`OP_JMP_INDIRECT`).
- Folds proven constant ALU operations into `OP_MOV_IMM`.
- **Nonlocal goto targets stay reachable (Sprint 308)**: when a nested function may `goto` a label of the owner (`lowering.sp_snap_off != 0`, the same guard ADCE uses), SCCP marks every labeled block executable like a computed goto. The nonlocal jump leaves no CFG edge, so the label body was pruned at -O2 (c-torture nestfunc-5, pr51447).

### Dead Loop Deletion (Sprint 238)
- Registered at priority 59 (`opt_loop_delete.c`), executing at `-O3`. Completes Tier 4 (Item #20).
- Identifies countable, single-entry natural loops in CFG that compute pure values without observable external side effects.
- Purity checks: guarantees zero calls, external/heap/global stores, inline assembly, volatile operations, or traps.
- Liveness & escape verification:
  - Ensures no temporary defined inside the loop span escapes to any instruction outside the loop.
  - Ensures any stack slot stored within the loop is never loaded or address-taken outside the loop.
- Loop elimination: replaces loop entry with an unconditional jump (`OP_JMP`) to the loop exit label, and zeroes out the loop body and backedge into `OP_NOP`. Subsequent DCE and DSE passes remove dead preheader initializers.

### Join / Diamond-Merging Mem2Reg Promotion (Sprint 239)
- Implemented in `opt_mem2reg_join.c` and integrated into `opt_pass_mem2reg`, executing at `-O1`+. Extends Tier 2 (Item #7).
- Detects if-then-else diamond control flow where mutually exclusive branches store values into the same non-escaped stack slot $S$.
- Lowers SSA $\phi$-nodes into virtual registers:
  - Allocates a unified temporary `t_join = zc_alloc_temp(c)`.
  - Rewrites store instructions at the end of both diamond branches to copy directly into `t_join` (`OP_MOV_REG t_join, src`).
  - Rewrites loads in the join block to read `t_join`, eliminating memory stores and loads across diamond branches.

### Advanced Algebraic & Peephole Simplification (Sprint 240)
- Registered at priority 15 (`opt_peephole.c`), executing at `-O1`+. Completes Tier 1 (Item #2).
- Applies mathematical identities and peephole simplifications strictly scoped to scalar integer/pointer GPR temporaries:
  - Self-identities: $x - x \to 0$, $x \oplus x \to 0$, $x \land x \to x$, $x \lor x \to x$.
  - Neutral elements: $x + 0 \to x$, $x - 0 \to x$, $0 - x \to -x$, $x \times 1 \to x$, $x / 1 \to x$, $x \lor 0 \to x$, $x \oplus 0 \to x$, $x \land -1 \to x$, $x \ll 0 \to x$, $x \gg 0 \to x$.
  - Annihilators: $x \times 0 \to 0$, $x \land 0 \to 0$.
  - Inverses: $-(-x) \to x$, $\sim(\sim x) \to x$.
  - Redundant operations: self register copies `MOV_REG x, x -> NOP`.
- Basic block containment: constant and definition resolutions are strictly scoped within local basic blocks, preventing unsound cross-branch value assumptions.

### Whole-Program LTO Constant Aggregate Propagation & Dead Global Stripping (Sprint 272)
- Implemented in `src/zero_cc/core/lto.h` and `src/zero_cc/ir/ast_lowering_expr.c`, executing under `-flto`.
- **Whole-Program Constant Aggregate Evaluation**:
  - `zero_cc_lto_eval_aggregate_access` and `zero_cc_lto_read_const_global_bytes` resolve struct member (`NODE_MEMBER`) and array index (`NODE_INDEX`) accesses into `const` globals across translation units at compile time.
  - Recognizes `const` array qualifiers via `gv->type.base->is_const`.
  - Folds constant aggregate memory reads directly into `ir_emit_mov_imm` in AST lowering.
- **Whole-Program Dead Global Data & BSS Stripping**:
  - `ZeroCCLTODemandCtx` tracks cross-TU global variable address references and direct loads/stores.
  - Automatically eliminates unreferenced internal/static global variables and BSS symbols from final ELF/PE binary emissions.

## Known Issues Surfaced During Sprint 39 (ALL RESOLVED in Sprint 40)

- ~~**Float/double ternary miscompiles at -O0**~~ - **FIXED (Sprint 40)**: FP ternaries now define the result temp with `OP_FMOV` (XMM class) and convert mixed int/FP arms per the C usual arithmetic conversion; see `docs/CHANGELOG.md` [Sprint 40].
- ~~**64-bit literals > 32 bits in ternary arms / XOR operands miscompile at -O0**~~ - **FIXED (Sprint 40)**: root cause was the lexer misclassifying hex literals containing an `E`/`e` digit as hex floats (C99 6.4.4.2: a hex literal is a float only with `.` or `p`/`P`); `0x123456789ABCDEFLL` now lexes as a long long.
- ~~**`-S` asm_emitter opcode gaps**~~ - **FIXED (Sprint 40)**: `OP_ADD_IMM`, `OP_SUB_IMM`, `OP_INC`, `OP_DEC`, `OP_NOT`, `OP_LNOT` all have `-S` emitters on all three backends (the earlier list naming `OP_SUB_INC`/`OP_ADD_INC` was a misnomer - those opcodes do not exist). The Sprint 39 branchless pass's `-S`-safe mask restriction remains valid but is no longer load-bearing.

## Debugging Optimizations
- `--profile-opts` on `./build/bin/zerocc` prints per-pass instruction counts and the `Loops fully unrolled: N` / `Loops partially unrolled: N` totals after the pipeline.
- `ZC_DUMP_IR_OPT=1` (env) dumps the **post-optimization, pre-register-allocation** IR to stderr — the state each pass actually receives/produces (useful for inspecting loop-unroll / LICM / vectorize output). The `--dump-ir` flag (`comp->dump_ir`) dumps a later snapshot during lowering/codegen.

### Sprint 294 OKF Catch-up: Optimizer Landings Without Entries
- **9a562e1d — PASS headers for 28 optimizer pass files**: every pass under `src/zero_cc/opt/` opens with a `PASS:` header comment (name, role, inputs/outputs, invariants) per `docs/coding_style.md`; enforced by `tools/verify/style_check.py`.
- **60f6da2a — Vectorizer guards a latent indexed-access degrade (no failing test)**: `opt_vectorize.c` refuses to vectorize a loop whose indexed access would degrade to scalar gathers when a latent hazard is detected, instead of silently emitting the slower form.
- **c96eb7f4 — SLP keeps scalar producers when packing would orphan an outside reader**: `src/zero_cc/simd/slp/opt_slp.c` no longer packs a scalar producer into a vector bundle when an instruction outside the bundle still reads the scalar value; the pack is skipped so the outside reader keeps a valid definition.
- **007e29fb (Sprint 291) — `opt_vectorize.c` includes `opt_alias.h`**: the vectorizer calls the alias-analysis helpers but relied on a transitive include; the direct include fixes the build under the CI-pinned gcc 15.

## Related Concepts
- Return to [Root Index](./index.md)
- See [Two-Pass IR & Register Allocation](./ir-and-regalloc.md)
- See [Multi-ISA Backends](./isa-backends.md)
- Sprint 314: the pass driver resolves a per-(level, ISA) pipeline from the pass catalog once per run (opt_pipeline_build) instead of testing levels inside the loop; a pass can carry an isa_mask (0 = every ISA) so SVE-only passes can later stay out of NEON/RVV pipelines. No pass has a mask yet, so every ISA gets the same pipeline as before
- Sprint 318: the SVE auto-vectorizer path (`is_sve`: WHILELT loop control, predicated LD1/ST1 and arithmetic, no scalar remainder loop) was already in place from Sprint 207 but had no qemu coverage. New test sve_autovec runs int add/sub/mul, float add and multiply-add, and an int sum over runtime trip counts 0 to 517 (tails included) at -O0 to -O3 and VL 128/256/512, in both modes. Loops that vectorize under `-msve -O3` show `whilelt` in the `-S` output. Integer-sum reductions are not vectorized on the SVE path yet.
- Sprint 319: fixed a miscompile of constant-trip sum reductions on the SVE auto-vectorizer path (`-msve -O3`). The WHILELT/CNT and bound moves inserted ahead of the loop body shifted instruction indices, but the recorded reduction load, store and arithmetic indices were not shifted (`zc_vec_shift_red`), so the array load and the accumulate were dropped and a scalar add stayed; the exit also used the 128-bit Advanced SIMD horizontal add, which sums only four int lanes. `OP_V128_HADD` with cond = 1 now emits an all-true PTRUE and UADDV/FADDV over every lane (`zc_sve_hadd_emit` in sve_hadd_emit.h, shared by the machine-code and text emitters). New qemu test sve_autovec_red (int, float and double sums with tails, VL 128/256/512). Runtime-bound reductions are still refused by the vectorizer on every target.
- Sprint 320: SVE vectorizer cost model and narrow-element fix. A constant-trip loop of at most one 128-bit vector (`16 / element size` elements, `zc_sve_short_trip` in opt_vectorize.h) is no longer vectorized under `-msve`: the vector length is at least 128 bits, so it never runs a second predicated iteration and WHILELT/CNT only add overhead. Also fixed: the scalable path used the 32-bit (or 64-bit) element size for WHILELT, CNT and the reduction exit regardless of the loop, so int8 and int16 loops compared the wrong lane count and miscompiled; the element size now follows `vinfo->elem_size`. New qemu test sve_autovec_short (int8, int16, int32, double, short and long), and sve_qemu.sh asserts a 4-element loop has no whilelt and a 37-element loop has one.
