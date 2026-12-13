# In-flight work

Fetch `origin/main` before claiming or updating work. This file is the shared snapshot at that commit. Publish the claim before editing code, through the maintainer or an authorized fast-forward update. If Git rejects the push, refetch and recheck numbers and scope before retrying. Update the row when scope, status, or queue position changes; on landing, record the commit if another sprint depends on it, otherwise remove the row.

**Transition:** Unused sprints 522–539 are reserved for the `develop` agent until that crew has rebased onto the version with this registry and switched to claiming here. Keep its already-used sprint numbers; never reuse them. The maintainer coordinates claims out of band until the switch.

| Stream | Sprint | Owner | Scope | Base SHA | Status | Landing order |
| :--- | ---: | :--- | :--- | :--- | :--- | :--- | :--- |
| Scalar conversions | 493 | Sprint 493 lead | Float and complex to scalar conversions, including SROA | `1b5ccdb6` | In flight; revalidate against Sprint 521 before landing | After 495 |
| Compound assignment | 494 | Sprint 494 lead | Compound-assignment sibling fixes | `1b5ccdb6` | In flight; gates passed on Sprint 500; revalidate on the new base | After 493 |
| Developer workflow | 495 | Sprint 495 lead | Parallel-work rules and this list | `f191df81` | Landed with this snapshot | Before 493 and 494 |
| Self-host stage 1 | 496 | Stage-1 lead | Pointer-to-array member typing and compatibility (semantic/type checks and focused tests; excludes complex conversions) | `65505727` | Investigating | Maintainer queue |
| Self-host stage 1 | 497 | Stage-1 lead | Audit translation-unit discovery: treat the included ARM emitter fragments as fragments, not standalone units | `65505727` | Investigating | Maintainer queue |
| Self-host stage 1 | 498 | Stage-1 lead | RISC-V32 backend initialization: untracked IR temp; exact fix scope under investigation | `65505727` | Investigating | Maintainer queue |
| Self-host stage 1 | 499 | Stage-1 lead | Preserve repository-relative object paths to avoid basename collisions in `tools/toolchain/build_stage1.py` and `tools/verify/self_host_cycle.py` | `1e0e0359` | Investigating | Maintainer queue |
| Develop | 520 | Develop lead | Complex-to-scalar conversion family | `1b5ccdb6` | Landed as `22e02666` | Landed |
| Develop | 521 | Develop lead | Complex long double layout and marshalling | `22e02666` | Landed as `f191df81` | Landed |
| Develop | 522 | Develop lead | Index-LHS and atomic complex compound assignment | `f191df81` | Landed as `1e0e0359` | Landed |
| Develop | 523 | Develop lead | M2 uniform reaching-use counting across the three forward scans (promote_locals forwarding, compare-branch fusion, immediate fold) | `a8f6536a` | Landed as `244a4320` | Landed |
| Develop | 525 | Develop lead | Unsigned relational compare fusion (cond 6-9) in post-regalloc fusion + per-backend jcond tables/twins; excludes scalar conversions, compound assignment, self-host files | `84a28890` | Landed as `d6b562fd` | Landed |
| Driver sanitizer | 540 | CLI leak lead | Free response-file argv and token-buffer storage on all driver exits; focused response-file/LSan regression (`src/main.c`, private `src/zero_cc/driver/response_args.h`, driver verifier, docs) | `0d6d7500` | Investigating | Ahead of 496-499; maintainer queue |
| Variadic ABI | 541 | Case 47 lead | Preserve packed LP64 integer-complex va_arg components (varargs lowering and focused regression); excludes caller ABI, ILP32, floating and two-slot values, and QEMU skip counting | `00bb4ec7` | Investigating | Maintainer queue, after 493 |
| ISA verification | 542 | QEMU runner lead | Count only eligible strict QEMU comparisons after existing per-ISA opt-outs; preserve failures for missing or failed eligible comparisons and add runner coverage. No compiler/runtime changes or new skips. | `64bcfa69` | Investigating | Maintainer queue, after 541 |
| Host sanitizer | 543 | SVE test leak lead | Release the test-owned compiler fixture and text buffer on every exit in `test/unit/sve_pred_emit_test.c` and `test/unit/sve_pred_spill_test.c`; preserve SVE encoding assertions. Test harness only; no compiler/runtime changes, sanitizer flags or skips. | `e6f60ec1` | Investigating | Maintainer queue; independent of 540 and 496-499 |
| Host sanitizer | 544 | JIT fixture lead | Remove incidental dynamic-libc calls in `test/jit/licm_store_hoist_exit_test.c` and `test/jit/loop_idiom_widen_test.c` while preserving both optimizer regression checks. Test fixtures and supporting docs only; no optimizer, symbol lookup, sanitizer settings, or exclusions changes. | `ca0146c8` | Investigating | Maintainer queue; independent of 540 and 496-499 |
| Develop | 531 | Develop lead | Array-member family miscompiles: typedef-array member layout/init, __float128/_Decimal128 array-member initializer, 2-D LD array-member local init; excludes pointer-to-array member typing (496), CLI leak (540) | `ca0146c8` | In flight | Develop queue |
