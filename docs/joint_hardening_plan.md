# ZeroCC joint-hardening plan

*Published in Sprint 918 (2026-12-20); updated in Sprints 941, 942, 947, 994, 1029, 1033, 1046, 1059 (Joint 9 added), 1060 (Step 0 compressed), 1062, 1111 (review refresh), 1112 (Sprint 780 ratification), 1152 (PIC-lite staged design, then in Joint 5), 1187 (PIC-lite split out as Joint 10), 1221 (readability folded in,
board refresh), 1287 (Joint 11 added), and 1296 (external-critique review:
Joints 12–13 added, closure rule and Joint 11 sequencing recorded).*

*Progress reviewed on 2027-01-02 after Sprint 1655 (docs refresh Sprint 1657). Fetch `origin/main` and
read the generated [IN-FLIGHT.md](../IN-FLIGHT.md) index (claims in `in-flight/NNN.md`) for live claims and landing order before
claiming a slice. Only overlapping claims block that slice; unrelated work
need not wait.*

## Thesis

The neighborhoods are well designed; the bugs cluster at the joints — places
where one decision is re-derived independently by several paths (caller vs
callee vs trampoline vs `va_arg`; JIT vs raw AOT vs text AOT; brace init vs
scalar init vs static-local init; virtual header vs sysroot header). Each
local fix is correct and the next sibling shape breaks, which is the
whack-a-mole pattern. The remedy is not a rewrite. For each joint:

1. **Inventory first** — every decision site, tabulated against the shapes it
   handles, marking duplication and divergence. No behavior change.
2. **One declarative table / one evaluator** — the decision made once,
   consumed by every path. Extraction slice changes no behavior.
3. **Differential gate before and after** — GCC split-TU interop
   (zerocc→GCC, GCC→zerocc, zerocc→zerocc) or JIT/raw/text parity, across
   O0–O3, wired into CI so the sibling shape is caught by a gate, not a probe.
