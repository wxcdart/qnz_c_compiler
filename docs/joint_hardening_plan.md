# ZeroCC joint-hardening plan

*Published in Sprint 918 (2026-12-20); updated in Sprints 941, 942, 947, 994 and 1029.*

*Progress reviewed on 2026-12-22 at `718f460d`. Fetch `origin/main` and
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

## Step 0: Clear only overlapping claims

These outcomes affect which structural slices can start. The live board,
not this snapshot, records active claims and ownership.

- **905 landed** in [`e65557ab`](https://github.com/wxcdart/qnz_c_compiler/commit/e65557ab8084b727cd1e66309f72e93cc9a20259). The
  full-width automatic brace initializer fix passed the exact x86-64
  regression, adjacent controls and the focused GCC matrix. It no longer
  blocks initializer inventory or a non-overlapping extraction.
- **906** landed separately in
  [`ab8bc9d0`](https://github.com/wxcdart/qnz_c_compiler/commit/ab8bc9d07216ac6a3a5a098680af6c8f9327ea7d).
  Its regression covers the direct signed `__int128:33` comparison against
  `long long`, with the stored value and explicit cast as controls. This is
  precision/conversion evidence, not initializer or ABI-placement evidence.
- **907 closed as cannot reproduce** in [`27775646`](https://github.com/wxcdart/qnz_c_compiler/commit/27775646d5bfd89f21d69f5ac16e55454419b11e).
  A 576-declaration sweep did not reproduce the reported `int64_t:33`
  by-value corruption. No compiler change. Reopen separately only if the
  original `BF` declaration and `make_bf`/`use_bf` bodies, or an equivalent
  reproducible case, become available.
- **917 remains parked.** The native MinGW Win64 unwind harness is test
  tooling, separate from the landed Sprint 900 fix and not a dependency
  for the other tracks.

The 901–903, 908–914 and 916 claims landed. Sprint 923 completed the first
AArch32 extraction, not the ABI track. Sprint 938's layout freeze and Sprint
940's final static PIE placement and bounds check are separate landed slices
of [Joint 8](#joint-8--own-linker-layout-ordering-closed-with-contract).

**Historical hosted CI snapshot (2026-12-21):** The [Sprint 906 run](https://github.com/wxcdart/qnz_c_compiler/actions/runs/50860038053) for `30880b43`
was in progress at review time. The [Sprint 905 run](https://github.com/wxcdart/qnz_c_compiler/actions/runs/50855110586)
for `3481689c` was in progress at review time.
These runs are separate from the local gates recorded with the landings.
The [prior run for `832a14af`](https://github.com/wxcdart/qnz_c_compiler/actions/runs/50839105422)
(Sprint 940's product plus its board close) passed `test`, `ilp32` and
`package-neon`. Markdown-only pushes to `main` do not run those workflows;
do not attribute these results to later commit SHAs.

<details>
<summary>Sprint 941 historical notes (not current queue or CI state)</summary>

The notes below preserve the intermediate snapshots from the 941 refresh.
Use the live board and exact current CI runs for sequencing decisions.

- Landed since the first draft: 878 (designated words in quad unions), 879
  (ILP32 wide vector-lane div/rem), 883 (ext80 isnan/isinf), 884 (checked
  integer precision — `__builtin_*_overflow` `__int128`), 885/886 (AArch64 and
  RV64 fixed two-float HFA records in FP lanes), 887 (AArch32 fixed 128-bit
  GNU vectors in VFP lanes), 898 (nested trampoline context retained by text
  path), 888 (AArch64 8-byte GNU vectors in D lanes), 904 (host guard for the
  888 d15 fixture, `c202d669`), 889 (x86-64 128-bit atomic store/load,
  `c8983107`), 890 (unprioritized GNU constructors before main, `cf9eeba6`),
  891 (virtual `math.h` APIs, `6c0c5c80`), 892 (glibc `wchar.h` GNU va_list
  typedef, `54b655af`), 893 (UTF-16 literal code units, `b37a1edd`), 915
  (nightly fuzz oracle: representable signed 128-bit checks, `9c07e574`),
  894 (fmin signed zero, `659c4b7e`), 895 (call-live register pairs,
  `45ac986e`), 896 (VLA type-name `sizeof`, `fe891098`), 897 (ILP32 wide
  aggregate brace stores, `7b632221`), 900 (Win64 PE unwindable frames,
  `a0f6f82d`; 899 folded into it), 918 (this plan published to
  `docs/joint_hardening_plan.md`, `3c4e0dad`, board `fc1a9888`; docs-only),
  908 (wide-atomics diagnostics/lock-free reporting, `d11af245`), 916
  (builtin `va_list` sized as five target pointer slots, `a31c5b05`,
  board `c10a09aa`), 901 (RV32 indirect typedef `long long` placement,
  `1bb431d1`), 902 (RV32 capturing-trampoline `long long` entry pair,
  `7f7f2f97`), 903 (AArch32 capturing trampoline trailing integer,
  `9e138aa2`, board `e3e73361`) — the three ILP32 calling-path splits,
  each GCC split-TU 12/12 with strict five-ISA 713/713, native 576,
  driver 689, target sanitizer 870; 910 (full zero_rt allocator size
  checks, `ea795553`, board `eba874fb`: checked size/alignment arithmetic,
  non-destructive failed realloc, bundled musl unchanged; native 576/576,
  driver 693/693, target sanitizer 870/870, with maintainer-approved
  910-only carry for three exact-base bare-metal failures tracked in 920),
  911 (x86-64 bundled binary128/decimal helpers staged into slim
  `libzerort.a`, `52216ee6`, board `dc9b75f6`: installed release-math
  40/40 incl. binary128 and Decimal32/64/128 O0–O3 empty-PATH, sysroot
  27/27 reproducible, native 576, driver 693, target sanitizer 870; only
  the x86-64 slim archive gained members, musl unchanged — but see the
  package-neon CI red below), 925 (native package-neon staging through
  the Makefile so `asan_musl.o` is built, `a239268f`; locally both
  packages built, 96 installed checks pass — but CI package-neon still
  fails, now at the installed-gate step, see CI note), 926 (AArch32
  GNU-text ARM definitions typed `STT_FUNC` so GNU ld mode-switches
  from default-Thumb GCC callers, `00f39568`; split-TU O0–O3, raw
  objects byte-identical across 1,446 five-ISA cells), 913 (bundled
  ASan live musl heap bounds, `a51c99cb`; installed 121/121 both
  producers, strict five-ISA 723/723 O1+O2), 914 (bundled ASan
  freed-heap quarantine / use-after-free, `8ed51a7e`; installed
  137/137 both producers), 922 (AArch32 ARM word compare-exchange
  operand aliasing, `9e560b59`, board `937ff5b0`; raw+text O0–O3,
  strict five-ISA 725 O1+O2). 913–914 complete the bundled x86-64 ASan
  queue (912 stack/global, 913 live bounds, 914 lifetime); 922 was
  previously parked, now landed — do not re-queue it. Landed since
  `937ff5b0`: 920 (bare-metal ARM GOT reservation before layout
  allocation, `46c01491`, board `c0270a16`: four GOT synthesis sites
  bumped `.data` by 1024 without extending content — no-`.data`
  Cortex-M links segfaulted, `_sbss` landed below `_edata`; reserve
  once in `layout_sections` via `outsec_zero_extend`, shared by
  script/non-script paths; test-baremetal PASS, native 576/576,
  driver 493/493), 927 (optimizer must not scalarize loop stores
  across atomic RMW/fences, `4f58a60a`, board `4b852ca5`: CAS retry
  loop's expected-value slot was hoisted across the atomic op;
  native 577/577, optimizer sweep 444 matches, SIMD subgates pass,
  mixed ARM raw/text O0–O3). New claim: 928 external `SHN_COMMON`
  (`gcc -fcommon`) own-linker repair (Develop, bugs-first,
  Walter-approved 2026-12-21; sibling of 920 — exempt commons in
  the relocation undefined check and allocate commons before
  VMA/LMA layout so `_sbss >= _edata`). 920/928 are the own-linker
  layout joint in miniature: allocation order re-derived per
  synthesis site instead of once in layout. Landed since
  `4b852ca5`: 928 (external `SHN_COMMON` commons allocated before
  layout, `6a34097e`), 931 (complex `__real__`/`__imag__` compound
  assignment and inc/dec, `dc1bd757`; differential 88/88, native
  578/578, driver 493/493), 932 (union designated-init member
  switch zero-reinitializes union, `7a968581`; differential 48/48,
  native 579/579, driver 493/493), 929 (grouped static aggregate
  array-pointer relocations, `9c1ddfd0`; native 580/580, driver
  566/566, zero_san 870/870 — rebased/regate over 932's
  initializer-file change), 930 (installed-package NEON fixture
  staging, `ce549e52`, board `9bce16c1`; exact landing tree
  137/137 pinned consumer). New claim: 933 precision-aware
  bitfield reduce (Develop, after 932). Active claims at
  `9bce16c1`: 905–907, 917, 919, 921, 933. Claims 889–907 have
  not all cleared at that checkpoint (905–907 remained).
  858 was reconciled as superseded by 865. Still claimed at that checkpoint: 905 x86-64 `int64_t:64`
  bitfield brace initialization, 906 signed `__int128:33` comparison, 907
  investigation of the reported `int64_t:33` by-value corruption (not
  reproduced; needs the exact declaration/bodies), 917
  MinGW-only Win64 unwind testing. New claims since the last update: 919
  host ASan portability + wide-literal intern leak (claimed; parked —
  inherited reds matched exact bases, incl. Conda GCC 14.4
  `fmin_builtin_signed_zero` failing standalone without ZeroCC), 920
  bare-metal Cortex-M vector-table + AArch32/Thumb `_sbss >= _edata`
  failures (claimed; widened `205d6106` to the three inherited exact-base
  checks carried by 910),
  921 host ASan ext80 nested-function trampoline crash (claimed; matched
  exact base, split from 919). 920 has since landed and 928 is newly
  claimed (see above); active claims at `4b852ca5`: 905–907, 917,
  919, 921, 928. At that checkpoint, 905–907 were still open.
  Do not re-queue claimed scopes inside a refactor.
- CI: the type-tag-strict red from the 868 tip is cleared, and 904's landing
  cleared the 888 test-job red. The five-ISA QEMU differential red through
  893–897 is cleared by 916: root cause was builtin `va_list` sized from an
  incorrect numeric ISA instead of target pointer width; its board row
  records strict five-ISA CI O2 713/713 and all 12 original RV64 cases at
  O1, native 576, driver 689, target sanitizer 870, with no
  baseline/skip/settings changes. Push CI for `e3e73361` completed
  success 2026-12-20 ~19:18 ET: `test`, `ilp32`, and `package-neon`
  all success (Actions run 50697171887); the 901/902 intermediate tips
  and `c10a09aa` (916 board) are also CI success. Push CI for 910 product
  `ea795553` completed success (Actions run 50705156928: `test`,
  `ilp32`, `package-neon` all success). Push CI for 911 board `dc9b75f6`
  completed failure (Actions run 50706317402): `test` and `ilp32`
  success, `package-neon` failure — the installed gate went 24/40
  because all 16 new numeric-helper runs failed with
  `/input/test/sysroot/numeric_helpers.c: No such file or directory`
  (fixture not staged into the CI container input; the 24 pre-existing
  math/NEON/hello runs passed). That red is 911's gate wiring, not a
  helper-coverage result, and is unclaimed on the board at `f79407bf`.
  Landed since: 924 (RISC-V text large-frame `s0` save, `9cf64509`),
  909 (locked 32/64-byte whole-object atomics, `76d803a3`), 923
  (AArch32 fixed integer-pair placement extraction, `ce870930` — Joint 1's
  first extraction slice), 912 (bundled native ASan stack/global,
  `e69c71af`, board `ab5cd9f6`), then 925/926/913/914/922 above.
  Still claimed then: 905–907, 917, 919–921 (920 landed since, 928
  claimed since; see above).
  CI at 2026-12-21 ~02:35 ET (all completed runs; no run yet for board
  tip `937ff5b0`): 923 `ce870930` (run 50718560814) and 912 board
  `ab5cd9f6` (50719396879) failed `ilp32` at the AArch32 fixed
  integer-pair split-TU interop step plus `package-neon`, `test`
  success. 925 `a239268f` (50721899143) still failed both — `ilp32`
  same step, `package-neon` now at the installed-package gate step
  rather than the build/staging step (925 moved the failure later;
  its local 96/96 did not clear CI). From 926 `00f39568`
  (50723524672) through 913 `a51c99cb` (50725684624), 914 board
  `4b657a5f` (50731285157), and 922 `9e560b59` (50733403710):
  `test`+`ilp32` success, `package-neon` failure at the
  installed-package NEON gate step only. So the 923 ilp32 red is
  cleared at/after 926 (consistent with 926's GNU-text interworking
  fix; not separately attributed), and the sole remaining CI red is
  `package-neon` installed-gate, cause not visible from job/step
  status alone and unclaimed on the board. Do not call tip CI green.
  Update 2026-12-21 ~07:11 ET: 920 product `46c01491` (run
  50792452247) completed `test`+`ilp32` success, `package-neon`
  failure at the same installed-package NEON gate step. Tip
  `4b852ca5` run 50797534249 in progress at check time, with
  `package-neon` already failed at that same step and
  `test`/`ilp32` still running — so the sole CI red remains
  `package-neon` installed-gate, still unclaimed; do not call tip
  CI green. Update 2026-12-21 ~09:18 ET: 930 claimed and landed
  the package-neon staging fix. 932 product `7a968581` (run
  50812564682) completed `test`+`ilp32` success, `package-neon`
  failure at installed-gate (pre-930). 929 board `92183fb6` run
  50818414232 in progress: `ilp32` success, `package-neon`
  failure (pre-930 tree), `test` running. Tip `9bce16c1` run
  50819496970 in progress: `package-neon` **success** and
  `ilp32` success, `test` still running — the long-standing
  package-neon red is cleared by 930; do not call tip CI green
  until `test` completes.
  Remaining known reds are the exact-base
  host-ASan failures carried for 908/916 only and now claimed as 919
  (parked) and 921, plus 920 Cortex-M. The nightly heavy tier failure on
  `ab1b020c` is attributed and fixed by 915 (fuzz oracle emitting
  unrepresentable signed 128-bit checks).
- One process decision to ratify or reject: Sprint 780's final rebase used
  abbreviated gates after four full regates livelocked against other smoke
  lanes, although the incoming movement overlapped (CI passed). Until
  ratified, abbreviated-on-overlap is not precedent. Still unratified
  at `832a14af`.

- Landed since `9bce16c1`: 933 (precision-aware bitfield reduce,
  `3c32a4a2`), 934 (own-linker `.bss` memsz includes alignment gaps,
  `c95f49b0`), 919 (host ASan portability + wide-literal intern leak),
  921 (host ASan ext80 trampoline), 935 (unknown script memory region
  is a link error, `05477d43`), 936 (explicit script section VMA
  honored, `dc166c0e`), 937 (NOLOAD canonical extent as memsz,
  `1a747a42`), 938 (layout-freeze invariant, `df21ca81`), 939 (Thumb
  GNU-text word compare-exchange, `1cd02422`), 940 (static PIE
  reservation derived from final ELF layout, `80430de9`, board
  `832a14af`). 935–938 + 940 with 920/928/934 close the own-linker
  layout joint — see Joint 8. Active claims at `832a14af`: only
  905–907 and 917 at that checkpoint. The package-neon
  installed-gate red standing since 911 was cleared by 930.
- CI at `832a14af`: tip run 50839105422 in progress at check time —
  do not call tip green. Prior tips `7359c693` (939 board, run
  50834993080), `df21ca81` (938), `1a747a42` (937), and `dc166c0e`
  (936) completed success.
- Reality check on sequencing: the inventory sprints (Step 0′) were
  never dispatched — bugs-first work consumed all capacity. Joint 1
  extraction still has exactly one slice (923). The plan's order is
  aspirational until an inventory actually runs; that is a capacity
  fact, not evidence the joints are wrong — 2026-12-21's bugs
  (cxpart, union designators, bitfield precision, seven linker-layout
  instances) all landed inside named joints.

</details>

Read-only inventory can run in parallel. Before editing, let overlapping
claims land or agree on non-overlapping file and test boundaries. This plan
records sequencing preferences; it does not change the existing queue.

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

**Remaining claimed work.** Develop owns 1022 (clear the matrix ratchet,
after 1016) and 1024 (adopt `abi32_ret` in the return consumers, after
1023). Both predecessors have landed. At the review base, the matrix
still had the same known cases on both local GCC setups; a 56/56 run
is not a clean ratchet. Follow the live board for claim scope and
ordering. Do not expand either claim here.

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

**Progress at `718f460d`.** The claimed Joint 2 classification queue
has landed. This closes that queue, not every ABI discrepancy or every
consumer in the target above.

| Landed slices | What they share or preserve |
|---|---|
| 1004/1005 (`d1c4a7ac`, `72444d51`), 1007 (`737be0d9`), 1008 (`743f2809`) | AArch64 fixed two-float HFA argument and return classification, RV64 fixed two-float lanes and fallback, and AArch64 variadic HFA shape classification. |
| 1009 (`011d07a7`), 1010 (`55631ab4`), 1025 (`20b03279`) | Typed short-vector lanes; AArch64 D/Q distinction and AArch32 fixed `d0`/`d1` versus true variadic `r0`–`r3` 128-bit returns. |
| 1012 (`ec8cc8c2`), 1013 (`98739719`), 1014 (`bb72bb84`), 1015 (`eeaad8ce`), 1016 (`718f460d`) | Common boundary layout for complex, HFA, scalar/pair, aggregate groups/hidden results, and short vectors respectively. Target-specific placement and calling conventions remain distinct. |

1016 passed 1,064 local focused checks, including isolated argument and
return comparisons, and 792 strict local QEMU comparisons. Both local
ILP32 matrices passed 56/56 with the existing ratchet unchanged. Half-HFA
returns stay excluded; pre-existing mixed-compiler failures are separate
repros, not fixed or newly claimed here. The separate hosted RV32 setup
work is not evidence for or against these local results.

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

## Joint 4 — Virtual headers and sysroot precedence

**Evidence.** Virtual `ctype.h` missing `isblank`/`isascii` (869);
virtual `math.h` missing `isfinite`, `fma*`, `lrint*`, `llrint*`
(implicit-declaration warnings, then link failure) — fixed per-name in 891;
glibc `wchar.h` did not parse on the default path — fixed in 892
(`__gnuc_va_list` typedef); `u"..."` literals truncated — fixed in 893.
Each was found by probe, not by a coverage gate. Header shadowing means a
missing declaration is a silent miscompile risk, not a build error.

**Target.** Generated declaration-coverage check: every declaration in the
corresponding musl header is either provided by the virtual header or listed
as an explicit exclusion with a reason. Implicit declaration of a known libc
name is a gate failure. Keep the framing straight: the bundled no-GCC path
already uses musl as the math library with ZeroCC's own linker — this joint
is about declaration coverage and precedence, not vendoring a libm, and a
green GNU-interop run never stands in for the bundled path.

**Gate.** Coverage checker in CI over all virtual headers; a compile-only
smoke that includes each virtual header alone and uses each declared name.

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

## Sequencing

| Order | Work | Why there |
|---|---|---|
| 0 | 905 and 906 are landed; 907 is closed without a fix and 917 remains parked | Clear only claims that overlap the proposed slice. |
| 0′ | Read-only inventory for Joints 1–5 as capacity allows | The initial ILP32 inventory landed in 994. Inventory on other tracks can proceed independently, including the header checker. |
| 1 | Joint 1 ILP32 table, Joint 2 classification | The claimed Joint 2 queue landed through 1016. Its classifiers inform Joint 1; the remaining claimed Joint 1 work stays with Develop under the live board's order. |
| 2 | Joint 5 driver/link-mode table | Kills the silent-ignore class; AOT helper and ctor/dtor bugs are user-visible today |
| 3 | Joint 3 initializer evaluator, Joint 4 header coverage | Steady sibling-bug rate; Joint 4's checker is cheap and catches a whole class |
| 4 | Joint 6 ratchet steps, Joint 7 smoke → ISAs → default-on | Already moving; pace set by smoke results, not by queue pressure |

Bugs-first still overrides this order: a confirmed silent wrong result found
during any inventory gets its own sprint ahead of the extraction it was
found in, and is recorded as a matrix row so the gate keeps it.

## Track handoff

A listed owner is the owner of the cited claim or landed slice only. A new
slice needs an owner on the live board; this table does not assign one.
The evidence column names the last reviewed base or relevant landed slice,
not a claim that the next action has already been verified.

| Track | Recorded owner and evidence | Next action |
|---|---|---|
| 1. ILP32 ABI placement | 994 inventory, 995 matrix, 996/997 partial placement adoption; Develop owns the 1022 and 1024 claims | Clear the matrix ratchet and adopt `abi32_ret` under the existing claims and order. Revisit 907 only with a reproducible case. |
| 2. ABI classification | Instinct compiler lane, claimed queue landed through 1016 at `718f460d` | Reuse the landed classifiers for Joint 1. Keep argument and return checks separate; the excluded and residual cases are not assigned by this plan. |
| 3. Initializer evaluation | Instinct compiler lane, 905 at `e65557ab` and 929 at `9c1ddfd0`; Develop, 932 at `7a968581` | Inventory initializer forms and how each emits relocations, using the landed 905 regression for the full-width brace case. |
| Bitfield precision/conversion | Instinct compiler lane, 906 at `ab8bc9d0`; Develop, 933 at `3c32a4a2` | Keep the direct mixed-width comparison and its controls in the precision/conversion regression set; do not infer coverage from 933 alone. |
| 4. Virtual headers | Next slice unassigned; plan reviewed at `3ff45363` | Inventory virtual-vs-musl declarations and explicit exclusions. Independent of the ABI backlog. |
| 5. Driver and link modes | Next slice unassigned; plan reviewed at `3ff45363` | Inventory mode-specific archives, init/fini and diagnostics. Keep ELF placement in Joint 8. |
| 6. IR contracts | Next slice unassigned; plan reviewed at `3ff45363` | Continue the existing checks one measured change at a time. |
| 7. Nested-function contexts | Next slice unassigned; plan reviewed at `3ff45363` | Finish x86-64 activation-bound context smoke before widening to other ISAs. |
| 8. Own-linker layout | Develop, 938 at `df21ca81`; Instinct compiler lane, 940 at `80430de9` | Closed for the tracked work. Keep the guards and existing gates; no new task. |
| Win64 native unwind harness | Instinct compiler lane, 917 on the live board | Parked. Does not hold up unrelated work. |

## Non-goals

- No full Python port; the Python frontend lowers to IR, the C kernel
  optimizes and generates code. Compile speed and gate velocity are the
  product.
- No structural IR redesign beyond the ratchet without a separate decision.
- No merging per-ISA ABI rules that genuinely differ into one flag-soup rule.
- No behavior change smuggled into an extraction slice; if extraction exposes
  a bug, the bug is its own sprint.
- Windows execution landed single-TU (900, Win64 PE SEH/unwind; 917 is a parked
  claim for MinGW-only native unwind testing); macOS execution, many-contributors setup, and PEP 853
  hosted mode remain separate decisions, not part of this plan.
