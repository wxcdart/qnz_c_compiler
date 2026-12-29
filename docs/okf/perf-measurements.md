---
type: Concept
title: Performance Measurements & the JIT-vs-GCC Claim
description: Historical compiler-cost measurements and retracted JIT speed claim, plus recent named-kernel native runtimes and AArch64 guest instruction counts.
resource: concepts/perf-measurements
tags: [performance, profiling, jit, gcc, benchmark, opt-profile, mem2reg, temp-id]
timestamp: 2026-12-29T22:39:30Z
generated: antigravity-agent
verified: engineering-lead
status: active
---

# Performance Measurements & the JIT-vs-GCC Claim

> **All numbers on this page are historical measurements** (host, date/sprint,
> and methodology as noted per section), not current performance claims.
> Do not cite them as present-day speed without re-measuring. Standing guard
> is `make test-perf` (§5).

## 1. "~78x faster than GCC" claim RETRACTED (Sprint 35)

Historical: project host x86-64, gcc 13.3.0, median of 5,
`test/bench/synth_large.c` (861 lines, ~40 functions, ~122 loops).
Compile+run medians then: zerocc JIT -O0 **234 ms**, -O2 3933 ms; zerocc AOT
-O0 326 ms, -O2 4124 ms; gcc -O0 **164 ms**, -O2 **365 ms**. ZeroCC JIT was
slower (~0.7× gcc -O0, ~0.4× gcc -O2); 78× was never backed by methodology.
No page may assert it again; cite this retraction where a claim is needed.

## 2. Per-pass cost then, and fixes it drove (Sprints 35–38)

`--profile-opts` reports per-pass wall time (both JIT/AOT; AOT enable fixed
Phase 4). Historical -O2 passes-only on `synth_large.c`: total 3687.9 ms,
mem2reg 3374.0, gvn 222.7, licm 87.2, others ≤1.44 each. -O1 mem2reg 1088 ms;
-O3 total 4964 ms. CFG migration baseline `87284bd`→HEAD wall: -O0 399→286,
-O1 1470→1071, -O2 3949→3665, -O3 3813→3401 ms (no regression; -O2/-O3 7–10%
faster, pred/succ edges replace per-loop jump pre-scans).

| Bottleneck then | Fix | Historical result |
| --- | --- | --- |
| mem2reg loop promotion ~85% opt time | Sprint 36: one scan/loop, per-slot stats, `max_slot_used` bound | mem2reg 1088→3.2 ms -O1, 3374→13.8 -O2, 4536→15.9 -O3; total -O2 3688→~275 ms; `-dump-ir` -O1 byte-identical |
| GVN ~184–210 ms | Sprint 38: root cause `mf_reset()` rewriting 65536-entry canon table per label/jump/call (447×/function); generation-stamped `CanonSlot`, O(1) reset | gvn →2.3 ms (~80×); total -O2 ~275→~134 ms; IR byte-identical -O2/-O3. LICM (~103 ms -O2) next target then |

Methodology: host wall swings ±50% (load); per-pass in-process
`CLOCK_MONOTONIC` is stable metric; medians ≥5 runs.

## 3. 16-bit temp-id OOB bugs exposed (Phase 4)

Functions >256 temps (ids from `VREG_USER_START`=16, unbounded) broke passes
assuming 8-bit ids: `opt_gvn.c` `g_canon[256]` overflow (corrupted profile
global; all temp storage widened, `g_canon[65536]`); `opt_vectorize.c`
`scalar_to_vec_map[256]` unguarded (`static int16_t[65536]`); LICM
`is_invariant` sized `MAX_LOOP_BODY` but indexed by instruction (sized by IR
count, dynamic `body_indices`). **Lesson: temp-id tables sized for full 16-bit
space or bounds-checked; instruction tables by `ir_get_count()`.**

## 4. Scaling fixes from c-torture stress (Sprints 58–89)

Historical, 3,940-test corpus ([c-torture-gate](./c-torture-gate.md)):

| Sprint | Fix |
| --- | --- |
| 58 | enum constants: open-addressing hash (`limits-enumconst.c`, 100k constants, was linear `strcmp`) |
| 65 | globals: FNV-1a hash vs O(N) `find_global_var` (`types/global_vars.h`) |
| 67 | functions: incremental hash, same-name chains, definition-over-prototype (`limits-externdecl.c` 100k decls, ~5×10⁹ strcmp, 8.6s→0.31s) |
| 89 | giant-function guards `OPT_MAX_BASIC_BLOCKS=512`, `OPT_MAX_INSTRS=8192` bypass superlinear CFG passes, keep linear local (`20090113-2/3`) |
| 89 | regalloc `temp_to_interval[65536]`+`fixed_interval_indices[256]` O(1) (was ~1.7×10¹⁰ iterations, >10s→<0.4s on `20001226-1.c`); statement-local temp recycling in switch/if lowering past 1024 (188,421 temps → peak ~1,050, under 65,534 cap) |