4. **Small gated sprints.** Follow [AGENTS.md §9](../AGENTS.md#9-working-in-parallel)
   and [the style guide](coding_style.md). Claim the slice before editing and
   record the candidate commit, tree and results for its required gates.
   Checkpoint the patch and gate ledger at each milestone. After a rebase,
   carry previous results only when the delta is Markdown-only and the
   compiler SHA-256 is unchanged. If code, tests or build inputs change,
   rerun affected gates on the exact candidate tree before pushing.

**Readability is folded in, not a joint (Walter, 2026-12-24).** Readability
is not a decision re-derived at multiple sites; it is the result of the
joints above, and a readability joint would become a grab-bag competing
with bug work. It is carried by three standing rules inside the existing
joints instead:

1. **Split-on-touch under the file-size ceiling.** The coding-style soft
   limit (1500 lines, SIZ001 baseline ratcheting down) is the ceiling;
   when a sprint grows an oversized file (`virtual_headers.h` at ~999 KB /
   6,458 lines of mostly embedded header text, `call.c` at 3,841 lines of
   logic), split whole related functions or header families into a module
   named for its job in that sprint or a named follow-up — never raise
   the baseline to make a file fit.
2. **File-header contracts.** Each large file states at its head which
   decision it owns and what it must not re-derive, mirroring its joint
   section here; consumption sites name the interface they consume.
3. **Generated tables over hand-written repetition.** Where a joint's
   decision is a table, generate the repetitive surface from it (opcode
   registry already does this; Joint 4's generated header declaration
   tables are the next instance) instead of hand-maintaining copies.

Each joint's done criteria already imply the rest: one funnel, old copies
gone, interop checks passing.

**Formal verification and validation (V&V) is a cross-cutting assurance layer, not a joint or neighborhood (Sprint 1501).** Like readability, formal V&V is not one duplicated decision path and would become a grab-bag if treated as a joint. It strengthens Step 3 ("mechanical invariant / differential gate") across existing joints without requiring a CompCert-style mechanized compiler rewrite:

1. **SMT translation validation on ZIR (Alive2-style) — attaches to Joints 6 & 14.** Dump canonical IR before and after each pass via `--emit-zir` and prove refinement (`pre_IR ⊑ post_IR`: preserved defined behavior, traps, memory writes, width marks, strict IEEE-754) with an SMT solver across arbitrary inputs rather than hand-picked examples.
2. **Executable ZIR reference semantics & property fuzzing — attaches to Joints 6 & 14.** A small reference interpreter for ZIR (`interpret(pre) == interpret(post) == native_exec`) paired with UB-free C and ZIR differential fuzzing (`fuzz_diff.py`, Csmith/YARPGen-style generators).
3. **Solver-checked placement tables & encoder/decoder verification — attaches to Joints 11 & 13.** Mechanically check ABI placement tables for non-overlap, alignment, and caller/callee/`va_arg` symmetry, and verify raw instruction encoders against independent ISA specifications and disassemblers (extending `avx512_diff.py` and `riscv_enc_check.py`).

**Closure rule (Sprint 1296).** A joint closes only when its mechanical
invariant or single-consumer contract is enforced — a guard that fails
loudly (Joint 8's freeze), one classifier every boundary consumes, old
copies deleted, differential gate in CI. An empty claimed queue is not
closure: Joints 1 and 2 closed their queues while consumers still
re-derived placement, which is why Joint 11 exists. A joint whose queue
empties without the invariant stays open with the residual named.

## Step 0: Clear only overlapping claims — done

Step 0 is complete and its overlapping claims no longer block any structural slice (history in `git log`, `docs/CHANGELOG.md`, and the OKF log): 905 and 906 landed; 907 closed as cannot reproduce, reopening only if the original `BF` declaration and `make_bf`/`use_bf` bodies, or an equivalent reproducible case, become available; 917 landed 2026-12-28 (native MinGW Win64 unwind test in CI, not a dependency for the other tracks); and Sprint 780's abbreviated-gate final rebase after four livelocked full regates, although the incoming movement overlapped (CI passed), was ratified as an instance by Walter on 2026-12-23, with abbreviated-on-overlap explicitly rejected as precedent (the landing lease and gate cache remove the livelock that forced it) — read-only inventory can run in parallel, and before editing, let overlapping claims land or agree on non-overlapping file and test boundaries.

## Joint 1 — ILP32 ABI placement (AArch32 + RISC-V32)

**Evidence.** ILP32 `struct{__int128}` by value returns 0:0 on AArch32 and
loses the hi word on RISC-V32; earlier: 9th/10th double params read 0
(fixed 575), AArch32 HFA and `_Float16` placement each needed separate
caller/callee/variadic fixes (596/598/600/611/612), vector `va_arg` routing
(577), wide-bitfield RMW/div (856/861), ILP32 wide vector-lane div/rem (879), AArch32 128-bit vector return lanes (887). 897 (ILP32 128-bit brace init) landed, and three more ILP32 calling-path
splits landed after it: 901 (RV32 indirect typedef `long long` in
`a2:a3` vs `a1:a2`), 902 (RV32 capturing trampoline reloading the saved `a1`
word twice), 903 (AArch32 capturing trampoline dropping the trailing stack
int after a `long long` pair) — caller, indirect, and trampoline paths each
re-deriving pair placement, exactly this joint; their board rows note this
completes the three claimed fixes, not the extraction. 64-bit assumptions leaked into the
value model, then each ABI shape got patched per path.

**Target.** One declarative placement table with *per-ISA rule rows* —
AArch32 even-pair/no-split and RISC-V32 named `long long` packing genuinely
differ; do not merge them into one rule with flags. Shared by caller, callee,
trampoline, `va_start`/`va_arg`, group/sret, and stack-overflow paths.
923 (AArch32 fixed integer-pair placement extraction) landed `ce870930`
as the first slice of this extraction; its own push CI `ilp32` job
failed at the AArch32 fixed integer-pair split-TU interop step, but
that step passes in CI from 926 (`00f39568`, GNU-text ARM/Thumb
interworking — another caller/callee joint sibling: ELF symbol typing
re-derived per emitter) onward through 922, so the extraction is
CI-confirmed at the later tip, not on its own run (see Step 0). 924
(RISC-V text large-frame `s0` save) landed as text/raw prologue
parity, adjacent but not placement.

916 is the same joint in miniature: builtin `va_list` was sized from an
incorrect numeric ISA rather than target pointer width, breaking the strict
RV64 gate until sized as five target pointer slots — type layout re-derived
per path instead of from one target description. Record target size and
alignment explicitly in the ABI inventory. In 923, callee saves and the
capturing trampoline share the fixed pair rule; outgoing placement stays
independent as a differential control. Keep that control until a separate
caller, return or variadic slice has its own coverage.

**Gate.** GCC differential matrix, split-TU zg/gz/zz: scalar, 64-bit pair,
`__int128`, `_Complex`, HFA, vector, struct args and returns; variadic tails;
indirect calls; stack overflow; O0–O3; raw and text. Note GCC rejects
`__int128` on ILP32, so those rows use expected-value oracles, not GCC
differential — say so in the fixture, don't fake an oracle.

**Done when** a new argument class is added by adding table rows, and the
matrix fails if any one path disagrees.

**Inventory (Sprint 994, read-only, base `5de51ed0`).** A pure placement
layer already exists — `src/zero_cc/ir/lowering/abi32.{h,c}` (Sprint 462):
`abi32_assign` (whole-signature locations), `abi32_ret`,
`abi32_a32_take_i64_pair` (923), `abi32_a32_take_vfp`. Adoption is the
gap, not the table shape:

| Decision site | AArch32 today | RISC-V32 today |
|---|---|---|
| Caller fixed scalar/pair | `call.c` pair via `abi32_a32_take_i64_pair`; rest inline cursor math | `call.c` inline; named pairs split at a7 (`rv32_named`), variadic even-pair/no-split inline |
| Caller FP/HFA/group | `a32_vfp_groups.h` + `call_fp_slots.h` via `abi32_a32_take_vfp`; whole-FP-sequence `abi32_assign` only in `mc/call.c` and `aarch32_asm.c` text path | soft-float: FP as core words inline in `call.c`; no `abi32_assign` consumer |
| Callee param save | `a32_param_save.h` pair via shared rule; groups via `a32_vfp_groups.h` | inline in `core.c` |
| Variadic / `va_arg` | `varargs.c` pair + VFP via shared helpers | inline in `varargs.c` |
| Trampoline | `isa/tramp_stub.h` pair + VFP via shared helpers | inline in `isa/tramp_stub.h` |
| Return / sret | `ret_regs.h` + `complex_abi.c`; `abi32_ret` has **no callers** | same, inline |
| Complex classification | `complex_abi.c` per-shape (Joint 2 input) | same |

Argument classes for the 995 matrix rows, per ISA separately: int32/
pointer, int64 pair (named/variadic/stack-split boundary), float,
double, `_Float16`/`__bf16`, HFA 2-4, vector 8/16B, struct 4/8/12/16/>16B
(sret), union 8B, `_Complex float/double/long double`, `__int128`
(expected-value oracle), indirect call, capturing trampoline, stack
overflow tail. This table describes the 994 inventory baseline, not the
post-extraction consumer list.

**Landed since the inventory.** 995 (`b35e9250`) added the split-TU ILP32
matrix with a known-wrong ratchet and expected-value `__int128` oracles.
996 (`49299bc4`) moved AArch32 composite word placement into shared
`abi32` helpers used by caller marshalling and callee saves. 997
(`13c0a10a`) added separate RV32 rule rows and shared register-count
constants; it did not rewire all common consumers. 999 (`1b5baeda`)
fixed AArch32 call-dense pair high-word corruption. 1023 (`06ac0caf`)
fixed the RV32 in-place `mul64` spill alias in both emitters; it is not
return-placement adoption.

**Closeout at `3d7304be` (Sprint 1045).** The mapped migration landed.
1022 (`5a97b557`) removed the known-wrong matrix ratchet, and 1024
(`70374fd6`) wired selected return consumers to `abi32_ret`. Both were
Develop work and are closed. 1030 repaired ILP32 variadic baseline
regressions. 1034/1035 repaired fixed and variadic capturing callbacks;
those fixes do not imply that every trampoline signature uses one planner.

| Decision site | Shared placement in production | Local work and remaining placement |
|---|---|---|
| AArch32 fixed caller, callee and trampoline | Plain VFP slot selection shares the lane allocator; raw and text use the same call-slot adapter (1037). Fixed composite group paths and the trampoline share the word-placement helper (996, 1038). Fixed integer pairs already share `abi32_a32_take_i64_pair`. | Group and emitter adapters keep spills, lane moves and frame offsets local. The fixed integer helper and the base-PCS pair row still spell out equivalent normal-cap no-split arithmetic separately. The whole-signature `abi32_assign` production entry is the plain AArch32 FP call-slot fallback, not a universal planner. |
| AArch32 variadic caller, callee, `va_start` and `va_arg` | Ordinary base-PCS integer/double pairs share the row across placement and cursor consumers (1031). Recognized unnamed 8-byte, 8-aligned non-HFA records/unions and vectors share that row between the caller and address-form `va_arg` (1045). | The caller owns dummy moves; `va_arg` owns actual runtime cursor reads/writes and scalar loads versus address-form results. Scalar and address-form cursor IR still have parallel implementations. Named composite counting, unrecognized shapes, nonstandard caps, complex and other widths/alignments retain separate routes. See the named-record finding below. |
| RV32 caller, callee, variadic paths and fixed trampoline | Named scalar pairs (1039) and `float`/`double` after the FP window (1040, 1042, 1044) use named word/pair helpers at the applicable caller, callee, `va_start` and fixed-trampoline sites. Named pairs may split at a7; a wholly stacked scalar pair aligns. Unnamed scalar pairs share an even-register/no-split recipe between caller and `va_arg` (1041). | Unnamed arguments have no named callee or fixed-trampoline slot; variadic captures preserve a separate forwarding chain. FP bit copies, dummy-word emission, frame offsets, unsupported shapes and nonstandard-cap fallbacks stay local. Two-word aggregate placement is not the named scalar rule. |
| ILP32 return and hidden result | `abi32_ret` supplies selected placement: caller materialization of 8-byte vectors, RV32 two-leaf FP record placement, and the packed-lane decision for caller `_Complex float` (1024). Hidden-result selection shares `zero_cc_abi_type_uses_sret_var` through the call/callee/trampoline adapters. | Other result shapes still use their existing short-vector, HFA, complex or scalar helpers and target-specific moves. The scalar-i64 `abi32_ret` adapter has no production callers. Do not count these as a full return-table conversion or merge shape classification into placement. |

**Separate finding — fixed.** Sprint 1047 (`f16fd878`) fixed the named AArch32
8-byte, 8-aligned record `va_start` alignment gap by counting the base-PCS
register or stack hole when scanning a named two-word aligned record. After
the 1045 closeout, Sprints 1048 (`e112d320`, RV32 fixed single-float records in
FP registers) and 1049 (`e726193b`, RV32 named variadic float pairs in FP slots
with `va_start` cursor accounting) also landed.

**Verification boundaries.** A fresh strict local `ilp32_matrix.py` run on
`3d7304be` / tree `10df411d` passed 56/56 at O0 through O3 (AArch32 and
RV32, GCC control and raw/text ZeroCC builds in both mixed directions:
32 mixed cells). No skips or expected-failure ratchet. On the same compiler
and test inputs, the 1045 strict local QEMU corpus passed 792/792 at O2,
plus 10/10 in the O3 subset, and focused AArch32 fixtures 31/71 passed
16/16. Hosted CI configures focused AArch32 fixed-pair and Thumb interop,
ILP32 shift interop, ILP32 smoke fuzzing, and strict five-ISA raw-AOT QEMU
(full O2 plus the two-file O3 subset). It does **not** run the full GCC
split-TU ILP32 matrix. These are workflow definitions, not a hosted run
result for this closeout.

## Joint 2 — Complex / HFA / vector classification (all ISAs)

**Evidence.** Fixed-signature HFA arg *and* return was broken on AArch64 and
RISC-V64 (split-TU; zerocc/zerocc passes, which is why internal tests missed
it) — two-float records fixed per ISA in 885/886, which is the pattern, not
the cure; external vector ABI: AArch64 16-byte (866), AArch32 16-byte return
(887), AArch64 8-byte (888, CI test-job red tracked by 904); scalar complex returns needed 859
after per-ISA lane fixes. Classification is re-derived per shape, per ISA,
per direction, and each fix lands shape-by-shape.

**Target.** One classification function — scalar / pair / HFA / vector /
group / sret, with lane layout — consumed by arg, return, variadic, and
`va_arg` paths on every ISA. Half-HFA return stays excluded (GCC is
self-inconsistent there); record the exclusion in the table, not in prose.

**Gate.** Split-TU GCC interop matrix, all ISAs, both directions isolated
(arg-only and return-only fixtures — combined fixtures hide which direction
broke), variadic tails, function-pointer calls.

**Progress through Sprint 1051 (`9916ab66`).** The claimed Joint 2
classification queue has landed. This closes that queue, not every ABI
discrepancy or every consumer in the target above.

| Landed slices | What they share or preserve |
|---|---|
| 1004/1005 (`d1c4a7ac`, `72444d51`), 1007 (`737be0d9`), 1008 (`743f2809`) | AArch64 fixed two-float HFA argument and return classification, RV64 fixed two-float lanes and fallback, and AArch64 variadic HFA shape classification. |
| 1009 (`011d07a7`), 1010 (`55631ab4`), 1025 (`20b03279`) | Typed short-vector lanes; AArch64 D/Q distinction and AArch32 fixed `d0`/`d1` versus true variadic `r0`–`r3` 128-bit returns. |
| 1012 (`ec8cc8c2`), 1013 (`98739719`), 1014 (`bb72bb84`), 1015 (`eeaad8ce`), 1016 (`718f460d`) | Common boundary layout for complex, HFA, scalar/pair, aggregate groups/hidden results, and short vectors respectively. Target-specific placement and calling conventions remain distinct. |
| 1050 (`788e1dc6`), 1051 (`9916ab66`) | AArch64 fixed two-double HFA D-lane argument/return classification (1050) and shared flat FP record shape predicate across the three Joint 2 paths plus RV32 lane-descriptor reuse (1051), keeping ISA-specific eligibility and fallback distinct. |

1016 passed 1,064 local focused checks, including isolated argument and
return comparisons, and 792 strict local QEMU comparisons. Both local
ILP32 matrices passed 56/56 with the existing ratchet unchanged. Half-HFA
returns stay excluded; pre-existing mixed-compiler failures are separate
repros, not fixed or newly claimed here. Sprint 1028 (`c52a36de`) restored
the hosted RV32 musl QEMU reference.

## Joint 3 — Initializer and address-expression evaluation

**Evidence.** Brace-init nested-cast offsets (840, seven bugs in one fixture),
static-local sibling relocs dropped by IPO (854), grouped static initializers
(860), null-base member offsets (863), file-scope compound-literal struct
init giving `[3 0]` and `&(struct S){3,4}` broken at file scope while local
forms pass. Grouped static array-pointer relocations (929) and union
member reinitialization on designated member switches (932) landed; both
are evidence for this joint, not a unified evaluator. Sprint 905 adds landed
coverage for full-width automatic brace initialization; include it in the
form-by-scope inventory. Sprints 933 and 906 concern bit-field precision and
conversion, not initializer coverage. The closed 907 report is not evidence
of an ABI bug. Each initializer form still has its own evaluator and reloc
path per output mode.

**Target.** Single address-expression evaluator for brace / scalar /
file-scope / static-local / compound-literal forms, producing one reloc
representation consumed by JIT, raw AOT, and text AOT. Mirror-coherence and
dead-global stripping must consult the same reloc set — a reloc target is
live by construction, not by a second scan remembering to keep it.

**Gate.** One differential fixture family run JIT/raw/text at O0–O3, with
sibling shapes generated from the inventory table (form × scope × output
mode), not hand-picked.

**Inventory and progress through Sprint 1109 (`270c6442`).** Sprint 1062
established the 44-pair differential matrix (`tools/verify/initializer_diff.py`)
and [form-by-scope map](joint-3-initializer-inventory.md). Both baseline
mismatches are fixed — `compound-copy/static-local` (1063, `22ef3f4a`) and
`readonly-offset/file` (1064, `209aeb55`) — and the strict matrix passes with
no known-failure ratchet. Shared producer/consumer migration landed through
1086: single relocation boundary (1065, `2a45e55d`), mirror capture derived
from committed edges (1076, `633a0a2b`), shared symbolic string
address/materializer (1077, `79a306c1`), compound-record pointer leaves (1078,
`f759b1e6`), shared named-object selectors (1079, `2fc360e8`), grouped static
lvalue addresses (1080, `bb212197`), split-TU LTO array-address lowering (1081,
`ca5a590e`), non-const automatic static-record diagnostics (1082, `7ac53803`),
and typed grouped record-array arrow offsets including enum constants and
integer products (1083 `673b0cc6`, 1086 `48e0198b`), and the checked-offset
run through grouped integer offsets on file-scope named lvalue addresses
(1109, `270c6442`). **Complete at `eae74ea3` (Sprint 1136, 2026-12-23):** all 456 checks in
the standalone probe pass, including the 48 that originally failed, and
all eight invalid-subtraction checks reject as expected. Joint 3 joins
Joints 1, 2, and 8 as closed; reopen only on a new instance of the class.

## Joint 4 — Virtual headers and sysroot precedence

**Evidence.** Virtual `ctype.h` missing `isblank`/`isascii` (869);
virtual `math.h` missing `isfinite`, `fma*`, `lrint*`, `llrint*`
(implicit-declaration warnings, then link failure) — fixed per-name in 891;
glibc `wchar.h` did not parse on the default path — fixed in 892
(`__gnuc_va_list` typedef); `u"..."` literals truncated — fixed in 893;
virtual `pwd.h` missing POSIX account enumeration (`setpwent`/`getpwent`/`endpwent`,
exposed by OpenSSH probe 1052, fixed in 1054 `6dcc7d51`); virtual `errno.h`
missing constants (fixed in 1074).
Each was found by probe, not by a coverage gate. Header shadowing means a
missing declaration is a silent miscompile risk, not a build error.

**Target.** Generated declaration-coverage check: every declaration in the
corresponding musl header is either provided by the virtual header or listed
as an explicit exclusion with a reason. Implicit declaration of a known libc
name is a gate failure. Keep the framing straight: the bundled no-GCC path
already uses musl as the math library with ZeroCC's own linker — this joint
is about declaration coverage and precedence, not vendoring a libm, and a
green GNU-interop run never stands in for the bundled path.

Separate the header and runtime contracts by platform, not ISA alone:
Linux uses the musl reference for its bundled route; a bare-metal board
uses its supported `zero_rt`/BSP surface; hosted Darwin and Windows need
matching SDK/runtime pairs before making a coverage claim. Keep compile,
link/import and native execution evidence separate. This is not approval
to add platform runtimes. (The MinGW unwind claim, Sprint 917, landed 2026-12-28.)

**Gate.** Coverage checker in CI over all virtual headers; a compile-only
smoke that includes each virtual header alone and uses each declared name.

**Progress at `e4ff3c59` — the active front.** The coverage checker and
unresolved-name ledger are live; cohorts land declaration-by-declaration
against musl signatures and feature groups (string.h 17 names in 1175,
stdlib env in 1174, rand48 in 1209, identity types in 1219, errno.h
constants in 1074, Linux descriptor/configuration cohorts through
Sprint 1242, `unistd.h` in 1433, `time.h`/`sys/time.h` parity in
1434, `float.h` values and `DEC32/64/128` names in `virtual_headers_float.h`
(1609), `struct statx` in `virtual_headers_stat.h` (1610), per-target
`ucontext.h` layouts in `virtual_headers_ucontext.h` across all 5 ISAs
(1611), and Darwin `__stdinp`/`__stdoutp`/`__stderrp` in
`virtual_headers_stdio.h` (1620)). Full parity is the chosen target because
every missing or mis-typed declaration is a silent failure mode found
only when a real program hits it; explicit exclusions with reasons remain
the escape for names intentionally not provided. Readability fold-in for
this joint: split `virtual_headers.h` further per header family as
cohorts touch it (stdio/stdlib/posix-types/stdatomic already split out),
and generate the declaration surface from a declarative table instead of
hand-maintained string literals where the cohort shape allows.

## Joint 5 — Driver / link-mode table

**Evidence.** AOT `__int128` helpers (`zc_sdiv128`, `zc_smod128`,
`zc_udiv128`, `zc_i128_to_fp_bits`) undefined at link in plain AOT,
`--zerocc-link`, and `-S` text modes while JIT is correct — the helpers exist
in `zero_rt/core/int128.c` but no archive carrying them is linked in those
modes. `__attribute__((constructor))`/`destructor` silently ignored, no
`.init_array` — unprioritized constructors now run before main (890);
priorities/destructors were outside its scope. Wide (32/64-byte) atomics
narrowed or hit an internal error instead of diagnosing (908 landed
diagnostics/lock-free reporting; zero_rt whole-object parity 909 landed;
922 AArch32 ARM word CAS aliasing landed as a separate atomics
sibling), and the bundled path's claimed queue has landed (910
allocator size checks, 911 binary128/decimal helpers in the slim
bundled archive, 912–914 bundled ASan stack/global + live heap bounds
+ freed-heap quarantine, 925 package-neon staging, 930
installed-package NEON fixture staging) — CI `package-neon`
installed-gate red cleared by 930 (tip run success, see Step 0);
that gate-wiring red was itself Joint 5 evidence (local
installed checks pass, CI container path diverges). CMake shared-library builds fail through the known PIC/shared
gap. Each mode assembles its own link line and its own feature set.

**Target.** Declarative mode table — JIT / raw AOT / text AOT / LTO / shared
/ PIE / `--zerocc-link` — where runtime archives, init/fini handling, and
supported features are rows, and an unsupported feature in a mode is a
diagnostic, never silence. Silent-ignore is the bug class: constructors
(890), `_Atomic __int128` miscomputing instead of diagnosing (889 landed
x86-64 load/store; 908 landed wide diagnostics, 909 landed zero_rt parity), and
`__builtin_*_overflow` on `__int128` returning garbage (884) all share it.
Unsupported-with-diagnostic (scalar TLS works, struct TLS errors cleanly) is
the acceptable shape.

**Gate.** Driver matrix: a fixed probe program exercising helpers, ctor/dtor,
atomics, and overflow builtins, built in every mode × O0–O3, outputs compared.
A mode that cannot support a row must fail the matrix by diagnosing, not by
producing a wrong binary.

PIC/shared codegen is **Joint 10** (split out in Sprint 1187): this
joint keeps the shared/PIE mode rows and the silent-ignore diagnostic;
binding classification and the PIC-lite stages live there.

**Closed (Sprints 1469–1618)** (`docs/joint-5-driver-inventory.md`,
probe `tools/verify/driver_mode_matrix.py`): prioritized constructors
and destructors (1474), declarative mode table extraction (1475),
heavy-tier CI (1476), `-f`/`-m`/`-m32` flag/feature probe (1498), closure
with `zc_driver_mode_validate()` / `zc_driver_mode_allows_wx_tramp_pool()`
+ 14 mode-conflict checks + `--levels 0 1 2 3` `make test-driver-matrix`
(1616, **0 silent cells**), and per-push CI wiring (1618).

## Joint 6 — IR contracts, incrementally

**Evidence.** Type-tag strict failures recur (868's CVTSI2SD tagging; earlier
leaks to stderr); temp type flavor is flag-soup. Sprints 746–748 already
landed the ratchet: machine-checkable invariants, contract checks, declarative
backend matrix. Structural redesign beyond the ratchet was explicitly not
queued.

**Target.** Continue the ratchet, no big-bang: opcode schema/payload
separation behind the 747 checks, temp `TypeRef` unification, each step
quantified (violations before/after) the way 747 quantified stale contracts.
The textual IR + loader contract stays as decided — opcode names not numbers,
no C builder API until a C producer appears, verifier as a real trust
boundary. `!drop` remains counted-only/reserved; if it gains semantics, the
`--emit-zir` asymmetry gets fixed in the same sprint.

**Gate.** Existing contract/ratchet checks plus type-tag strict in CI; a
ratchet count that only moves down.

**Landed Joint 6 ratchet slices (Sprints 1505, 1506, 1526, 1527, 1532, 1536,
1538–1541).** See [the Joint 6 & Joint 10 inventory](joint-6-10-ir-pic-inventory.md)
for the original symbol-attribute table and slice design:
- **Symbol binding/visibility (Sprints 1505, 1526):** landed `default`/
  `private`/`weak` binding and `default`/`hidden`/`protected` visibility across
  `ZeroCCFunction`/`ZeroCCGlobalVar`, `__attribute__((visibility(...)))`
  parsing and redeclaration merging (`1526`), ZIR (`ZcZirDecl`, printer,
  loader, backend), `elf_writer`, and text asm, **unblocking Joint 10 stage 1**.
- **Flags sentinel & `ZcTypeRef` unification (Sprints 1506, 1527, 1541):**
  separated `REG_FLAGS` (`1`) from `FLAGS_NONE` (`0xFF`), added
  `ZC_V_FLAGS_RANGE`, retired the legacy `0xFE` sentinel in Sprint 1541
  (`flags_legacy_0xfe_allowed: False`), introduced the `ZcTypeRef` API
  boundary, and replaced the 65535-temp tag cap with a growable table
  (`temp_tag_cap: 65535 -> None`, `temp_type_ref: True`).
- **Opcode payload-mask containment (Sprints 1532, 1536, 1538–1540):** added a
  5-bit payload mask to `ZcOpSig` (`ir_opcode_sig.h`) and enforced all five
  payload families in `AOT_FULL` via `ZC_V_PAYLOAD` (`CALL` 1 row in `1532`,
  `ALIAS` 17 rows in `1536`, `WIDTH` 23 rows in `1538`, `COND` 172 rows in
  `1539`, `IMM64` 97 rows in `1540`; `payload_undeclared_ops: 545 -> 291`, so
  `0` forbids every packed payload field across all 545 opcodes), while fixing
  stale-payload leaks on in-place optimizer rewrites and accidental unsigned
  marks in `binop.c`. `ir_contract_check.py` now locks **25 contracts** at
  baseline. `!drop` remains counted-only/reserved; no `Instr` layout redesign
  or C IR builder API is queued.

## Joint 7 — Nested-function contexts

**Evidence.** Single static context global: two live activations share it
(GCC 12 vs zerocc 22). Design landed (857); W^X precompiled-entry pool chosen
over executable stack, landed opt-in on x86-64 (865): 8 entries/body,
identity/reuse/capacity trap, GCC caller checked; 898 fixed the text path
dropping the trampoline context reference. Gaps: default-off,
JIT/LTO/PIE/computed-goto unsupported, other ISAs pending, variadic composite
group path still parked.

**Target.** Smoke before surface: capacity exhaustion, lifetime/reuse,
threading, and PIE edges on x86-64 first; then other ISAs; then the
default-on decision. Fallback remains data-only descriptors documenting no
foreign C callbacks — not execstack as a shortcut, since that weakens a
process-wide security boundary and can fail under NX/W^X.

**Gate.** Activation-bound context fixtures (recursion, two live activations,
foreign GCC caller, capacity exhaustion trap) per ISA as each lands.

**Slice 7.1 (landed Sprint 1614, CI-wired Sprint 1618).** Gave nested
function bodies and trampoline stubs `STB_LOCAL` internal linkage
(`decl_local.c`, `tramp_asm.c`), enabled `ZC_X86_TRAMP_POOL=1` for
`-shared`, expanded `test/abi_interop/x86_wx_callback_pool/` across
static, PIE, shared, multi-TU, `--zerocc-link`, edge cases, and 8
unsupported-mode rejections, and wired `make test-nested-pool` into
`gate_select.py` and per-push CI. Remaining: **Slice 7.2** (`ms_abi`
`r10` static chain per `docs/ms_abi_nested_functions.md`, unlocking the
182 Win64 `compile-nest` matrix rows) and **Slice 7.3** (cross-ISA W^X
pools + default-on evaluation). See
[joint-7-nested-context-inventory.md](joint-7-nested-context-inventory.md).

## Joint 8 — Own-linker layout ordering (closed with contract)

**Evidence.** Seven instances in one family, all 2026-12-21: section
size/address derived in two places and drifting. 920 (ARM GOT reserved
after VMA allocation, content never extended — Cortex-M segfault,
`_sbss < _edata`), 928 (external `SHN_COMMON` commons allocated after
`.bss` VMA, plus an undefined-check that missed `is_common`), 934
(`.bss` memsz excluded alignment gaps — page-aligned foreign `.bss`
past LOAD `p_memsz`, segfault), 935 (script section naming a
nonexistent region silently at VMA 0), 936 (explicit script section
VMA silently ignored), 937 (`(NOLOAD)` canonical section flipped to
nobits with memsz 0, `.bss` overlapping the GOT extent), 940 (static
PIE reservation not derived from final ELF layout). The audit that
named 935–937 as code-read candidates went 3-for-3 on execution —
the joint model predicted where the bugs were. This joint was folded
into Joint 5 in the first draft; it behaved as its own joint and is
recorded separately now.

**Target — landed.** Reserve/derive once, before addresses are
assigned: GOT and commons allocated in `layout_sections` before
VMA/LMA allocation (920/928), memsz taken from the layout cursor
(934/937), script region/VMA errors diagnosed instead of silently
defaulted (935/936), and the invariant made mechanical in 938 —
`outsec_derive_and_freeze` derives size/memsz once before VMA
assignment in both branches, growth helpers refuse to grow a frozen
section, direct cursor writes funneled through the helpers. 940
derives the static PIE reservation from the final layout and checks
frozen extents before emission. Status: **closed with contract** —
the next instance should fail loudly at link time, not segfault at
runtime.

**Gate.** `make test-baremetal` fixtures per instance (script
regions, explicit VMA, NOLOAD, `_sbss >= _edata`, capacity), linker
harness foreign-object cases (`common_gccobj`, `bss_gap_gccobj`), and
the 938 freeze guard itself. No public path triggers the guard today,
so there is no negative fixture — noted in OKF `own-linker.md`
item 19; if a path ever trips it, that is the contract working, and
the fix is reserve-before-layout, not unfreezing.

**Done when** — met at 938/940. Reopen only on a new instance, which
gets its own bugs-first sprint plus a fixture.

**Reopened instances.** The 2026-12-30 linker-layout probe found new
instances before the freeze or in emit-ordering assumptions, none
tripping the 938 guard: alignment above page size discarded
(1442), `(NOLOAD)`/section-routing/startup-array silent loss and a
`.text (NOLOAD)` segfault (1443), ARM GOT capped at 256 slots with an
unconditional 1 KiB reserve (1463, sized from live `R_ARM_GOT_BREL`
demand), and a script-validation family — explicit VMA without
MEMORY, overlapping/outside-region placement, unknown `AT>` region,
custom sections, script order, `*(COMMON)`, `SUBALIGN`, and reversed
section order producing non-ELF output at rc0 — addressed by the
fail-loudly validation slice (1464: extent overlap/containment/
alignment checks, custom-section and no-MEMORY diagnostics, parser
duplicate/cap/unknown-region errors, reversed order diagnosed
instead of non-ELF rc0; SUBALIGN, script/pattern order, and
`*(COMMON)` in `.bss` honored).

## Joint 9 — Declaration and type identity

**Evidence.** Fresh probe 2026-12-23 at `acd7bca5` (gcc-15 oracle,
AOT O0/O2/O3 + JIT; fuzz 276 pass / 0 fail, targeted 95 cases):
9 confirmed bugs, none of them ABI placement — they cluster where a
declaration's type decision is re-derived per declarator, per scope,
or per use site instead of being made once and consumed everywhere.
Grouped declarators: `struct S{int a,b;} s1={1,2}, *sp=&s1;` AOT
segfaults (JIT correct; tag predefined or local form clean);
`int arr[3]={1,2,3}, (*pa)[3];` with `pa=&arr;` later segfaults on
every path, and the in-group initializer form reports
`unknown identifier 'pa'`; `typedef int (*f1)(int), (*f2)(int);`
rejects the second declarator (1055-adjacent — grouped *function*
declarators were fixed, the sibling shapes were not). Type identity:
`int (*pa)[3]; int arr[3]; pa=&arr;` is rejected as incompatible
when the pointer is declared first (typedef form clean; shared root
with the grouped array-pointer cases not yet isolated); an inner
`struct T` redefinition poisons the outer tag's later use
(`u.a`/`sizeof u` wrong, silent; 1056-adjacent). VLA `sizeof`:
`typedef int row[n]; row r; sizeof r` is 0 (AOT segfault in function
form) and `int a[n][m]; sizeof a[0]` returns the whole array's size
— the size decision made at declaration is re-derived wrong at the
`sizeof` site. Smaller same-shape cases: local `_Atomic struct S`
rejected (global/typedef clean), `sizeof(u'a')` is 4 not 2.

**Target.** One declaration, one type identity: each declarator in a
group registers against the declaration's shared specifier/tag state
(not a re-parse), type compatibility compares the canonical identity
both sides recorded (declaration order must not matter), tag scope
resolution restores the outer binding on block exit, and VLA size is
captured once at declaration and read by `sizeof`/allocation, never
recomputed from a partially-recorded type. Inventory first: every
site that registers a declarator, compares types for assignment, or
answers `sizeof` for a variably-modified type, tabulated against
grouped/single, file/local, typedef/direct, and declaration order.

**Gate.** A declaration-shape differential corpus against gcc
(grouped declarators × specifier kinds × order, tag shadowing,
VLA typedef/2-D `sizeof`), AOT O0/O2/O3 + JIT, wired in before the
extraction so the funnel preserves the right reading. Each confirmed
bug above is a corpus row first, fixed bugs-first in its own sprint
ahead of any extraction; silent-wrong and segfault rows (grouped
struct/array-pointer, VLA `sizeof`, tag shadowing) outrank the
rejection rows.

**Done when** — a rule counts as migrated only when both consumers
use the shared decision, the old copies are gone, and the interop
checks still pass; a green run alone is not done. Concretely: a new
declarator shape is a corpus row plus, at most, a table entry — not
a new registration path — and declaration order no longer changes
whether two spellings of one type compare compatible.

**Progress at `2fc20490` (2026-12-28).** The queue landed: the other
lane unparked it on 2026-12-27 (after the Develop claim/park cycle
`bbb042ac`/`964b5c12` and the renewal to 2027-01-06) and landed
1066–1073 — grouped declarators, VLA typedefs and row `sizeof`, record
tag identity, C23 `auto` deduction, grouped typedef lists, leading
`_Atomic` locals/members, character-literal types, unsized-array
compound-literal `sizeof` — plus adjacent 1075 (`_BitInt` diagnostic,
ELF `-shared` rejection). What remains is extraction/corpus
follow-through (one declarator loop; declaration-shape differential
corpus; see [joint-9-declaration-inventory.md](joint-9-declaration-inventory.md),
Sprint 1481), not the bug queue. The dual type representation (Joint 11,
canonical type view) sits under this joint too: type-identity
comparisons must read the canonical view, not whichever of
`ZeroCCType`/`TypeInfo` a site happens to hold.

## Joint 10 — PIC / address-materialization classification

**Evidence.** The CMake PIC/shared gap (Joint 5 evidence) and the
2026-12-23 probe below. PIC-lite was recorded under Joint 5 in Sprint
1152 because the mode table's shared/PIE rows are where it lands; split
out as its own joint in Sprint 1187 — binding classification is a
separate decision domain from the driver mode table, with its own
staged gates and its own prerequisite (Joint 6). Joint 5 keeps the
shared/PIE mode rows and the silent-ignore diagnostic; this joint owns
how addresses are materialized under those modes. Joint 8 reopens only
if own-linker ET_DYN synthesis (stage 4) is ever done. Probe evidence (2026-12-23):
`-fPIC`/`-fPIE` only set `disable_fib_loop` — there is no PIC code model,
and the object is byte-identical with or without `-fPIC`. The raw emitter
materializes every global address as `R_X86_64_64` movabs in `.text`
(extern/exported/static/hidden/const/string-pointer), calls as
`R_X86_64_PLT32`, rodata as `R_X86_64_PC32`, TLS as `R_X86_64_TPOFF32`
(local-exec); `gcc -shared` links it with `DT_TEXTREL`, and `zerocc
-shared` fails because `-shared` is not forwarded on the ELF path. The text
emitter diverges — `leaq sym(%rip)` PC32 for globals, no TEXTREL but `ld`
rejects PC32 against undefined symbols in a shared object and exported
symbols bind locally, breaking interposition silently. Address
materialization is one decision re-derived per emitter: this joint's shape.

The fragility of full PIC is semantic interposition, so PIC-lite is a
no-interposition contract (musl-style): defined symbols bind locally.
Staged, each stage gated before the next is claimed:

- **Stage 0 (landed 1075, 1358):** `-shared` errors; `-fPIC`/`-fPIE` warn
  and keep compiling (maintainer's choice) until stage 1 —
  stop the silent-ignore (Joint 5's bug class; the diagnostic row
  lives in the mode table, the code model lives here).
- **Stage 1 (landed 1509–1510):** one address-materialization and
  local-binding classifier (`src/zero_cc/ir/addr_mat.h`: `ZcAddrMatClass`,
  `zc_symbol_binds_locally`, `zc_symbol_uses_pcrel_pic`) consumed by the
  optimizer and both x86-64 emitters (`mc/scalar.c`, `asm_emitter.c`, and
  nested-fn `x86_tramp_data_address`): RIP-relative (`R_X86_64_PC32`) for
  `STB_LOCAL`/`STV_HIDDEN`/`STV_INTERNAL`, GOT (`R_X86_64_REX_GOTPCRELX`)
  for exported/weak/undefined globals and function addresses (matching
  `gcc -fPIC -fno-semantic-interposition` so GNU `ld -shared -z text`
  succeeds with zero `DT_TEXTREL`), calls stay `R_X86_64_PLT32`. The
  driver forwards x86-64 ELF `-shared` (`-shared -Wl,-z,text`, omitting
  non-PIC `zero_rt.a`) and `-pie` to host `ld`, accepts
  `-fno-semantic-interposition`, silences the Stage 0 `-fPIC`/`-fPIE`
  warning on x86-64 ELF (keeping it for non-x86-64 ELF), and updates
  `ZC_MODE_SHARED` in `driver_mode_table.h`. Gate: `make test-pic`
  (`tools/verify/pic_stage1_diff.py`, 22/22 checks — `readelf` zero
  `TEXTREL` / zero `R_X86_64_64` in `.text`, raw vs text parity across
  `-O0..-O3`, differential `.so` vs `gcc -shared -fPIC
  -fno-semantic-interposition`, system + `zero_rt/dlfcn/dynlink.c`
  `dlopen` smoke, `-fPIE -pie`, and driver flag contracts; plus
  `driver_mode_matrix.py` 0 silent cells with 9/13 `shared` rows `ok`
  and the 4 Stage-2 TLS/`zero_rt` rows `diag`).
- **Stage 2 (landed 1512–1513, x86-64):** Initial-Exec TLS (`R_X86_64_GOTTPOFF`
  via `zc_classify_tls_model()` / `zc_x86_emit_tls_lea_{raw,asm}()` in
  `src/zero_cc/ir/addr_mat.h`, `-ftls-model=local-exec|initial-exec`,
  closing `tls_scalar`/`tls_struct` in `shared` mode); `-fvisibility=default|hidden|protected|internal`
  with prototype-to-definition explicit-visibility inheritance; PIC
  compiler-support runtime `build/lib/zero_rt_pic.a` (6 helper modules
  compiled `-fPIC -fvisibility=hidden`, auto-linked on x86-64 `-shared`
  with zero `zc_*` `.dynsym` leakage) and `build/lib/libzero_rt.so`
  (zero `DT_TEXTREL`); strict errno/malloc policy (libc-overlapping
  `heap`/`errno`/`stdio`/`exit`/`string`/`os`/`thread` excluded from PIC
  runtime so ZeroCC DSOs delegate directly to host libc). Gate:
  `make test-pic` (`tools/verify/pic_stage1_diff.py`, 33/33 checks incl.
  multi-thread `pthread` IE TLS `.so` differential, `-fvisibility=hidden`,
  `zero_rt_pic.a`/`libzero_rt.so` policy audit, and `__int128` + host
  `malloc`/`errno` `.so` differential) + `driver_mode_matrix.py` **13/13
  `shared` rows `ok`**, **0 silent cells**.
- **Stage 3 (landed 1514–1517):** full PIC —
  10.3a (Sprint 1514): `ZcPicMode` enum (`NONE`/`PIE`/`SHLIB_NO_INTERPOSE`/`SHLIB_INTERPOSE`),
  preemption-aware `zc_*_binds_locally()` + optimizer/inline/const-prop
  boundary (`inline_candidate.h`, `call.c`) + copy-reloc avoidance (`-fPIE` vs `-fPIC`),
  gated by `LD_PRELOAD` interposition differential vs `gcc -shared -fPIC -fsemantic-interposition`;
  10.3b (Sprint 1515): General-Dynamic TLS (`-ftls-model=global-dynamic`,
  `R_X86_64_TLSGD` 16-byte relaxable sequence + `live_range.h` caller-saved call barrier
  + `core.c` 16B stack alignment), gated by `dlopen` multi-thread `pthread` `.so` TLS differential;
  10.3c (Sprint 1516): AArch64 PIC-lite (`ADRP + :got:`, `R_AARCH64_ADR_GOT_PAGE`/`LD64_GOT_LO12_NC`)
  + `-shared` + `qemu-aarch64-static` + `zero_rt/dlfcn/dynlink.c` gate;
  10.3d (Sprint 1517): RISC-V 64/32 PIC-lite (`AUIPC + LD/LW` `R_RISCV_GOT_HI20`/`PCREL_LO12_I`,
  `auipc+jalr` `R_RISCV_CALL_PLT`) + `-shared` + `qemu-riscv64-static` + `dynlink.c` gate
  (AArch32 retains Stage 0 warning/refusal). Gate: `make test-pic` (**51/51 PASS**).
  Stages 1–2 were preserved intact; same `addr_mat.h` classifier, one more row.
- **Stage 4 (landed 1520–1522, x86-64 hermetic own-linker `ET_DYN`):**
  10.4a (Sprint 1520): `src/zero_cc/linker/linker_shared.{h,c}` (`zero_cc_link_shared`)
  emitting strict W^X RX/RW `PT_LOAD` segments, `PT_DYNAMIC`, `PT_GNU_STACK`,
  `.dynsym`/`.dynstr`, `.gnu.hash` + SysV `.hash`, `.got` (`R_X86_64_GLOB_DAT`),
  `.rela.dyn` (`R_X86_64_RELATIVE` + `R_X86_64_64`), and `.init_array`/`.fini_array`;
  10.4b (Sprint 1521): eager-binding (`DF_BIND_NOW`) `.plt` (`endbr64; jmpq *slot(%rip)`)
  + `.got.plt` + `.rela.plt` (`R_X86_64_JUMP_SLOT`) for undefined external imports
  (gated by direct host-`gcc` executable link with host callbacks and libc);
  10.4c (Sprint 1522): `zc_elf_dyn_inspect()` in `elf_reader.{h,c}` (`DT_SONAME` ->
  `DT_NEEDED`), `-Wl,-soname,<name>` + x86-64 `-shared --zerocc-link` driver wiring
  (`driver_opts.h`, `link_pipeline.c`, `src/main.c` empty-`PATH` automatic own-linker
  fallback), gated by `make test-pic` (**58/58 PASS**) and `make test-sysroot` (**28/28 PASS**).
  10.4d (landed Sprint 1621, hardened Sprint 1657): cross-ISA own-linker ELF64
  `ET_DYN` for AArch64 (`EM_AARCH64`, 64 KB page alignment, 16B
  `adrp+ldr+add+br` PLT stubs) and RISC-V 64 (`EM_RISCV`,
  `EF_RISCV_FLOAT_ABI_DOUBLE` + `EF_RISCV_RVC` propagation, 16B
  `auipc+ld+jr+nop` PLT stubs) with hermetic empty-`PATH` `-shared`
  fallback (`linker_shared_isa.h`), gated by `make test-pic` (**65/65**
  incl. live `qemu-aarch64-static` and `qemu-riscv64-static` execution
  via `dynlink.c`). See [joint-6-10-ir-pic-inventory.md](joint-6-10-ir-pic-inventory.md) Part 4.
- **Stage 5 / Joint 10.5 (landed 1626–1630, AArch32):** standard ELF
  shared-displacement PIC (FDPIC parked), ARM + Thumb-2 (Thumb-1 rides
  15g; the lowering reuses there). Inline literal-pool islands, no
  reserved GOT register: locals/strings/FP pools `R_ARM_REL32`,
  external/exported/weak/canonical `&fn` `R_ARM_GOT_PREL` (member
  offsets after the GOT dereference), text `bl fn(PLT)`, const pointer
  tables in `.data.rel.ro(.local)`, pool addends implicit in the pool
  word (`r_addend` 0 — GNU ld double-counts otherwise). `-shared`/`-pie`
  forward to `arm-linux-gnueabihf-gcc -Wl,-z,text`; `--zerocc-link
  -shared` still refuses for AArch32 (own-linker ET_DYN is a trailing
  slice). `__pic__`/`__PIC__`/`__pie__`/`__PIE__` levels 1/2. Gate:
  `make test-pic` AArch32 sections (macro levels, REL32/GOT_PREL
  structure, switch/label/setjmp/nested raw+text parity, softfp
  freestanding smoke, and — when the cross toolchain is present —
  hard-float qemu-arm shared/dlopen/PIE execution with zero TEXTREL).

Invariants from stage 1: binding/visibility is carried in IR (a Joint 6
row), and the optimizer queries the classification function even when the
answer is always binds-locally. No stage-1 shortcut may assume local
binding outside that function — those shortcuts become the stage-3 bug
farm. Per-ISA repeats (AArch64 ADRP+GOT, RISC-V AUIPC GOT) follow after
x86-64 proves the design. Context: a static musl userland needs no PIC,
static-PIE is PIC-lite, and full PIC is only for glibc-ecosystem
compatibility.

**Interfaces with Joints 3, 5, and 8.** Address materialization touches
four joints but is not one decision; each owns a distinct step and the
interfaces between them are named here so none re-derives another's:

- **Joint 3 → Joint 10:** Joint 3 owns reloc *representation* — the
  single address-expression evaluator produces one reloc form for
  initializer expressions, consumed by JIT/raw/text. Joint 10 consumes
  that representation; it does not re-recognize initializer addresses.
- **Joint 10 → emitters/optimizer:** this joint owns binding
  *classification* (RIP-relative vs GOT vs PLT32) at codegen. The
  classification output selects the reloc kind Joint 3's representation
  is emitted with; optimizer and both emitters query the one function.
- **Joint 5 ↔ Joint 10:** Joint 5 owns the mode table — whether
  shared/PIE is a supported row, which archives and init/fini handling
  apply, and the diagnostic when it is not. Joint 10 owns the code
  model that makes the shared/PIE rows true. Stage 0's diagnostic is a
  Joint 5 row; stages 1–3 are Joint 10; the driver forwarding
  `-shared` to host `ld` is Joint 5 consuming Joint 10's output.
- **Joint 10 → Joint 8:** Joint 8 owns section *layout allocation*
  (reserve/derive once before VMA/LMA). Layout consumes GOT/PLT sizes
  Joint 10's classification implies; it does not classify. Only stage
  4 (own-linker ET_DYN synthesis) reopens Joint 8, because then layout
  must also synthesize dynamic sections.

**Dependency.** Stage 1 requires symbol binding/visibility carried in
IR — a Joint 6 row (see [the Joint 6 & Joint 10 inventory](joint-6-10-ir-pic-inventory.md)
for the current address-materialization sites and Stage 1 interface). That prerequisite is explicit in Sequencing below:
Joint 6's binding/visibility slice gates Joint 10 stage 1, not the
whole of Joint 6 and not stage 0.

## Joint 11 — One ABI classification per target

*Ordered by Walter on 2026-12-25, as its own multi-sprint joint. It goes
ahead of the remaining bug queue.*

**Evidence.** Joints 1 and 2 closed their claimed queues, not every consumer:
the same value is still classified again at each boundary. `call.c` (46 lines
naming an `ISA_` constant), `core.c` (37), `varargs.c` (32), `stmt.c` (14),
`isa/tramp_stub.h` (8) and `ret_regs.h` (4) each branch on the target;
`ir/abi_classify.h` and `ir/lowering/abi32.{h,c}` hold shared rules that some
paths use and others re-derive (counts at `8ca6812a`, a grep, not yet an
inventory). Recent sprints show the cost: 1282 changed one rule (a one-word
float record on x86-64) in 10 source files, and 1281 to 1283 each fixed
boundaries that disagreed about a type kind or size.

Known open cases to seed the matrix: AArch32 variadic calls mixing float and
other records; RV32 returning a two-float record straight from a global (may
be a value-representation bug, not classification); AArch64 ninth and later
`long double` to a nested function through a pointer; RISC-V nested functions
with `long double` or small float records.

**Target.** Per target, one function from (type, position in the signature,
named or variadic, convention) to a placement: class, register lanes, stack
offset and size, or hidden pointer. Every boundary consumes it: caller, callee
entry, return, `va_start`/`va_arg`, and nested-function and callback stubs,
on both the raw and text routes. Per-ISA rules that differ stay separate rows.
Boundaries keep their own instruction emission; they stop deciding placement.

**Not in scope.** A single representation for record values (register word or
address) — that is Joint 12. The inventory (1288) found the classifier can
be consumed without it, with one tie at call results:
`ast_expr_is_struct_addr` must ask the classifier instead of re-deriving
thresholds. If a later slice finds a boundary that cannot consume the
classifier without Joint 12 landing first, that goes to Walter before work
on it starts.

**Gate.** A generated type-by-boundary matrix against GCC: split translation
units in both mixed directions plus a ZeroCC-only control, all five targets,
O0 to O3. Types: integer widths, floating formats, `_Complex`, vectors,
records and unions by size and leaf mix (HFA, float pairs, `long double`
members, over-aligned). Boundaries: fixed argument, argument after registers
run out, return, variadic argument and `va_arg`, indirect call, callback, and
nested function (ZeroCC-only where GCC cannot be the other side). Arguments
and returns are separate fixtures. Failing rows are listed in an explicit
known-wrong ratchet that may only shrink. It reuses `abi_interop.py` and
`ilp32_matrix.py` rather than adding a third harness, and the joint ends with
it wired into hosted CI.

**Slice A.** [Inventory and boundary review](joint-11-abi-inventory.md)
(Sprint 1288). Seed fixes 1289–1292 then landed ahead of Slices B/C
(x7 boundary, AArch64 even-register rule, text nested stubs, RV64 FP
records) — correct fixes, but the Joint 1/2 failure mode in miniature:
point fixes before the matrix and interface exist create intermediate
helpers (`a64_pair.h` beside `abi32.c`, `abi_value_layout.h`,
`sysv_eightbyte.h`, `abi_classify.h`) that Slices C–H must replace.

**Slice B (Sprint 1298).** `abi_interop.py --matrix` (`abi_matrix.py`,
`make test-abi-matrix`) generates the matrix and checks it against
`test/abi_interop/abi_matrix_known_wrong.txt`. It reuses the interop gate as
its entry point; the ILP32 matrix is unchanged.

**Slice C (Sprint 1299).** The classifier's input is a small canonical view,
not either struct: `abi_view.h` reports the leaves overlapping a byte window
and has one adapter for `ZeroCCType` and one for `TypeInfo`. The x86-64
eightbyte rule is written once over it. `zc_abi_place_return`
(`abi_place.h`) answers where a record or vector result goes and the
return-statement path for a local object consumes it;
`zc_abi_call_result_is_object` (`abi_call_result.h`) is the one caller-side
query behind `ast_expr_is_struct_addr`. Not yet moved, and owned by slices D
to G with their targets: argument positions, the other return paths (global,
captured, dereferenced, inlined and complex results, and call-result
capture), and the per-target predicates the two queries still call. The
view has two leaf kinds, what x86-64 needs; HFA and FP-record rules add
kinds when their target moves.

**Slice D part 1 (Sprint 1300).** x86-64 record returns: the return
statement, captured-record return, call-result capture and the
address-or-value checks ask `zc_sysv_record_units` which halves of a 9-16
byte record are SSE. Still to move in slice D: arguments at caller and callee
entry, `va_start`/`va_arg`, one-eightbyte records, x87, vectors, Win64 and
the stubs.

**Slice D, first bug (Sprint 1301).** x86-64 caller, callee entry,
`va_start` and `va_arg` ask `zc_sysv_record_spills`, so a two-eightbyte record
is never split between registers and the stack. 197 x86-64 matrix results left
the known-wrong list (716 to 519). `__int128` has the same rule and is still
open.

**Slice D, second bug (Sprint 1302).** `__int128` follows the same register
rule. x86-64 known-wrong results went from 519 to 505.

**Slice D, third bug (Sprint 1303).** Nested-function stubs treated large and
floating-point records as integer words and vectors as two general registers.
Both emitters now place them through one query. x86-64 ratchet 505 to 468.
Open, outside the matrix: at -O1 and above a non-volatile local captured by a
nested function called through a pointer reads as garbage, and two nested
functions of one name in different functions share a stub.
Fixed by Sprint 1311: the unreadable capture was a call bound by name to
another function's nested function, past the parameter that hid it.
The shared-stub case no longer reproduces.

**Slice D, fourth bug (Sprint 1305).** The two type views disagreed about a
scalar `_Complex` member, so callers used XMM registers and callees did not.
x86-64 ratchet 468 to 366.

**Slice D, fifth bug (Sprint 1306).** 8-byte vectors used general registers.
x86-64 ratchet 366 to 246.

**Slice D, sixth bug (Sprint 1307).** A typedef of long double lost its type
in parameter lists. x86-64 ratchet 246 to 178. The fix is x86-64 only: on
riscv64 a nested function cannot take a `long double` parameter (plain spelling,
pre-existing), so enabling the typedef there broke matrix rows. Fix that first.

**Slice D, seventh bug (Sprint 1308).** A `_Complex double` could be split
between the last XMM register and the stack. The raw emitter also assigned FP
registers by argument index, not counting arguments already on the stack.
x86-64 ratchet 178 to 168.

**Slice D, eighth bug (Sprint 1309).** A padding-only second eightbyte
(over-aligned record) took a register. x86-64 ratchet 168 to 116.

**Slice D, ninth bug (Sprint 1310).** A 9-16 byte record with a misaligned
member was not MEMORY class. x86-64 ratchet 116 to 68. Packed records of at
most 8 bytes are not covered by the matrix and are still open.

**Slice D, tenth bug (Sprint 1312).** A record wrapping a 16-byte vector used
two general registers. x86-64 ratchet 68 to 0. Mixed vector unions are not in
the matrix and are still open.

**Slice D, eleventh bug (Sprint 1314).** The type view reported a vector
member as an integer leaf, so vector unions and wrapped 8-byte vectors used
general registers. The view now has a vector leaf. The matrix gained union and
8-byte vector rows; x86-64 stays at 0.

**Slice D part 2 (Sprint 1315).** `zc_sysv_place_value` (`sysv_place.h`) is the
one SysV placement of a named record or 16-byte vector; nested stubs and
`va_start` call it. This also fixed `va_start` after an aligned record on the
stack. Callee entry and the call site still carry their own copies.

**Slice D part 3 (Sprint 1317).** Callee entry (`sysv_param.h`) reads the
shared placement for records and 16-byte vectors over 8 bytes. The call site
and `va_arg` still carry their own copies.

**Slice D part 4 (Sprint 1321).** `zc_sysv_record_class` (and its `_ti` form)
in `sysv_place.h` answers MEMORY class, the two unit classes and how many
units take a register. Shared placement, the call site's spill check and
`va_arg` read it. The call site still builds its own units and `va_arg` still
walks runtime cursors.

**Slice D, Win64 boundary (Sprint 1322).** A probe against GCC `ms_abi` found
calls from `ms_abi` functions using the caller's convention and hand-written
hidden-pointer copies dropping tail bytes. Both now use one rule each
(`zc_call_conv`, `zc_emit_mem_copy`). The matrix has no Win64 rows yet.

**Slice D, x87 boundary (Sprint 1323).** `zc_abi_sysv_x87` (`abi_classify.h`)
answers for long double arguments, ST0 and ST1 returns and callee entry;
record MEMORY class stays in `zc_abi_x87_record_arg`. A GCC probe of these
boundaries, including `ms_abi` callers, found no differences.

**Slice D, Win64 matrix rows (Sprint 1327).** `abi_interop.py --matrix
--target win64` declares every boundary `ms_abi`. It has no variadic rows.
The first ratchet lists 1738 failing row directions; x86-64 stays at 0.

**Slice D, Win64 record call results (Sprint 1329).** A record argument that is
still a register value is stored before `ms_abi` lowering copies it. The matrix
`cbret` rows generated nested functions on every target; they now test callbacks.
Open: a function-pointer parameter declared `int (__attribute__((ms_abi)) *g)(int)`
is called as System V (the typedef form is correct), and a `?:` between small
records from calls crashes under both conventions.

**Slice D, convention on parameters (Sprint 1331).** The inline form of an
`ms_abi` function-pointer parameter now keeps its convention. The marker was
being hoisted to the enclosing function; markers nested two parentheses deep
stay with their declarator. The `?:` record crash from 1329 is still open.

**Record conditionals (Sprint 1332).** `ast_expr_is_struct_addr` promises an
address for every record `?:`, but a small call-result arm arrived in registers.
Each arm is now stored in a frame object first, on all five targets.

**Slice D, Win64 vector and complex arguments (Sprint 1333).** `ms_abi` callers
applied the record rule to records only; vectors and `_Complex` passed an address
in the value slot. Open: 16-byte callee entry and returns, `__int128` (both
sides), and a complex source passed to a scalar `ms_abi` parameter.

**Slice D, Win64 16-byte parameters (Sprint 1334).** `ms_abi` callee entry
now classifies vector, `_Complex` and `__int128` parameters with the record
rule, and the caller passes `__int128` arguments by reference. The two sides
changed together, because rows with both wrong had passed by accident. The
win64 ratchet fell from 458 to 168 row directions with none added.

**Slice D, Win64 XMM0 results (Sprint 1335).** `ms_abi` 16-byte vector and
`__int128` results travel in XMM0 on both sides of the call. `_Complex`
results are still wrong. The win64 ratchet fell from 168 to 144 row
directions with none added.

**Slice D, Win64 complex results (Sprint 1336).** `ms_abi` `_Complex` results
of 8 bytes travel in RAX and larger ones through the hidden result pointer.
The win64 ratchet fell from 144 to 132 row directions with none added. Most of
what remains is the nested-function compile failure.

**Slice D, Win64 block scope attribute (Sprint 1337).** A leading `ms_abi` on a
block scope declaration now parses. Capturing `ms_abi` nested functions can be
called directly, but taking their address is refused. Full support is parked
(`docs/ms_abi_nested_functions.md`); the win64 `compile-nest` rows stay in the
ratchet.

**Slice D, cross-convention record returns (Sprint 1338).** `return f(x);` with
a record result now works when the callee uses the other x86-64 convention.
The win64 ratchet fell from 132 to 122 row directions, all of them the parked
`compile-nest` case.

**Slice D, complex to scalar parameter (Sprint 1339).** The Win64 argument path
now converts a `_Complex` source to the scalar parameter's type before placing
it.

**Slice D closeout part 1 (Sprint 1340).** The call site loaded an SSE-class
record unit in two places, one for the first eightbyte and one in the tail
loop. Both now call `zc_sysv_call_fp_unit` (`sysv_call.h`). The one-word SSE
case (`zc_sse8_arg`), the general register units and the `va_arg` runtime
cursors are unchanged.

**Slice D closeout part 2 (Sprint 1341).** The two-unit `va_arg` path now
reads each unit's bank from the same `ZcSysvClass` that sizes its fit check,
and both take the bank's cursor addresses from `zc_va_bank` (`sysv_vaarg.h`).
The one-register cursor reads and the MEMORY-class reads are unchanged.

**Slice D closed (2026-12-27).** Stubs and `va_start` use
`zc_sysv_place_value`; the call site and `va_arg` read the shared record
class. The call site still emits its general register units inline.

**Slice E (AArch64, Sprints 1413/1415).** Records of 8/16-byte
vectors are homogeneous aggregates passed and returned in SIMD
registers, including through nested-function pointers (1413, 270
known-wrong row directions cleared); variadic and named-in-variadic
8/16-byte vector arguments use SIMD registers (1415, 48 more cleared).
Per-target adoption continues through the matrix ratchet; live slice
status is in the claim files, not restated here.

**Frame temporaries (Sprint 1342).** A function with no frame slot before its
body gave a later temporary an offset inside the callee-saved save area, so
the epilogue restored corrupted registers into the caller. Lowering now starts
the frame counter at `callee_save_frame_reserve` and gives the frame back when
nothing was taken. Scenario `s46_callee_saved` checks the registers from GCC.

**RISC-V nested binary128 (Sprint 1343).** `zc_nested_quad_abi` now covers
riscv64 and riscv32. Before this a nested function lost its `long double`
arguments, and one returning `long double` crashed.

**Chained calls in `sizeof` (Sprint 1344).** The postfix walker after a named
operand had no call case. It now shares `zc_type_call_result` with the
parenthesized-operand walker.

**`ms_abi` XMM preservation (Sprint 1345).** An `ms_abi` function whose body
can touch XMM registers saves xmm6 to xmm15 in its prologue and restores them
on exit (`x86_ms_xmm.h`, both emitters). PE `-fseh` keeps its own saves. A
whole-Windows target without `-fseh` was not checked.

**Leading `ms_abi` on a parameter (Sprint 1346).** The declaration marker scan
now leaves a convention marker inside any parameter list for that parameter, so
`int k(MS double (*f)(double))` keeps `k` in the default convention. Scenario
`s48_ms_abi_param_lead`. Open, unrelated to the marker: a parameter written with
function type, `int k(double f(double))`, is rejected.

**Sequencing constraint (Sprint 1296).** Slice B (matrix + known-wrong
ratchet) and Slice C (placement interface) land before any further ABI
point fixes. A bug found while reading is recorded as a failing ratchet
row in Slice B and fixed through the new interface in Slices D–G.
Bugs-first ahead of extraction is reserved for regressions and urgent
user-blocking bugs only.

**Canonical type view prerequisite (Sprint 1296).** The inventory's first
table is the warning: `zc_struct_unit_is_fp` (on `ZeroCCType`) and
`zc_typeinfo_unit_is_fp` (on `TypeInfo`) are two walkers for one rule,
because the frontend carries a dual type representation (OKF
`frontend-and-types.md`; the `type_info.h` bridge converts both ways).
Decided in Slice C (Sprint 1299): the classifier's single input is the
small canonical view (`abi_view.h`) both representations adapt into at
the boundary, so the unified classifier was not built over both
representations. The same canonical view is the input Joint 9's identity
comparisons and Joint 12's representation contract read. Remaining
dual-type work — interning/hash-consing and deleting twin walkers
outside the SysV classifier — is not yet a named slice.

**Cohesion and coupling review (initial).** Placement rules are low in
cohesion: one target's rules are spread over the classifier headers,
`call.c`, `core.c`, `varargs.c` and the trampoline emitters. Coupling is by
duplication: the paths share no interface, so a change to one side is only
caught by a mixed-compiler test. Slice 1 replaces this with a site-by-site
table before any code moves.

**Sprints.** One claim each; numbers are taken at claim time.

| Slice | Work | Behavior change |
|---|---|---|
| A | Inventory: every placement decision site by target and boundary, with the full cohesion and coupling review | None (document) |
| B | Matrix generator and known-wrong ratchet | None (tests) |
| C | Placement interface on the canonical type view, adopted by return paths first | None |
| D | x86-64 (SysV and Win64): all boundaries consume it | None; bugs get own sprints |
| E | AArch64 | Same |
| F | RISC-V64 | Same |
| G | AArch32 and RISC-V32, on top of `abi32` | Same |
| H | Delete the old copies, add file-header contracts, matrix in CI | None |

**Done when** adding an argument class is one row per target, no boundary
branches on type shape to place a value, and the matrix passes with an empty
ratchet or a named, documented exclusion per row (half-HFA returns stay
excluded).

## Joint 12 — Aggregate value representation in AST lowering

*Added Sprint 1296 from external-critique review; verified against the
log. Inventory landed Sprint 1480 ([joint-12-value-repr-inventory.md](joint-12-value-repr-inventory.md));
Slices 12.1–12.3 landed Sprints 1523, 1553 and 1567 — `record_repr.h`
is now the one representation decision site and the old aliases are
deleted. The evidence below is the pre-extraction state.*

**Evidence.** No joint owned whether a struct/union rvalue is held as an
address or as a packed register word, and the recent log is the cost:
1278 (whole record elements in brace initializers), 1280 (records from
comma/statement expressions), 1281 (large union values returned by
value), 1284 (whole elements from grouped struct values), 1285 (value
of struct assignments), 1286 (extern record objects used by value) —
one bug class, expressions disagreeing on representation, fixed shape
by shape. The decision lives in `ast_expr_is_struct_addr` and
`zc_struct_value_max` (`ir/lowering/internal.h`, 4 bytes on 32-bit
targets, 8 on 64-bit), consulted from at least 14 lowering files
(assign, call, member, HFA paths), with producers (compound literals,
assignments, comma/ternary, call results) each separately agreeing to
match it. Joint 11 explicitly scoped representation out; its inventory
found one tie (call results must ask the classifier) and left the rest
unowned.

**Target.** One lowering contract: a single predicate/descriptor answers,
for (type, expression form, target), whether the value is address-form
or word-form and where the bytes live; every producer materializes to
that contract and every consumer reads it, instead of producer/consumer
pairs agreeing pairwise. Inventory first: every producer and consumer
site tabulated by expression form × size class × leaf mix, marking
where the threshold is re-derived rather than asked. The contract reads
the canonical type view (Joint 11 prerequisite), not both type structs.

**Gate.** A representation differential corpus against gcc: record
values through assignment (incl. chained), comma/statement/ternary
expressions, compound literals, brace-initializer elements, call
arguments/results, returns, and member access, by size class
(≤ word, two-word, > two-word) and leaf mix (integer, FP, mixed),
AOT O0–O3 + JIT, wired in before extraction. Each of 1278/1280/1281/
1284/1285/1286 is a corpus row first.

**Done when** a new expression form that yields a record is a corpus row
plus, at most, one contract entry — not a new agreement between its
producer and each consumer — and `ast_expr_is_struct_addr`'s callers ask
the contract instead of restating its thresholds.

## Joint 13 — Raw/text emitter decision parity

*Added Sprint 1296 from external-critique review. Explicitly not a full MCInst rewrite.
Inventory landed Sprint 1480 ([joint-13-emitter-parity-inventory.md](joint-13-emitter-parity-inventory.md)).
**All three slices landed (Sprints 1617, 1618, 1622, hardened Sprint 1657):**
- **Slices 13.1 & 13.2 (Sprint 1617, CI-wired Sprint 1618):** Fixed
  `x86_64_asm_call.c` SysV FP-slot loading (burning `emitter_diff_baseline.json`
  from 12 entries to `{}`), extracted shared `zc_call_unpack_args()`
  (`call_conv.h`) and multi-ISA `zc_tramp_build_plan()` (`isa/tramp_plan.h`)
  across all 4 trampoline emitters, added `--decisions-only` to
  `tools/verify/emitter_diff.py`, and wired it into `gate_select.py` and
  per-push CI.
- **Slice 13.3 (Sprint 1622, hardened Sprint 1657):** Wired `ZcAddrMatClass`
  non-PIC `movabsq $sym` (`R_X86_64_64`) into `zc_x86_emit_mov_global_asm`
  (`addr_mat.h`, non-PIC ELF only, excluding Darwin & Windows) and added
  the non-PIC relocation-parity row to `emitter_diff.py --decisions-only`.*

**Evidence.** The text emitter (`ir/asm_emitter.c`, 3,353 lines) is a
second implementation beside the raw machine-code emitters, and
divergence keeps surfacing inside other joints: 1291 (text nested stubs
did not place two-word values as the raw stubs did), Joint 10's probe
(raw `R_X86_64_64` movabs vs text `leaq sym(%rip)` PC32 for the same
global), 898 (text path dropping the trampoline context). Parity is
currently a test-gate symptom (`emitter_diff.py`) inside other joints,
so every new stub, call-lowering, or relocation rule is hand-maintained
twice and the sibling emitter is the next bug.

**Target.** A shared decision layer above the two emitters for the
decisions they must agree on — stub argument placement, call lowering
choices, relocation/address materialization (consuming Joint 10's
classification), section/symbol emission choices — with each emitter
keeping its own instruction selection and encoding. Inventory first:
every decision both emitters make, tabulated raw vs text, marking
shared, duplicated-agreeing, and diverged. Not in scope: unifying
instruction encoding or a single MCInst-style backend; the raw emitter's
direct encoding is a feature (JIT, own linker), not the bug.

**Gate.** Emitter-diff extended from encoding comparison to decision
coverage: the inventory's decision table becomes corpus rows (stubs,
calls, relocations by symbol class), raw vs text output compared
semantically (relocations, placement) and executed where the harness
allows, in CI. A decision with only one emitter's row is a gate
failure, not a follow-up.

**Done when** a new stub/call/relocation rule is written once in the
decision layer and both emitters consume it, the duplicated copies are
deleted, and the diff gate covers the decision — not when the two
outputs happen to match on the current corpus.

## Joint 14 — Optimizer Memory/Trap & Strict-FP Contracts

*Added Sprint 1488 from the 2026-12-30 differential probe
([joint-14-optimizer-contracts-inventory.md](joint-14-optimizer-contracts-inventory.md)).*

**Evidence.** Differential probing against `gcc-15 -O2` across `-O0..-O3`
(AOT and JIT) confirmed two `-O2`/`-O3` miscompile classes:
1. `opt_licm_store_hoist` (`src/zero_cc/opt/opt_loop.c:1033`) speculatively
   emits a preheader load and exit store-back without proving non-zero trip
   count or unconditional execution in the loop body, causing `SIGSEGV` on
   0-trip loops (`for (int i = 0; i < n; i++) *p = 99;` with `NULL, 0`) and
   conditional stores (`if (flag) *p = 99;` with `NULL, 4, 0`).
2. `opt_vectorize` (`src/zero_cc/simd/vectorize/vec_analyze.c`,
   `vec_transform.c`) vectorizes floating-point sum reductions at default
   `-O2`/`-O3` without `-ffast-math`, reassociating IEEE-754 additions
   (`16.0` vs `30.0` on `{1e8f, -1e8f, 1.0f, ...}`) and seeding vector
   accumulators with `+0.0f` (`OP_VXORPS`), silently dropping `-0.0f` sign
   bits.

**Target.** Explicit optimizer safety contracts: (1) no pass introduces a
speculative load or store on a path that did not access the address in the
original program; (2) standard `-O0..-O3` preserves IEEE-754 associativity,
NaN, and signed-zero semantics unless an explicit fast-math flag opts in.

**Gate.** `make test-opt-contracts` (`tools/verify/opt_contracts_diff.py`, wired
into `Makefile`, `tools/verify/gate_select.py`, and `.github/workflows/ci.yml`
in Sprint 1501) diffing optimizer-contract, alias-soundness, and strict-FP cases
against `gcc-15 -O2` across ZeroCC `-O0..-O3` (AOT and JIT), plus `make test-opt`
and `make test-simd`.

## Joint 15 — One float model per target (hard or soft)

*Added Sprint 1546 at Walter's request (2026-12-31): real soft-float code
generation for FPU-less targets (Cortex-M, RV32I).*

**Evidence.** On `9741b8b4`, `-mthumb -march=cortex-m0` and
`thumbv7m-none-eabi` emit VFP instructions (an int-only function saves
`d14`/`d15`; double division emits `fdivd`). `--target riscv32 -march=rv32i`
or `rv32imac`, with or without `-ffreestanding`, emits `fmul.d`/`fdiv.d`;
under QEMU with F/D off the program dies with an illegal instruction.
`-mabi=ilp32` and `-mfloat-abi=soft` only warn. No working soft-float target
exists. The same probes show two integer gaps: `rv32i` output uses `M`
instructions, and `cortex-m0` output uses `movw`/`movt`/`sdiv`, which ARMv6-M
lacks.

**Root.** "This target has FP registers" is never decided; each path assumes it.

**Inventory (2026-12-31, search-based; slice 15a completes it site by site).**

| Area | Sites | Today |
|---|---|---|
| Request | `driver/driver_opts.h` (`-march` parsed for V/SVE only; `-mabi`, `-mfloat-abi`, `-mfpu` ignored; triples set thumb/baremetal only) | No float input reaches the compiler |
| Predefines | `main.c` (`__ARM_*`, `__riscv*`) | No `__SOFTFP__`, `__ARM_FP` or `__riscv_flen` |
| Per-ISA table | `isa/target_traits.h`, `isa/*/*.c` register traits (`num_fp_regs`, FP argument registers, `vararg_floats_in_gpr`) | Fixed per ISA; the natural home for the shared model |
| ABI placement | `ir/lowering/abi32.{c,h}`, `call.c`, `core.c`, `varargs.c`, `abi_value_layout.h`, `ret_regs.h`, `half_abi.h`, `cx_half_abi.h`, `complex_abi.c`, `a32_vfp_groups.h`, `a32_vfp_call_slots.h`, `a32_param_save.h`, `call_fp_slots.h`, `mc/call.c` | `ISA_AARCH32`/`ISA_RISCV32` tests imply VFP / ilp32d |
| Register allocation and frames | `ir/regalloc.h` FP pool; `aarch32_frame.h`, `aarch32_internal.h` d14/d15 save area | FP pool always on; d14/d15 saved unconditionally |
| Lowering of FP values | `cast.c`, `unop.c`, `binop.c`, `builtins/fpconst.c` (and builtins that reach libm) | FP opcodes, no libcalls except `_Float16` helpers |
| Emitters | `aarch32_asm.c`, `aarch32_fp64.c`, `aarch32.c`; `riscv_asm.c`, `riscv_asm_vec.c`; `ir/asm_emitter.c`, `isa/tramp_asm.c`, `ir/lowering/mc/fp.c` | Emit VFP / F / D directly |
| Vectorizer | `simd/vectorize`, `simd/slp` | Must stay off for soft targets |
| Object and link | `jit/elf_writer.c` (float-ABI flags), `linker_reloc.h` default flags, `linker/elf_reader.c` checks | Always hard-float |
| Runtime selection | `driver/link_pipeline.c` (zero_rt archive by ISA and thumb only; ARM system link hard-codes `-mfloat-abi=hard`; RV32 needs an ilp32d musl); `Makefile` zero_rt builds | No soft multilib |
| Runtime | `zero_rt/core/soft_float.c` (incl. `__aeabi_*`), `soft_quad.c`, `soft_decimal.c` | Routines exist; plain `float`/`double` math never calls them. ARM `__aeabi_*` float names are mostly missing, and `zero_rt_baremetal_thumb.a` lacks `soft_float.o` |

**Two axes.** A target is an ISA profile (what instructions and registers
exist) and an environment (Linux or bare metal). Cortex-M cores are constraint
profiles on the Thumb side of `isa/aarch32`, one row per core in the shared
table. The environment picks musl or the bare-metal `zero_rt`, startup, linker
script and syscalls. [okf/target-model.md](okf/target-model.md) records what
each flag does today; every slice below updates it in the same commit.

**Environment bugs found while documenting (2026-12-31).** A `-none-`/`-elf`
triple linked a Linux program, or with `--baremetal` no startup code. Fixed in
Sprint 1549. Still open for 15h: AArch64 and RV64 have no bare-metal runtime
archive, and `arm-eabi` is treated as Linux.

**Target.** One float model, resolved once from triple, `-march`, `-mcpu`,
`-mabi` and `-mfloat-abi`, stored with the target, and read by ABI placement,
lowering, register allocation, emitters, the object writer and zero_rt
selection. Soft targets pass `float` like `int` and `double` like `long long`,
and call zero_rt for arithmetic, compares and conversions.

**Slices.**

| Slice | Work | Gate |
|---|---|---|
| 15a | Complete the inventory; move today's decisions behind the shared table. No behavior change | Assembly and object output byte-identical on the test corpus for all targets, before and after; `test-isa-qemu`; ABI interop |
| 15b | Detect FPU-less requests; float use is a clear error until codegen exists; no FP saves in int-only functions; correct `isa-backends.md` | Driver tests; no FP instruction in accepted soft-target output |
| 15c | Cohesion and coupling review of the model and its consumers, then the bug probe | Review record in this document; probe rows become gate cases |
| 15d | RV32 `ilp32` soft float, soft zero_rt and objects | QEMU with F/D off; GCC `ilp32` comparison; mixed links both ways |
| 15e | Cortex-M3/M4/M7 soft float (soft is the default, as in `arm-none-eabi-gcc`) | No VFP in disassembly; execution under a system emulator |
| 15f | `sqrt`/`fma` and other builtins, complex, RV32I without `M` | Extends the 15d/15e gates |
| 15g | Cortex-M0/M0+/M1 (ARMv6-M) backend, added 2026-12-31 at Walter's request: its own integer instruction selection on top of the 15e soft float. No `movw`/`movt`, `sdiv`/`udiv`, `IT` blocks or other ARMv7-only instructions (constants from literal pools or shifts, division through runtime helpers, no `ldrex`/`strex` atomics), with a matching ARMv6-M `zero_rt` build | Every object, including `zero_rt`, assembles and disassembles as ARMv6-M only; execution on an emulated Cortex-M0; GCC `-mcpu=cortex-m0` comparison and mixed links |
| 15h | Environment axis: one resolved Linux/bare-metal value that triples, `--baremetal`, `--semihosting` and `-T` set (`-ffreestanding` leaves a Linux target Linux, as GCC does; Walter, 2027-01-02); runtime, startup, layout and syscalls read it | Driver tests for every row of the environment table in `okf/target-model.md`; images run under emulators |

Until 15g lands, a Cortex-M0 request is a clear error.

Added to 15h on 2027-01-02 at Walter's request: Cortex-M0 `-S`, linking
through zerocc and backtraces (`.debug_frame`); signaling NaN bits through
`float` parameters and returns; and struct-of-floats arguments to `()`
functions on hard-float ARM (done, Sprint 1652).

Sprint 1588: ARM `-mfloat-abi=softfp` is refused on floating use (it silently
emitted the hard-float convention).

15f-1 (Sprint 1625), RV32 without `M`. Review: every machine word already goes
through `riscv_emit_u32` and assembly can be rewritten per function, as for
soft float, so one file (`isa/riscv/riscv32_muldiv.c`) covers both outputs with
no change to the emitters. The coupling is fixed branch offsets across a
multiply: only the RV32 64-bit overflow check has one, and it is refused.
Still open in 15f: `_Complex` divide and `long double _Complex` returns in soft
float, `sqrt`/`fma` without libm.

15f-2 (Sprint 1632), soft `_Complex` returns. Review: where the result goes is
decided in `abi_value_layout.h` (the `a0`/`a1` pair) and `abi_classify.h` (the
hidden pointer); `stmt.c`, `complex_abi.c` and `call.c` only follow. Both tables
key on `zc_rv32_softfp`, so a new float width has to update both. Divide needs a
`__divdc3` call built for the soft convention and is a separate slice.

15f-3 (Sprint 1634), `sqrt`/`fma` without libm. Review: one self-contained
runtime file with no compiler coupling, added only to the bare-metal archives so
it can never shadow musl or glibc. Rounding modes and `errno`/`fenv` are not
covered. There is no bare-metal archive for AArch64 or RV64 (15h).

15f-4 (Sprint 1636). Review: both divide sites (`binop.c`,
`assign/i64_vm_complex.c`) call one helper, `zc_soft_divdc3` in `quad.c`, that
owns the word layout; the hard-float paths are untouched. This closes 15f except
`long double _Complex` returns on `-elf` triples, which follow the older
`long double` = `double` mismatch with GCC.

15g first slice (Sprint 1637): isolated ARMv6-M ALU expansion and executable
A32 differential. No driver or emitter routing change. Next slices need
frame/memory/control flow (single load/store and push/pop expansion landed in
1638; register shifts, extends and branch slots in 1639; unaligned accesses such as packed members still need byte splitting),
shared raw/text emission and relocation checks,
divide helpers and the ARMv6-M runtime, followed by mixed GCC links and boot
validation. ARMv6-M remains rejected until those paths are ready.

1640 wired freestanding integer `-c` objects for Cortex-M0. Left for 15g:
`-S`, the ARMv6-M `zero_rt` (divide and 64-bit helpers come from libgcc since
1641), linking,
unaligned and packed access, and `-g`.
1643 added the M0 runtime archive and 1644 soft float. Left now: `-S`,
linking, unaligned and packed access, and `-g`. 1645 runs the armv6m tests in
hosted CI. 1646 added packed and `#pragma pack` structs and 1648 added `-g` (no
`.debug_frame` yet, so M0 backtraces stop at one frame). 1649 boots an image
on QEMU `micro:bit`. `-S` and linking remain.
1660 links integer M0 programs with zerocc; float helpers (`__aeabi_f*`,
`__aeabi_d*`) and `-S` remain.

Notes from the 15e-15h review, to apply in those slices:
- 15f and 15g share one lowering for cores without hardware divide or multiply.
  Pull it forward if 15e changes helper dispatch. `-march=rv32i` still emits
  `div`/`rem` today.
- Soft float must take `_Complex` through the Joint 11 classifier before Joint
  12; `float _Complex` returns are refused today.
- The RV32 soft-float frame limit rejects large test programs and has to be
  lifted for freestanding probes to gate 15e-15g.
- 15h lists the environment limits: RV32 soft float links against hosted musl,
  and `zero_rt` soft float rounds to nearest only and ignores `fenv`.
- AArch64 binary128 helpers come from a cross toolchain's `libgcc`; the
  AArch64 `zero_rt` archive has no `soft_quad`, so links fail without one.

15b landed in Sprint 1554: RISC-V without D and ARM soft-float or FPU-less core
requests fail on FP use, and nested-function trampolines skip FP saves for
them. Left for later: Cortex-M4/M7 defaults, `softfp`, RV32 without M, and a
link-time check.

**Out of scope until Walter decides otherwise.** Single-precision hardware
float on Cortex-M4.

Bugs-first applies: a silent wrong result found in 15a or 15c gets its own
sprint. The inventory already turned up two, fixed ahead of 15a: x86-64 math
builtins returning wrong values (Sprint 1544) and builtin result types lost in
`sizeof`/`__typeof__`/`_Generic` (Sprint 1545).

15a is partly done. Sprint 1550 put the float facts in `TargetTraits` and
routed object `e_flags`, the AAPCS32 VFP argument bank, the d14/d15 save and
the system-link float option through them, with `-c` and `-S` output identical
on all six targets. Sprint 1551 moved the VFP-variant-only tests in `call.c`,
`core.c` and `varargs.c` to `zc_vfp_arg_abi`, with identical output again. The
other ISA tests there are pointer-width, 64-bit pair, aggregate and variadic
rules. Still open in 15a: the `float`/`double` scalar tests that send a value to
an FP register (they are spelled as type checks, not ISA checks, and need the
soft-value design first), the emitter and runtime-selection sites, and the built-in linker's default flags (`linker_reloc.h` gives ARM the
soft-float bit 0x200). Unexamined: RV64 without F/D and AArch64
`-mgeneral-regs-only`.

