# ZeroCC joint-hardening plan

*Published into the repo in Sprint 918 (2026-12-20), docs-only.*

*2026-12-20, updated ~16:03 ET after fetching `origin/main` at `98593c4c`
(Sprint 917 MinGW-only Win64 unwind testing claimed). Shareable working plan —
sequencing assumes the active claims 901–903, 905–914, 916–917 land first;
nothing below should be claimed in a way that overlaps them without
re-reading their scopes in
`IN-FLIGHT.md` on a freshly fetched `origin/main`.*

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
4. **Small gated sprints** — claim in `IN-FLIGHT.md`, follow `AGENTS.md` +
   `docs/coding_style.md`, OKF + `docs/okf/log.md` + `CHANGELOG.md`
   [Unreleased] in the same commit, clean build + `make test` +
   `make test-driver` + style + OKF lint before push, push by explicit SHA
   with tree-hash assertion, patch+ledger checkpoint at every gate milestone.
   Markdown-only movement needs no regate; conflict-free disjoint-file rebase
   gets `make test` + `make test-driver`; overlap keeps the full regate.

## Step 0 — clear the board first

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
  `a0f6f82d`; 899 folded into it).
  858 is reconciled as superseded by 865. Still claimed: 901 RV32 indirect typedef `long long`
  placement, 902 RV32 capturing-trampoline `long long` entry pair, 903
  AArch32 capturing trampoline trailing integer, 905 x86-64 `int64_t:64`
  bitfield brace initialization, 906 signed `__int128:33` comparison, 907
  investigation of the reported `int64_t:33` by-value corruption (not
  reproduced; needs the exact declaration/bodies). New claims since the last
  update: 908 wide-atomics diagnostics/lock-free reporting, 909 wide-atomics
  zero_rt whole-object parity, 910 full zero_rt allocator size checks, 911
  x86-64 bundled binary128/decimal helper coverage, 912–914 bundled x86-64
  Linux ASan (stack/global, live heap bounds, use-after-free). Do not
  re-queue claimed scopes inside a refactor.
- CI: the type-tag-strict red from the 868 tip is cleared, and 904's landing
  cleared the 888 test-job red (904, 889, 890, 891 push CI success). Since
  892, push CI is red only in the ilp32 job's five-ISA QEMU differential
  step (test and package-neon success), through 893–897; 900's push CI was
  in progress at this update, and its Win64 unwind validation run succeeded
  on the candidate (`33ad5ab4`). 916 is claimed for the 12 strict RV64 raw
  mismatches, reproduced identically on base `afd26ea4` and the 900
  candidate with matching stdout/exit at O1 and CI O2 — inherited, cause
  still unverified, no baseline/skip changes allowed to pass the gate. The
  nightly heavy tier failure on `ab1b020c` is attributed and fixed by 915
  (fuzz oracle emitting unrepresentable signed 128-bit checks).
- One process decision to ratify or reject: Sprint 780's final rebase used
  abbreviated gates after four full regates livelocked against other smoke
  lanes, although the incoming movement overlapped (CI passed). Until
  ratified, abbreviated-on-overlap is not precedent.

Inventory sprints (step 1 of each joint below) are read-only and can run in
parallel with Step 0. Extraction sprints wait for the relevant claims to land.

## Joint 1 — ILP32 ABI placement (AArch32 + RISC-V32)

**Evidence.** ILP32 `struct{__int128}` by value returns 0:0 on AArch32 and
loses the hi word on RISC-V32; earlier: 9th/10th double params read 0
(fixed 575), AArch32 HFA and `_Float16` placement each needed separate
caller/callee/variadic fixes (596/598/600/611/612), vector `va_arg` routing
(577), wide-bitfield RMW/div (856/861), ILP32 wide vector-lane div/rem (879), AArch32 128-bit vector return lanes (887). 897 (ILP32 128-bit brace init) landed, and three more ILP32 calling-path
splits were claimed after it: 901 (RV32 indirect typedef `long long` in
`a2:a3` vs `a1:a2`), 902 (RV32 capturing trampoline reloading the saved `a1`
word twice), 903 (AArch32 capturing trampoline dropping the trailing stack
int after a `long long` pair) — caller, indirect, and trampoline paths each
re-deriving pair placement, exactly this joint. 64-bit assumptions leaked into the
value model, then each ABI shape got patched per path.