## 5. Compile-perf budget gate (`make test-perf`, Sprint 178)

Ratcheted budgets (`tools/verify/perf_budget.py`, `test/perf/baseline.json`):
bench workloads + `synth_large.c`, 131k-temp churn, cJSON, `deflate.c`,
255k-line `sqlite3.c`, pinned 20-file c-torture sample. Per case/level
(default -O0/-O2): wall (50% tol.) + per-pass `--profile-opts` -O≥1
(max(40%,3ms) tol.; GVN churn jitter 6.5–10.6 ms/12 runs). Median 5 (7
churn/sqlite) after warm run; new case/level/pass not in baseline FAILs;
`--update-baseline` re-records. First ratchet historical: 20/20,
`synth_large -O2` 71 ms wall/41 ms passes (LICM ~30 ms), churn 1.7s,
cJSON -O2 124/28 ms, deflate 111/36 ms, sqlite3 4.5s -O0 / 5.8s -O2.

Reproduce: `./build/bin/zerocc --profile-opts -O2 test/bench/synth_large.c -o /tmp/synth`
(median-of-5 compile+run loop for JIT-vs-GCC matrix).

## 6. Generated-code benchmarks (historical, named kernels only)

### x86-64 native (685–687)

Executable elapsed ms, same-host medians of 8 randomized paired runs after
warmup, checksums matched, GCC 15.3.0. Before→after vs immediately preceding
landed compiler; not JIT/other-platform/general claims.

| Kernel | Level | ZeroCC raw | ZeroCC GNU | GCC |
| --- | --- | ---: | ---: | ---: |
| `copy_loop` (685) | -O2 / -O3 | 275.3→138.3 / 276.0→137.4 | 276.1→137.6 / 276.1→137.9 | 137.0 / 121.6 (no-vectorize 139.3/136.5) |
| `fib_calls` (686) | -O2 / -O3 | 304.3→225.9 / 303.4→226.3 | 357.2→224.7 / 357.0→225.0 | 216.3 / 216.6 |
| `str_scan` (687) | -O2 / -O3 | 170.8→105.4 / 171.7→105.5 | 167.7→105.5 / 167.4→105.7 | 103.9 / 103.8 (`-fwrapv` 104.0/103.9) |

`copy_loop` scalar, forward-overlap preserved. GCC remained faster on fib.
`str_scan` signed overflow: timing/checksum not a correctness oracle;
independent fixture `test/isa_qemu/103_scan_cursor.c` checked 354,960 defined
cases. Matchers/fallbacks: [optimization](./optimization-passes.md).

### AArch64 (682, 684, 756)

- `matmul` (682): four-column NEON tile 38.1 vs 55.7 ms prior, native
  Neoverse V3; structured LP64 accesses, not discarded alignment-sensitive load.
- `struct_update` (684): adjacent reads → non-writeback `LDP`, QEMU guest
  trace 3,984→3,728 insns (6.4%) both emitters -O2/-O3, stores unmoved.
  **Not native wall time**; strict-alignment system test, 8B-not-16B buffers.
- Fixed byte loops (756): 128B/4KiB/64KiB fills/copies -O2/-O3 raw+GNU,
  24 cells median paired 0.321–0.453× prior loop, 216/216 footprint checks,
  −72B text both paths; baseline `4e73b29d`, measured `789ca7eb`, pinned CPU.
  Repeated fixed-array ops only — not runtime-trip/overlap/whole-program claims.

### x86-64 re-measure vs gcc -O2 (Sprint 1399, 2026-12-29)

All nine `test/runperf` kernels, zerocc -O2 vs GCC 15.3.0 -O2, same
host (shared-CPU VM, so absolute ms drift; ratios from 10 randomized
paired runs, median, checksums matched). Before = main `a07b1a5a`.