## Joint 15 review and probe, Sprint 1555 (slice 15c)

Cohesion:

- The request is resolved in one place (`driver/float_request.h`) and the per-ISA
  facts sit in `TargetTraits`.
- "This function needs FP" is decided after lowering, by an IR and signature
  scan, not where a value is placed. Soft float (15d) has to move the decision
  into lowering, and the scan then goes away.
- FP scratch and argument saves are emitted in several places (AArch32 frame in
  both emitters, and the trampolines), each asking `zc_hard_float` itself. A new
  save site can miss it; `make test-soft-float` is the guard.

Coupling:

- Object `e_flags`, runtime archive choice and predefines read the ISA, not the
  request. 15d must pass the resolved float model to all three.

Probe:

| Case | Result |
|---|---|
| Cortex-M request without `-mthumb` | Emitted ARM-mode code an M core cannot run. Fixed in 1555 |
| `+nofp`, single-precision `-mfpu`, Cortex-M4/M33 with floating point | Emitted double-precision VFP. Refused since 1555 |
| `cortex-m23`, `armv8-m.base` | Emitted ARMv7 code. Refused since 1555 |
| `-flto`, several input files, `-S`, varargs, 64-bit division | No FP leak, errors as expected |
| Unused `static inline` float function | Refused at `-O0`, accepted at `-O2`. Open, goes away with 15d |
| Int-only object for a soft request | `e_flags` still says hard float, so GNU ld rejects a mix with soft objects. Open, 15d |
| Float predefines (`__SOFTFP__`, `__riscv_flen`, `__ARM_FP`) | Never defined. Open, 15d/15e |
| Linked image | Runtime and libc are hard float. Open, 15e |