**Target.** One declarative placement table with *per-ISA rule rows* —
AArch32 even-pair/no-split and RISC-V32 named `long long` packing genuinely
differ; do not merge them into one rule with flags. Shared by caller, callee,
trampoline, `va_start`/`va_arg`, group/sret, and stack-overflow paths.

**Gate.** GCC differential matrix, split-TU zg/gz/zz: scalar, 64-bit pair,
`__int128`, `_Complex`, HFA, vector, struct args and returns; variadic tails;
indirect calls; stack overflow; O0–O3; raw and text. Note GCC rejects
`__int128` on ILP32, so those rows use expected-value oracles, not GCC
differential — say so in the fixture, don't fake an oracle.

**Done when** a new argument class is added by adding table rows, and the
matrix fails if any one path disagrees.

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

## Joint 3 — Initializer and address-expression evaluation

**Evidence.** Brace-init nested-cast offsets (840, seven bugs in one fixture),
static-local sibling relocs dropped by IPO (854), grouped static initializers
(860), null-base member offsets (863), file-scope compound-literal struct
init giving `[3 0]` and `&(struct S){3,4}` broken at file scope while local
forms pass; 905 (`int64_t:64` bitfield zeroed by brace initialization) and
906 (signed `__int128:33` comparison) are claimed, 907 investigates the
unreproduced `int64_t:33` by-value report. Each initializer form has its own evaluator and its own reloc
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
narrow or hit an internal error instead of diagnosing (908 claimed;
zero_rt whole-object parity 909), and the bundled path has its own claimed
queue (910 allocator size checks, 911 binary128/decimal helpers in the slim
bundled archive, 912–914 bundled ASan). CMake shared-library builds fail through the known PIC/shared
gap. Each mode assembles its own link line and its own feature set.

**Target.** Declarative mode table — JIT / raw AOT / text AOT / LTO / shared
/ PIE / `--zerocc-link` — where runtime archives, init/fini handling, and
supported features are rows, and an unsupported feature in a mode is a
diagnostic, never silence. Silent-ignore is the bug class: constructors
(890), `_Atomic __int128` miscomputing instead of diagnosing (889 landed
x86-64 load/store; 908/909 cover wider shapes), and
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

## Sequencing

| Order | Work | Why there |
|---|---|---|
| 0 | Land 901–903, 905–914, 916–917; clear the ilp32 five-ISA CI red via 916; confirm 900 CI | Claimed scopes overlap Joints 1/2/3/5; main is not yet CI-green at the tip |
| 0′ | Inventory sprints for Joints 1–5 (parallel, read-only) | No collision with Step 0; extraction scopes come from these tables |
| 1 | Joint 1 ILP32 table, Joint 2 classification | Highest confirmed-bug density; Joint 2's classifier is an input to Joint 1's rows |
| 2 | Joint 5 driver/link-mode table | Kills the silent-ignore class; AOT helper and ctor/dtor bugs are user-visible today |
| 3 | Joint 3 initializer evaluator, Joint 4 header coverage | Steady sibling-bug rate; Joint 4's checker is cheap and catches a whole class |
| 4 | Joint 6 ratchet steps, Joint 7 smoke → ISAs → default-on | Already moving; pace set by smoke results, not by queue pressure |

Bugs-first still overrides this order: a confirmed silent wrong result found
during any inventory gets its own sprint ahead of the extraction it was
found in, and is recorded as a matrix row so the gate keeps it.

## Non-goals

- No full Python port; the Python frontend lowers to IR, the C kernel
  optimizes and generates code. Compile speed and gate velocity are the
  product.
- No structural IR redesign beyond the ratchet without a separate decision.
- No merging per-ISA ABI rules that genuinely differ into one flag-soup rule.
- No behavior change smuggled into an extraction slice; if extraction exposes
  a bug, the bug is its own sprint.
- Windows execution landed single-TU (900, Win64 PE SEH/unwind; 917 claims
  MinGW-only native unwind testing); macOS execution, many-contributors setup, and PEP 853
  hosted mode remain separate decisions, not part of this plan.