| Kernel | ratio before | ratio after | note |
| --- | ---: | ---: | --- |
| copy_loop | ~1.00 | 1.02 | parity (gcc vectorizes only at -O3: 1.84× there) |
| fib_calls | ~1.00 | 1.03 | parity |
| hash64 | 1.00 | 1.00 | parity |
| matmul | 0.77 | 0.72 | zerocc faster; text 1177→1183 B, ceiling raised |
| qsort_cmp | 1.01 | 0.98 | parity |
| sieve | 1.29 | 1.18 | LICM global-address hoist (below) |
| str_scan | 1.03 | 1.02 | parity |
| struct_update | 0.86 | 0.85 | zerocc faster |
| sum_count | 1.60 | 1.58 | worst gap, see below |

Slice landed: LICM now hoists address materialization
(`OP_MOV_GLOBAL`/`OP_LEA_RIP`/`OP_LEA`) under a renamed fresh dest.
Sieve's inner loop rematerialized `lea comp(%rip)` every iteration
because lowering reuses a scratch temp for the global base and the
Sprint 563 zero-trip guard refused the hoist; sieve 142.7→131.2 ms
paired median. Text sizes unchanged except matmul +6 B (register
shuffle, runtime not worse; `ci_ceiling.json` matmul 1177→1183).

Worst remaining gap is `sum_count`, isolated to `cnt`
(byte-compare count reduction): 2.72× vs gcc, which vectorizes it;
the conditional i64 `sum` half is at parity (1.01×). The vectorizer
refuses `cnt` ("mid-body condition" class); byte-compare reduction
vectorization is the named next slice, not done here. Sieve's
residual 1.18× is inner-loop shape (indexed addressing, immediate
byte store, loop rotation) vs gcc's 4-instruction loop.

### x86-64 loop-header alignment (Sprint 1411, 2026-12-29)

Sieve's residual was layout, not inner-loop instruction count.
Hand-edited asm probes (15 randomized paired runs, checksums
matched): a gcc-shaped inner marking loop alone (indexed byte store,
direct IV add, rotation) gained nothing, and removing the
rematerialized `$1`, the address add, or the IV copy chain
individually was neutral; aligning only the outer scan loop header
to 16 bytes moved sieve 129.0 -> 114.9 ms paired median (gcc -O2
113). Slice landed: both x86-64 emitters pad backedge-target labels
to a 16-byte boundary at -O2+ (raw long-NOP sled, text `.p2align 4`),
the `-falign-loops` shape gcc uses; labels record after the pad.
Sieve paired median 129.7 -> 118.1 ms vs gcc 110.6 (1.17x -> 1.07x)
on the shared-CPU host; struct_update and matmul also improved in
min-of-15, the other kernels were neutral within noise. Cost is
text: +9..+58 B per runperf kernel (sieve 448 -> 474 B), ceilings
raised accordingly. Inner-loop shape (indexed addressing, immediate
store, rotation) remains a named residual, now worth ~1-2% by the
hand-asm probe, not the 18% the 1399 note attributed to it.

### RVV kernels vs cross gcc (Sprint 1400, 2026-12-29)

No RISC-V hardware here: perf is text/instruction counts vs
`riscv64-linux-gnu-gcc` 13.3 `-march=rv64gcv -O2` plus QEMU checksum
runs (qemu wall time is not speed). GCC 13 has no RISC-V
auto-vectorizer, and zerocc `-mrvv` also emits no vector code for any
of the nine runperf kernels (value-chain / store-shape refusals), so
both sides are scalar: zerocc text is 1.6–3.1× gcc (copy_loop 841 vs
301 B, sum_count 1189 vs 393 B, fib_calls 397 vs 247 B). The dominant
overhead is scalar loop shape, not vsetvli: parameter slots reload
from the stack every iteration and int values re-extend
(`slli/srai` pairs), where gcc keeps parameters in registers.

Slice landed: LICM rename-hoists invariant stack-slot loads (the
Sprint 1399 mechanism), and an indirect store no longer blocks the
hoist when the slot address is never taken. Probe loops
(riscv64 `-mrvv` -O2): `scale` bound/pointer reloads leave the loop
(only the multiplier slot reload remains), vectorizable `add`
41→38 static instructions, `sadd` 39→36; kernel text moves −4…+24 B
(hoisted copies where a reload remains in another loop). QEMU
checksums match gcc/x86 for copy_loop, sieve, sum_count,
struct_update, matmul.

Residuals, named not done: runtime-scalar splat in the vectorizer
(`d[i] = s[i] * k + 1` refuses the value chain, so copy_loop never
vectorizes on RVV or x86; landed Sprint 1410, below), vector-loop
overhead when it does fire (~25 instructions/iteration for `add`,
splat and address recompute in-loop), and parameter-slot promotion
on non-x86 targets. LMUL stays 1: emission overhead, not LMUL, is
the measured gap.