## Joint 15 review before 15e: Cortex-M soft float (Sprint 1590)

Read from the source and from Thumb assembly for the QEMU corpus at `-O0` and
`-O2`. Nothing here is implemented yet.

Cohesion:

- Every binary VFP word, ARM and Thumb, goes through `arm32_emit_u32` as an A32
  encoding (Thumb is translated afterwards by `aarch32_emit_as_thumb`). One
  intercept there covers both. No site emits a Thumb VFP word directly.
- Assembly output is a second path and uses two spellings: UAL (`vldr`, `vstr`,
  `vmov`, `vcvt`, `vmrs`, `vpush`, `vpop`) and pre-UAL (`fstd`, `fldd`,
  `fcpyd`, `flds`, `fsts`, `fcmpd`, `faddd`, `fsubd`, `fmuld`, `fdivd`). The
  two paths must share one operation list, as on RV32.
- The AAPCS32 VFP-or-base choice is one predicate, `zc_vfp_arg_abi`, asked in
  `call.c`, `core.c` and `varargs.c`. It reads the target only. Soft has to make
  it false for a soft request; the base convention already exists there for
  variadic functions, but it has not been exercised for named parameters.

Coupling, and where RV32's design does not carry over:

- `s` registers alias `d` registers, so the slots must be 32-bit `s` words,
  with `dN` as the pair `s2N`, `s2N+1`.
- Compares set flags (`vcmp` then `vmrs`). The helper result has to rebuild the
  VFP flags, including unordered (C and V set). This is the main correctness
  risk.
- A helper call inserted between a `cmp` and its conditional instruction
  destroys the flags, so an expansion must save APSR. The code uses many `IT`
  blocks; no conditional VFP move showed up in the corpus.
- d14 and d15 are saved in the prologue by `vstr`, which soft output must drop.
- The runtime and libc used for hosted ARM links are hard float.

Gate, as far as this machine allows: no VFP in the disassembly, and Thumb
objects run on an A-profile core under `qemu-arm`. There is no
`qemu-system-arm` here, and a hosted Thumb binary stops with an illegal
instruction on the `qemu-arm` M-profile CPUs, so execution on an M core waits
for startup code and a system emulator (15h).

Slices: 15e-1, values inside a function (`-c`, `-S`); 15e-2, base AAPCS
parameters, returns, variadics and nested functions; 15e-3, soft `zero_rt`,
`e_flags`, predefines and link selection.

15e-1 landed in Sprint 1592: the intercept is `isa/aarch32/aarch32_soft_float.c`,
shared by the word sink and an assembly rewriter. The slots are 32 `s` words
plus an emulated FPSCR at the bottom of the frame. The d14/d15 prologue save is
already tied to hard float. Helper calls save APSR, align `sp` and rebuild NZCV
from `__aeabi_*cmp*` results. Floating call boundaries are refused until 15e-2.