### copy_loop runtime-scalar splat (Sprint 1410, 2026-12-29)

`scale` (`d[i] = s[i] * k + 1`, runtime `n` and `k`) now vectorizes:
the invariant integer scalar is broadcast once before the loop and
fixed-width emission pins to 128 bits (gcc -O2 stays scalar; gcc
vectorizes only at -O3, with an SSE2 `pmuludq` sequence). The loop
also reaches the vectorizer in rotated guard + do-while form once
the counter is promoted, so rotated runtime-bound loops are admitted
with an inserted header test and remainder entry guard. Same host
(shared-CPU VM, absolute ms drift), GCC 15.3.0, checksums matched;
before = main `c87ae726`, 10 randomized paired runs, median; after =
20 randomized paired runs, median of per-round ratios.

| Level | zerocc before | gcc before | ratio before | zerocc after | gcc after | paired ratio after |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| -O2 | 488.5 ms | 446.6 ms | 1.09 | 321.3 ms | 417.9 ms | 0.75 |
| -O3 | 481.3 ms | 294.0 ms | 1.64 | 302.7 ms | 218.5 ms | 1.40 |

Text (object `.text`, whole kernel): zerocc 789→978 B (vector loop +
scalar remainder + broadcast; `ci_ceiling.json` copy_loop raised
783→978), gcc 360 B (-O2) / 827 B (-O3). Residuals: float/double
runtime scalars, mixed widths, reductions, 256/512-bit runtime
broadcast, and in-body invariant arithmetic still refuse; the -O3
gap is width (128-bit pinned vs gcc's SSE2 sequence at parity of
lanes but tighter loop shape).

### Ceiling update for Sprint 1400 (Sprint 1414)

The Sprint 1400 LICM change grew five x86-64 -O2 kernels past `ci_ceiling.json`
and turned hosted CI red. By maintainer decision the ceiling moved instead of
the code: copy_loop 783→789, qsort_cmp 806→855, str_scan 799→805,
struct_update 961→978, sum_count 1024→1030 bytes. Run time was not re-measured.
### sum_count byte tally SWAR (Sprint 1409, 2026-12-29)

The 1399 worst gap, `cnt` (`c += (p[i] == ch)`, unsigned char data,
i32 bound/index/key), is the Sprint 663 closed scalar tally: lowering
emits a pointer walk, so the vectorizer never sees a countable loop
and its mid-body-condition refusal is not the operative gate. Slice
landed in the closed kernel (`x86_scalar_reduce.h`): a SWAR main loop
counts 16 bytes per iteration in two 64-bit words
(`((t - ones) & ~t & highs) >> 7` per word, byte-lane accumulator
flushed every 127 iterations so no lane carries), the scalar loop
stays as tail, keys outside [0, 255] return 0 without reading, and
only whole chunks inside `[p, p+n)` load. No new IR op; both
emitters and JIT share the scalar ops. Regression
`test/jit/byte_tally_swar.c` (chunk/block boundaries, unaligned
starts, out-of-range keys, null with n <= 0).

Paired medians, 21 randomized interleaved runs, same shared-CPU host,
zerocc -O2 vs GCC 15.3.0 -O2, checksums matched (absolute ms drift
with host load; ratios are the signal). Isolated `cnt` over 1 MiB,
400 calls: before 293.1 ms, after 73.2 ms, gcc 104.6 ms — 4.0x
faster than before, 0.70x gcc (gcc widens bytes to dword lanes).
Whole `sum_count` kernel: before 229.6 ms (1.36x gcc), after
171.0 ms, gcc 168.9 ms — parity, the conditional i64 `sum` half now
dominates. Text: sum_count object 1030 -> 1608 B; `ci_ceiling.json`
sum_count 1030 -> 1608 (the other kernels' growth since 1399 was
ratcheted by Sprint 1414).
Residuals: signed-char / long-bound / uchar-key tallies and the
`if (p[i] == ch) c++` form do not match the closed shape and stay
scalar; SSE2 pcmpeqb/psadbw would need a runtime byte splat the IR
does not have yet (1410's runtime-scalar splat work is the seam).

## Related
- [Optimization Passes](./optimization-passes.md)
- [IR & Register Allocation](./ir-and-regalloc.md)
- [Build & Verification](./build-and-verification.md)