Review before 15e-2 (calls, Sprint 1598):

- Cohesion: "base AAPCS or VFP" was already decided per signature by
  `is_variadic`. One predicate, `zc_a32_base_pcs`, now answers it for
  variadic and soft signatures alike.
- Coupling: HFA returns, VFP argument lanes, named composites and the sibling
  tail call each assumed that a non-variadic function uses VFP registers.
  Composites needed the most care: soft signatures take the AAPCS group path,
  so records travel by value in core and stack words on both sides.
- The five standing ABI interop failures are x86-64 scenarios
  (`vzeroupper`, half/bf16, x87 long double) and do not touch this path.

Found while probing, present in hard-float builds too and not fixed here:

- `-D'N(x)=...'` on the command line does not define a function-like macro.
- `a.d[i] += x` on a by-value struct parameter's array member is lost.
- A K&R `float` parameter reads the wrong value.
- Random mixed-record signatures miscompile in hard-float ARM calls, for
  example `F1 f(char, F1)` at `-O2` for Cortex-M3. Rechecked in Sprint 1652:
  it passes with hard float. A wrong value reproduces only when a Cortex-M3
  object (soft float by default) is linked to hard-float GCC code, so this
  was most likely a mistake in the test setup.

Found after the landing, not fixed here:

- RV32 calls to external functions use `jal` (`R_RISCV_JAL`) only. A large
  translation unit fails to link once a callee is more than 1 MB away: an `-O0`
  soft-float build with about 830 KB of text stopped at `__netf2`.

Sprint 1599 took the first of these. The lost update was not about struct
parameters: `d[i] += f` and `*p += f` converted a float right side a second time
(the scalar FP model already holds it as a double), on every ISA. Still open,
found by the same matrix and present before the fix:

- `_Atomic double += long double` gives garbage on x86-64. (Taken by Sprint
  1613, which also covered RISC-V, `__float128` and integer objects.)
- ARM: `op=` on a variable captured by a nested function is wrong when the right
  side is a captured 64-bit or computed value. (Sprint 1615: any read of a
  captured 64-bit integer was wrong on ARM, Thumb and RV32.)
- ARM `-O2`: a very large translation unit of float `op=` tests crashes part way
  through. (Sprint 1619: not ARM and not float. Past 16384 string or constant
  references the later ones were left unpatched on every ISA, and static pointer
  initializers past 16384 the same. The caps are now 32768 and a full table is a
  compile error.)
- riscv64 atomic `op=` hang with bit 31 set: Sprint 1623. The cause reached
  further: negative narrow atomics were wrong on every target.
- Open: an integer operand of floating compound assignment is not rounded to
  `float` first (`ll -= f`, `u -= f` with large values), non-atomic too.
- Open: riscv64 `__atomic_fetch_nand` is left as a libatomic call.
- Fixed in Sprint 1633 (`e27eeae4`): widened ELF writer symbol indices from
  16-bit to `uint32_t` end-to-end with `elf-symbol-index-wrap` regression tests.
- riscv64 has the same `jal`-only reach limit as RV32.

Sprint 1607 took the call reach limit on both. It was worse than a link error:
a call back to a function more than 1 MB earlier in the same file was truncated
silently. A single function with more than 1 MB of code still has `jal`-only
jumps inside it and is not covered.

Order of the next claims, one bug each: compound assignment to an array member
of a by-value struct parameter, K&R `float` parameters, then function-like
`-D` macros.

Sprint 1603 took the K&R `float` one. The definition now receives a hidden
`double` and narrows it on entry, unless a prior prototype said `float`. The
same matrix showed that calls through `double (*)()` were marshalled as
variadic on ARM and RISC-V, and that riscv64 misplaced the ninth and later
double of a `()` call. Both are fixed. Still open:

- Hard-float ARM: a struct of floats passed to a `()` function goes in core
  registers, not VFP registers. Fixed in Sprint 1652, with the same fault for
  larger 8-byte aligned records.
- A K&R `float` parameter of a GNU nested function, called through a `()`
  pointer, still expects a float.

Sprint 1604 took the riscv64 argument bug that the K&R test matrix exposed:
32-bit unsigned arguments and results are now sign-extended at the call
boundary. Values stay zero-extended inside a function, and a ZeroCC callee
already handled sign-extended input.

Sprint 1605 took the `-D` function-like macro bug. Command-line definitions
with a parameter list now go through the `#define` parser.

Outcomes of earlier review checks:

- Blast radius of the floating `&&`/`||` miscompile fixed in Sprint 1587
  (traced to Sprint 482, Dec 10): an instrumented pre-fix compiler logged no
  affected operand in Lua 5.4.9 (34 of 34 files, objects identical),
  `sqlite3.c` and `shell.c` (identical), 1644 of 1732 repository test files, or
  the `zero_rt` archives. Several other smoke libraries were only partly
  covered, and the smoke scripts were not rerun.
- `long double` and Sprint 1580: truthiness of binary128 `long double` on
  64-bit targets was not affected. Sprint 1580 did fix riscv64 `long double`
  add and subtract (164 of 6000 targeted cases were off by one ulp before it,
  none after).

## Joint 15 review and probe before 15h (Sprint 1655)

**Cohesion.** The environment is decided in the option loop of
`driver/driver_opts.h` by five separate writes of `opts->baremetal` (board
triple, `--baremetal`, `--semihosting`, `-ffreestanding`, and a `-T` script's
contents), plus `board_target` as a second flag meaning a real board. Two
questions share one boolean: "do not assume a hosted C library"
(`-ffreestanding`) and "there is no OS" (a board).

**Coupling.** Consumers test the boolean directly: predefines and the hosted
quad check in `main.c`, `tgt.hosted_linux` set at three compile entry points,
the runtime archive name chosen twice in `driver/link_pipeline.c`,
`driver/driver_mode_table.h` and the linker options. No ISA backend reads it.

**Probe** (`ed5dde05` code, programs run under QEMU user mode).

| Request | Result |
|---|---|
| `-ffreestanding` on a Linux target | Links and runs as a Linux program, but defines `__BAREMETAL__` and removes `__linux__` and `__unix__`. GCC keeps both |
| `arm-eabi` | Linux program and Linux macros. GCC treats this triple as bare metal |
| AArch64 or RV64 bare metal (`--baremetal` or `-none-`/`-elf` triple) | Link succeeds with no startup code; `return 3` from `main` segfaults |
| x86-64, ARM, Thumb, RV32 `--baremetal` | Link with startup code |
| Cortex-M0 (`thumbv6m`) link | Refused with an error (integer programs link since 1660) |

**Slices for 15h.**

| Slice | Work |
|---|---|
| 15h-1 | One environment value, resolved once in the driver, read by every consumer above |
| 15h-2 | `-eabi` triples without an OS name are bare metal |
| 15h-3 | AArch64 and RV64 bare metal: startup and runtime archive, or a clear link error |
| 15h-4 | Cortex-M0 `-S`, linking through zerocc and `.debug_frame` backtraces |
| 15h-5 | Signaling NaN bits through `float` parameters and returns (call path, independent of the environment) |

**Decision for 15h-1** (Walter, 2027-01-02: match GCC). `-ffreestanding` on
a Linux target stays Linux. Done in Sprint 1656; a Cortex-M core with
`-ffreestanding` is still bare metal.

Sprint 1659 did 15h-2 and 15h-3: `-eabi` triples that name no OS are bare
metal, and an AArch64 or RV64 bare-metal link with no startup code is an
error. Building those startup and runtime archives is not done.

## Joint 15 design, slice 15d: RV32 soft float (Sprint 1556)

**What has to be covered.** Compiling the test corpus to RV32 assembly at
`-O0` and `-O2` (3,364 compiles) shows a small set of FP instructions: loads
and stores (`flw`, `fld`, `fsw`, `fsd`), moves and sign operations (`fmv.d`,
`fmv.x.w`, `fabs.d`, `fneg.d`), arithmetic (`fadd.d`, `fsub.d`, `fmul.d`,
`fdiv.d`), compares (`feq.d`, `flt.d`, `fle.d`) and conversions (`fcvt.d.s`,
`fcvt.s.d`, `fcvt.d.w`, `fcvt.w.d`). `zero_rt/core/soft_float.c` already has
the matching helper routines.

**Choice: expand at emission, keep the IR.** For a soft request the RV32
emitters replace each FP instruction with integer code and a helper call. FP
registers become 8-byte slots in the current frame. Register allocation and
lowering stay as they are.

- Raw output has one instruction sink (`riscv_emit_u32`); assembly output is
  rewritten per instruction. Both must go through one shared list of
  operations, so they cannot drift.
- An expansion saves and restores every caller-saved integer register except
  its result, so it is invisible to the allocator. This is slow and correct;
  speed is not a goal of 15d.
- Fixed-offset branches over FP instructions break when code grows. The RV64
  unsigned conversion has one (`riscv64_fp.c`). Every RV32 path needs an audit
  before 15d-1 lands.
- Rejected: a legalization pass in lowering that turns `double` into integer
  pairs. It touches every consumer listed in the inventory, and RV32 has no
  64-bit registers to hold the values.

**ABI.** `ilp32` passes `float` and `double` like integers. The existing path
for named floats past the `fa` registers already does that, so a soft request
sets the FP argument register count to zero and returns values in `a0`/`a1`.
Trampolines and `va_arg` follow.

**Slices.**

| Slice | Work | Gate |
|---|---|---|
| 15d-1 | Expansion in both emitters for values inside a function; floating parameters, returns and calls stay refused | `qemu-riscv32 -cpu rv32,f=false,d=false,zfa=false` runs; no FP instruction in output |
| 15d-2 | `ilp32` parameters, returns, variadics and nested functions | Differential run against `riscv64-linux-gnu-gcc -mabi=ilp32`, calls both ways |
| 15d-3 | Soft `zero_rt` build, object `e_flags`, `__riscv_float_abi_soft`, link selection | Linked programs run with F/D off; mixed links with GCC soft objects |

**Spike (Sprint 1557).** A throwaway script rewrote ZeroCC's RV32 assembly for
one function (arithmetic, compares, `float`/`double` and integer conversions,
at `-O0` and `-O2`) into slots plus helper calls. It ran correctly under QEMU
with F and D off and had no FP instruction. Not covered: the raw emitter,
unsigned conversions, and any call that passes floating values. What it showed:

- FP slots need a stable base. With `s0` kept as the frame pointer (the spike
  disabled frame-pointer omission on RV32), the prologue can reserve the slots
  below the frame without changing the compiler's frame layout.
- Helpers must be built for `ilp32`. The spike used `soft_float.c` compiled by
  GCC. ZeroCC cannot build that file for a soft target until 15d-2, because
  the helpers take `float` and `double` parameters. 15d-1 therefore cannot
  link a program with ZeroCC's own runtime.

**15d-1 (Sprint 1559).** Landed for `-c` and `-S` (`isa/riscv/riscv32_softfp.c`).
Slots are reserved only in functions whose IR uses FP, so integer functions
keep their frames. A call that passes floating values is caught at the
instruction level (an `fa` register), which covers direct, indirect and
library calls. Open: frames near 2 KB, `_Float16`, and everything in 15d-2/3.

**15d-2 (Sprint 1561).** Floating parameters, returns, calls and variadics now
compile, with one soft calling convention selected once. Still refused:
`_Complex` returns, nested functions with floating signatures, and `_Float16`
or complex-divide helper calls.

**15d-3 (Sprint 1579).** Soft compiler-support archive, `e_flags` for soft
integer objects, and linking with ZeroCC's linker against a soft musl named by
`ZC_RV32_MUSL` (none is vendored). Checked locally with F and D off, including
mixed links with GCC `ilp32` objects both ways. Open: programs that include
musl's `<math.h>` (long double helper arguments), and the 15d-2 refusals.

**15d-4 (Sprint 1582).** float/double to and from `long double` pass raw bits
in integer registers under soft float, so musl's `<math.h>` works, and slot
access reaches frames up to 16 KiB. Open: floating ABI registers (`_Complex`
returns), nested float functions, `_Float16`, `_Alignas` above 16.

**15d-5 (Sprint 1589).** Removed the frame limit. The expansion and the word it
needs both stay in `riscv32_softfp.c` (the backend copy raises the local
floor), so generic lowering is unchanged. Open, seen while checking: a call is
one `JAL`, and the built-in linker reports out of range instead of adding a
veneer once `.text` passes about 1 MiB; soft code reaches that sooner.

## Sequencing

| Order | Work | Why there |
|---|---|---|
| 0 | 905, 906 and 917 are landed; 907 is closed without a fix | Clear only claims that overlap the proposed slice. |
| 0′ | Read-only inventory for Joints 1–5 as capacity allows | The initial ILP32 inventory landed in 994. Inventory on other tracks can proceed independently, including the header checker. |
| 1 | Joint 1 ILP32 placement, Joint 2 classification | Joint 1 closed through 1045 plus follow-ups 1047–1049; Joint 2 landed through 1051. |
| 2 | Joint 3 initializer evaluator | Complete at `eae74ea3` (456/456 standalone probe). |
| 3 | Joint 9 declaration/type identity, Joint 5 driver/link-mode table, Joint 10 stage 0 | Joint 9 queue landed 2026-12-27/28 (1066–1073, 1075); Joint 5 closed (1474–1618, 0 silent cells); Joint 10 stage 0 landed (ELF `-shared` rejected, 1075; `-fPIC`/`-fPIE` warning, 1358). |
| 4 | Joint 4 header coverage, Joint 7 smoke → ISAs → default-on | Joint 4 cohorts continue (`float.h`/`statx`/`ucontext.h` 1609–1611, Darwin stdio 1620); Joint 6 closed through Sprint 1541; Joint 7 Slice 7.1 landed (1614, CI 1618). |
| 5 | Joint 10 PIC-lite stages 1–5 | Landed: Stages 1–4 x86-64/AArch64/RV64 + cross-ISA own-linker `ET_DYN` (1509–1522, 1621) and Stage 5 AArch32 PIC (1626–1630). |
| Next | Joint 11 Slices E–H | Walter's order of 2026-12-25: ahead of the remaining bug queue. Slices A–G landed (all 5 Linux ISAs at 0 known-wrong rows; only `win64`: 182 `compile-nest` rows parked on Joint 7.2). |
| Then | Joint 13 emitter decision parity | Landed Slices 13.1–13.3 (Sprints 1617, 1618, 1622, hardened 1657). |
| Joint 15 | Target model slices 15a–15h (float model, ARMv6-M, environment) | Added Sprint 1546 at Walter's request (2026-12-31): 15a extraction first, cohesion/coupling review before the bug probe. |

Bugs-first still overrides this order outside Joint 11: a confirmed silent
wrong result found during any inventory gets its own sprint ahead of the
extraction it was found in, and is recorded as a matrix row so the gate
keeps it. Inside Joint 11 the Sprint 1296 constraint applies instead:
ratchet row first, fix through the interface, bugs-first only for
regressions or urgent user-blocking bugs.

## Track handoff

A listed owner is the owner of the cited claim or landed slice only. A new
slice needs an owner on the live board; this table does not assign one.
The evidence column names the last reviewed base or relevant landed slice,
not a claim that the next action has already been verified.

| Track | Recorded owner and evidence | Next action |
|---|---|---|
| 1. ILP32 ABI placement | 995 matrix, 1022 ratchet removal, 1024 selected return adoption, 1045 (`3d7304be`), and follow-ups 1047 (`f16fd878`), 1048 (`e112d320`), 1049 (`e726193b`) | Keep the strict local matrix and focused hosted checks distinct. Revisit 907 only with a reproducible case. |
| 2. ABI classification | Instinct compiler lane, claimed queue landed through 1051 (`9916ab66`) | Reuse the landed classifiers for Joint 1. Keep argument and return checks separate; the excluded and residual cases are not assigned by this plan. |
| 3. Initializer evaluation | Complete at `eae74ea3` (Sprint 1136); 456/456 standalone probe incl. original 48 failures, 8/8 invalid-subtraction rejects | Closed. Reopen only on a new instance of the class. |
| Bitfield precision/conversion | Instinct compiler lane, 906 at `ab8bc9d0`; Develop, 933 at `3c32a4a2` | Keep the direct mixed-width comparison and its controls in the precision/conversion regression set; do not infer coverage from 933 alone. |
| 4. Virtual headers | Active front: cohorts through 1434 + 1609–1611 (`float.h`, `statx`, `ucontext.h`) + 1620 (Darwin stdio) landed; coverage ledger live | Continue cohorts to parity or explicit exclusion; split `virtual_headers.h` per family on touch; generated declaration tables. |
| 5. Driver and link modes | Closed through Sprint 1618 (1474–1476, 1498, 1616 `zc_driver_mode_validate()` + 14 conflict checks + `--levels 0 1 2 3`, 1618 per-push CI; **0 silent cells**) | Closed. Keep `driver_mode_matrix.py` in CI; reopen only on a new silent-ignore mode bug. |
| 6. IR contracts | Complete through Sprint 1541 (1505/1526 binding+visibility, 1506/1541 `REG_FLAGS`/`FLAGS_NONE` separation & `0xFE` retirement, 1527 `ZcTypeRef` + unbounded temp-tag table, 1532/1536/1538–1540 full 5-bit `ZcOpSig` payload containment across 545 opcodes, `ir_contract_check.py` 25 contracts at baseline) | Closed for the incremental ratchet (`Instr` layout redesign and C builder API stay out of scope; `!drop` stays counted-only/reserved). Reopen only on a new IR contract leak or new opcode/payload family. |
| 7. Nested-function contexts | Slice 7.1 landed Sprint 1614 (`STB_LOCAL` linkage, `-shared` W^X pool, `make test-nested-pool`, CI-wired Sprint 1618) | Slice 7.2 (`ms_abi` `r10` static chain unlocking 182 Win64 `compile-nest` rows) and Slice 7.3 (cross-ISA W^X pools + default-on). |
| 8. Own-linker layout | Develop, 938 at `df21ca81`; Instinct compiler lane, 940 at `80430de9` | Closed for the tracked work. Keep the guards and existing gates; no new task. |
| 9. Declaration and type identity | Queue landed 2026-12-27/28 (1066–1073 + 1075, other lane after unparking) | Extraction/corpus follow-through only; reopen on a new instance of the class. |
| 10. PIC / address-materialization classification | Stages 0–5 landed: x86-64 full PIC + own-linker `ET_DYN` (1509–1522), AArch64/RV64 PIC-lite + own-linker `ET_DYN` (1621, hardened 1657), AArch32 PIC (1626–1630); `make test-pic` 100% PASS | Complete for ELF PIC across x86-64, AArch64, RV64, RV32, and AArch32 (`--zerocc-link -shared` for AArch32 remains an optional trailing slice). |
| 11. One ABI classification | Instinct compiler lane; Slices A–G landed through 1436; all 5 Linux ISAs at **0** known-wrong rows (`abi_matrix_known_wrong.txt`: only `win64`: 182 `compile-nest` rows) | Slice H (delete remaining old copies, file-header contracts) + Win64 `compile-nest` rows (blocked on Joint 7.2). |
| 12. Aggregate value representation | Inventory Sprint 1480; Slice 12.1 corpus Sprint 1523, 12.2 `record_repr.h` extraction Sprint 1553, 12.3 consumer migration Sprint 1567 (aliases deleted) | Slices 12.1–12.3 landed; `record_repr.h` is the one representation decision site. Dual-type unification beyond the canonical view (interning, twin walkers) remains unowned, not a named slice. |
| 13. Raw/text emitter decision parity | Slices 13.1–13.3 landed (Sprints 1617, 1618, 1622, hardened 1657): `emitter_diff_baseline.json` at `{}`, shared `zc_call_unpack_args()` + `zc_tramp_build_plan()`, non-PIC `movabsq` parity, `--decisions-only` in CI | Closed for the mapped decision slices. Reopen on a new raw/text decision divergence. |
| 14. Optimizer memory/trap, alias & strict-FP contracts | Complete through Sprint 1501 (`docs/joint-14-optimizer-contracts-inventory.md`, `make test-opt-contracts` wired into `gate_select.py` and per-push CI) | Closed: `opt_licm_store_hoist` must-execute/0-trip safety (1489), strict IEEE-754 FP reduction refusal (1490), `opt_vectorize` universal runtime alias guards/refusal and `opt_loop_fusion` dependence hardening (1491), `opt_slp`/`opt_gvn`/`opt_loop_delete`/`opt_loop_unswitch`/`opt_branchless` contract hardening (1500), and CI closure (1501). Reopen only on a new optimizer/FP contract violation or explicit `-ffast-math` opt-in. |
| 15. Target float model & environment | 15a–15g landed through Sprint 1652 (RV32 soft float + no-M + soft complex, Cortex-M0 ARMv6-M bare-metal/soft-float/packed/DWARF/QEMU boot); 15h environment review/probe landed Sprint 1655 | Execute 15h-1..15h-5 (single environment value, `-eabi` bare-metal, AArch64/RV64 bare-metal startup/runtime, Cortex-M0 `-S`/link/`.debug_frame`, sNaN call-path bits). |
| Darwin neighborhood | `docs/darwin.md`: x86-64/arm64 Mach-O, `__DATA_CONST`, arm64 stack varargs (1612), native macOS x86-64 CI smoke + `___stdoutp`/`__mod_term_func` fixes (1608, 1620) | Add arm64 `LC_CODE_SIGNATURE` ad-hoc signing for native Apple Silicon execution. |
| Win64 native unwind harness | Landed Sprint 917 (2026-12-28) | Native CI evidence for six single-TU DLL frame shapes; wider SEH claims stay structural (see `docs/windows.md`). Live claim status is in `in-flight/` + `IN-FLIGHT.md`, not restated in prose. |
| Windows neighborhood | Plan recorded Sprint 1324 (`docs/windows.md`), refined Sprint 1326 (Stage 1a/1b split, LLP64/`chkstk`/`.reloc`/`__imp_*`): MinGW-w64 + UCRT, executable-first; Win64 COFF unwind tables for `-c`/multi-file landed in Sprint 1419 | A neighborhood, not a joint: PE layout (Joint 8 analogue), `ms_abi` rows (Joint 11), DLL classification after Joint 10, headers (Joint 4), SEH/unwind. Native Windows CI execution is the evidence bar. |

## Joint 9 review, Sprint 1066

- Cohesion: file-scope declarator shape is decided in three places (the
  global-declaration path, the `extern` path and the inline-struct path),
  each with its own initializer and comma handling. This sprint makes each
  one rebuild a later declarator from the specifiers, but does not merge
  them.
- Coupling: all three depend on `zero_cc_parse_declarator` for grouped
  shapes and on the static-address evaluator plus a shared array-name
  helper for initializers. Extraction should give them one declarator
  loop.

## Joint 9 review, Sprint 1067

- Cohesion: a VLA's bounds now live in the type for both spellings, so
  declaration, `sizeof` and lowering read one representation.
- Coupling: the typedef handler declares hidden locals and returns their
  declarations to the statement parser. Lowering is unchanged.

## Joint 9 review, Sprint 1068

- Cohesion: scope identity for record tags is decided in one place, the
  statement parser, before any declaration path runs.
- Coupling: it relies on every consumer reading the tag from the token
  stream. Typedef and enum names still use flat tables.

## Open risks at Sprint 1440 review (2026-12-30)

- Joint 9's queue landed 2026-12-27/28 after unparking; the residual
  risk is extraction lag (three declarator paths, flat typedef/enum
  tables — see the 1066–1068 reviews below), so new declaration-shape
  instances should become corpus rows, not new registration paths.
- Sprint 917 landed 2026-12-28: native Win64 unwind evidence in CI
  for six frame shapes. Claim status/expiry duplicated into prose
  drifted within hours of the 1356 refresh; prose now points at the
  claim files instead of restating them.
- Sprint 1216 landed the native ILP32 `va_list` cursor (`ec017e27`),
  unblocking the declarations that waited on it.
- Sprint 780's abbreviated-gate deviation was ratified as an instance
  on 2026-12-23 (Step 0); abbreviated-on-overlap is not precedent.
- Nightly provisioning is proven: Sprint 1199 completed Sprint 1104's
  half-landed fix, and the Dec 25 nightly sanitizer sweep ran 870 ok /
  0 FAIL against the Dec 24 baseline of 726 ok / 144 FAIL (all
  provisioning). Remaining nightly reds that run were infrastructure
  (tarball fetch timeouts) and the own-linker `.note.gnu.property`
  rejection, fixed in Sprint 1279. The OKF log rotation risk is closed
  (Sprint 1152: 28,707 → 18,639 bytes).
- Vendored dependencies now carry provenance READMEs and fail-closed
  update scripts (musl 1227/1229; bearssl/quickjs/c-torture/gcc.dg/ryu
  1271, gcc.dg consumer correction 1293): corpora updates are deliberate
  sprints with smoke/baseline re-verification, not one-command bumps.
- Joint 11 sequencing: Slices B/C landed before Slice D adoption, per
  the Sprint 1296 constraint, and Slice D closed 2026-12-27; the
  remaining risk is Slices E–H stalling half-adopted per target,
  leaving two placement paths per boundary there.
- Dual type representation (`ZeroCCType` vs `TypeInfo`) underlies
  Joints 9, 11, and 12. The classifier reads the canonical view
  (Sprint 1299), but twin walkers outside SysV and the absence of
  interning remain unowned slices.
- Landing velocity vs gate depth: Heavy/nightly lag the tip, so
  regressions can surface hours after landing; per-landing CI is the
  exact-tree check. Gate selection/cache audit gaps found 2026-12-29
  are closed (1403–1405: fail-closed tested base, cache bound to build
  flags/compiler bytes, one claim parser); the prose-drift lint (1390)
  keeps plan docs from restating claim status.
- Optimizer contracts and FP semantics: probed 2026-12-30 and named
  **Joint 14** ([joint-14-optimizer-contracts-inventory.md](joint-14-optimizer-contracts-inventory.md))
  after confirming `opt_licm_store_hoist` speculative `SIGSEGV` and
  default `-O2`/`-O3` FP reduction reassociation / signed-zero loss.

## Non-goals

- No full Python port; the Python frontend lowers to IR, the C kernel
  optimizes and generates code. Compile speed and gate velocity are the
  product.
- No structural IR redesign beyond the ratchet without a separate decision.
- No merging per-ISA ABI rules that genuinely differ into one flag-soup rule.
- No behavior change smuggled into an extraction slice; if extraction exposes
  a bug, the bug is its own sprint.
- No full CompCert-style mechanized rewrite of the compiler in Coq/Lean;
  formal V&V attaches incrementally via SMT translation validation on ZIR,
  executable IR semantics, and solver-checked ABI/encoding tables (above).
- Windows is a target neighborhood with its own plan
  ([windows.md](./windows.md), Sprint 1324: MinGW-w64 + UCRT,
  executable-first; 900 landed single-TU PE SEH/unwind, 917 landed
  native unwind testing in CI), not a joint in this plan; macOS execution,
  many-contributors setup, and PEP 853 hosted mode remain separate
  decisions.
