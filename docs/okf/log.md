---
type: Log
title: ZeroCC OKF Knowledge Bundle Log
description: Sequential changelog tracking how and when the ZeroCC OKF knowledge bundle evolves alongside compiler sprints.
resource: okf/log
tags: [zerocc, changelog, log, okf]
timestamp: 2026-12-21T18:00:24Z
timestamp: 2026-12-20T03:48:52Z
timestamp: 2026-12-19T19:29:42Z
timestamp: 2026-12-19T19:52:57Z
timestamp: 2026-12-19T20:05:58Z
timestamp: 2026-12-19T13:08:18Z
timestamp: 2026-12-19T13:05:35Z
timestamp: 2026-12-19T12:43:38Z
timestamp: 2026-12-19T12:37:30Z
timestamp: 2026-12-19T12:24:05Z
timestamp: 2026-12-19T12:20:01Z
generated: antigravity-agent
verified: engineering-lead
status: active
---

# ZeroCC OKF Bundle Log

## 2026-12-21: Sprint 946 development plan uses the shared board

[The development plan](../development_plan.md) keeps the strategic roadmap and
verification requirements. [IN-FLIGHT.md](../../IN-FLIGHT.md) is the single
source for claims, landing order and closed work. The plan links to existing
verification evidence rather than copying gate totals. Markdown only.

## 2026-12-21: Sprint 944 development plan rename and refresh

The project plan is now [docs/development_plan.md](../development_plan.md)
(was `ZEROCC_Development_Plan.md`) and records current board status: active
claims 905, 906 and parked 917, 907 closed as cannot reproduce, and the landed
work since Sprint 692. A claim is not described as a fix. Inbound links in the
README and OKF pages follow the rename. No compiler or gate changes.

## 2026-12-21: Sprint 942 joint hardening plan sequencing

The [joint hardening plan](../joint_hardening_plan.md) now distinguishes
active work from historical notes, clears only overlapping claims, and
records what each track needs next. Sprint 941's linker joint stays intact.
The rebase rule follows AGENTS.md §9. No compiler or gate changes.

## 2026-12-20: Sprint 918 joint-hardening plan published

The shareable joint-hardening plan is now in the repo at
[docs/joint_hardening_plan.md](../joint_hardening_plan.md): inventory-first
extraction of one declarative table/evaluator per joint (ILP32 placement,
complex/HFA/vector classification, initializer evaluation, virtual headers,
driver/link modes, IR ratchet, nested contexts), each with a differential
gate. Sequencing assumes active claims 901-903, 905-914, 916-917 land first.

## 2026-12-20: Sprint 874 virtual math classification macros

Both virtual-header routes now expose the math classification macros
and the same `FP_*` codes as bundled musl. See [Frontend and Types](./frontend-and-types.md).

## 2026-12-20: Sprint 875 runtime floating-point classification

`__builtin_fpclassify` selects among the five integer results without
evaluating the floating operand twice. See [ISA Backends](./isa-backends.md).

## 2026-12-20: Sprint 873 ILP32 long-long bit builtins

Runtime bit counts operate on both GPR64 words; `bswap64` reverses and
exchanges them. See [RV32 64-bit Integer](./rv32-i64-roadmap.md).

## 2026-12-20: Sprint 872 ILP32 runtime sign bits

`signbit` and `copysign` no longer shift native 32-bit temporaries as if
they held an entire double. See [ISA Backends](./isa-backends.md).

## 2026-12-20: Sprint 871 normal floating-point classification

`__builtin_isnormal` uses the exponent and retains the source format
boundary for widened `float`. See [ISA Backends](./isa-backends.md).

## 2026-12-20: Sprint 870 x86-64 integer-to-float emitter parity

Raw x86-64 integer-to-single conversion now uses the full register, like
the text emitter. See [Scalar Float on x86-64](./scalar-float-x86.md).

## 2026-12-20: Sprint 866 AArch64 short vector ABI

16-byte vector args/results follow fixed-signature AAPCS64 SIMD placement
and stack alignment. See [ISA Backends](./isa-backends.md).

## 2026-12-20: Sprint 864 AArch64 variadic HFA placement

Caller placement, the named-parameter prologue, `va_start`, and `va_arg`
share the same AAPCS64 HFA shape. See [ISA Backends](./isa-backends.md).

## 2026-12-20: Sprint 867 128-bit vector initializer lanes

Local GNU vector brace initialization now stores all 16 bytes of an
integer lane. See [Frontend and Types](./frontend-and-types.md).

## 2026-12-20: Sprint 869 virtual ctype declarations

The virtual ctype header declares `isblank` and `isascii` in both copies.
See [Build and Verification](./build-and-verification.md).

## 2026-12-20: Sprint 862 AArch32 narrowing stores preserve d15

Raw and text emission save and restore d15 around the s30 conversion. See
[ISA Backends](./isa-backends.md).

## 2026-12-20: Sprint 863 static aggregate null-base member offsets

The brace walker sends null-base member offsets in integer slots to the
constant evaluator instead of treating them as symbol addresses. See
[Frontend and Types](./frontend-and-types.md).

## 2026-12-20: Sprint 860 grouped static initializer delimiters

Callback-table null entries and scalar pointer differences now consume
their grouped delimiters before returning to the declaration parser.
See [Frontend and Types](./frontend-and-types.md).

## 2026-12-19: Sprint 857 nested-function context design

Design only: activation-bound nested-function contexts via a frame-resident
ctx object and a per-activation patched trampoline template, replacing the
single static ctx global shared by all activations. See
`docs/nested_function_contexts.md` and [ISA Backends](./isa-backends.md).

## 2026-12-19: Sprint 840 nested-cast/grouped address initializer scaling

Trailing +/- in static address initializers scales by the left operand's
type under nested casts and grouping, in brace and scalar paths, including
array members; grouped function-pointer slots relocate at pointer width;
ILP32 text data relocs are pointer-width and R_ARM_ABS32 embeds its addend
for the system linker. See [Frontend and Types](./frontend-and-types.md).

## 2026-12-19: Sprint 834 AArch32 _Complex float return lanes

_Complex float returns in s0/s1; variadic floating _Complex return is sret. See
[ISA Backends](./isa-backends.md).

## 2026-12-19: Sprint 831 brace-initializer parenthesized addresses

Cast/grouping parentheses around a brace-initializer address leaf now
emit a data reloc (PCRE2 `pcre2posix_test` fix). See
[Frontend and Types](./frontend-and-types.md).

## 2026-12-19: Sprint 793 x86-64 inline register cmova

Encode the register-only unsigned-above conditional move used by zstd, preserving existing text-assembler behavior. See [ISA Backends](./isa-backends.md).

## 2026-12-19: Sprint 789 preprocessor macro dump

Expose the active macro table with `-E -dM`; ordinary preprocessed text and the existing preprocessing API remain unchanged. See [Build and Verification](./build-and-verification.md).

## 2026-12-19: Sprint 788 preprocessor dependency forwarding

Route `-Wp,-MD,FILE` to the dependency tracker, using the source basename by default and keeping GCC target overrides. See [Build and Verification](./build-and-verification.md).

## 2026-12-19: Sprint 785 bundled POSIX limits

Select the sysroot `limits.h` when configured so POSIX code sees `SSIZE_MAX`; preserve the virtual fallback. See [Build and Verification](./build-and-verification.md).

## 2026-12-18: Sprint 777 RV64 fixed byte loops

Use ordinary aligned eight-byte loads/stores for proven full chunks on RV64. Keep untouched paths for overlap, unknown alignment, tails and runtime counts. See [Optimization Passes](./optimization-passes.md#loop-idiom-recognition-sprints-232-486-474-489-756).

## 2026-12-18: Sprint 769 FP to __int128 full range

FP→`__int128` conversion uses the zero_rt `zc_fp_bits_to_i128` helper at every conversion site; compound assignment with an FP RHS follows the usual arithmetic conversions. See [ISA Backends](./isa-backends.md).

## 2026-12-18: Sprint 764 riscv32 named long long placement

Named riscv32 `long long` arguments pack with no even-pair rule and may split a7/stack (caller, callee save, `va_start` accounting); anonymous variadic arguments keep even-pair placement. See [ISA Backends](./isa-backends.md).

## 2026-12-18: Sprint 762 link-mode-only a.out default

The Sprint 712 no-`-o` `a.out` default now applies only to link mode; `-c`/`-S` derived output names, `-E`/`--emit-zir` stdout, and `--run`/`--run-pe`/`--run-macho` no longer receive a synthetic `-o` (driver `c-multi`/`s-multi`/`dep-mmd-default`, new `link-no-o-aout`). See [Build and Verification](./build-and-verification.md).

## 2026-12-18: Sprint 760 RISC-V text _Float16 helper argument

Kind-0 fpslot helper arguments load from the recorded frame slot in the RISC-V text call emitter, matching the raw emitter; scalar `_Float16`/`__bf16` conversion no longer returns 0 in text mode. See [ISA Backends](./isa-backends.md).

## 2026-12-18: Sprint 756 AArch64 fixed byte loop idioms

Use paired raw/text structured byte-lane emission for proven whole-chunk fixed internal arrays; keep the existing overlap and bounds proofs and the ordinary path for incomplete chunks or dynamic sizes. See [Optimization Passes](./optimization-passes.md#loop-idiom-recognition-sprints-232-486-474-489-756).

## 2026-12-18: Sprint 749 sizeof long-double literal sizing

Type-of walker honors l/L literal suffix and usual arithmetic conversions; see `frontend-and-types.md`.

## 2026-12-18: Sprint 727 IR spec refresh

`docs/ir_text_format.md` audited against loader/printer/registry/backend: 702 JIT `--run`, 707 M3 noalias consumption, 710 typed lists, `!drop` validity and printer non-retention, hosted registry unchanged since 630 while internal opcodes grew 523→538 since 641. Docs only, no format or code change. See `ir-text-format.md`.

## 2026-12-18: Sprint 716 __int128 -> FP on 32-bit targets

Address-form __int128 value model on AArch32/RISC-V32 (wide32.c word helpers), correctly rounded conversion to float/double. Div/mod and by-value ABI on 32-bit remain residuals. Regression test/isa_qemu/105_ilp32_int128_fp.c.

## 2026-12-17: Sprint 710 typed lists (frontend)

`list[int]` in the Python frontend with PyList runtime, C+zir parity, ASan clean. No compiler changes.

## 2026-12-17: Sprint 707 M3 ownership/noalias

Param `!noalias` groups seed backend alias tagging; `ir_emit` fill-only + FP load/store tagging; frontend InOut groups after duplicate-inout borrowcheck fix. See `ir-text-format.md`.

## 2026-12-17: Sprint 706 compound-literal FP struct value

9-16B compound literals with an FP/SSE eightbyte are address-form like Sprint 158 call results; the GPR pair dropped the SSE unit (0.0 FP member, pointer-unit segfault, duplicated return unit). See `abi-sysv-x86_64.md`.

## 2026-12-17: Sprint 702 zir JIT gap

Single-input host `--run` of `.zir` via the loader+backend entry; multi-input/LTO/cross-target JIT refused. JIT reloc patching now resolves `is_rodata` globals to the text+rodata region (was data page, garbling zir rodata strings). See `ir-text-format.md`.

## 2026-12-17: Sprint 701 use bundled hosted headers

Verify time, environment, window-size ioctl, poll and stat declarations with the same linked musl that defines the ABI. No change to non-sysroot resolution.

## 2026-12-17: Sprint 700 adjust typedef function parameters

Handle callback parameters declared using function-type aliases by applying the C parameter adjustment before declaring parameter symbols or recording the prototype.

## 2026-12-17: Sprint 699 use bundled directory and signal headers

The relocated sysroot gate checks `alphasort` and `waitid` with the declarations from the linked musl runtime at `-O0` and `-O2`. No change to non-sysroot resolution.

## 2026-12-17: Sprint 698 keep subscripts inside sizeof operands

The type-only walker consumes subscripts after a grouped expression or direct function call. The regression checks both constant and function-body operands and verifies that the index/call does not run.

## 2026-12-17: Sprint 697 use the bundled pthread header

The sysroot fixture compiles, links and runs `pthread_attr_init` and `pthread_attr_destroy` without a consumer toolchain. The freestanding virtual header remains the default outside sysroot mode.

## 2026-12-17: Sprint 695 fix scorecard R1 baseline reporting

Read the current sparse `totals` schema; distinguish missing and invalid data from stored passing counts. Do not count recorded proof as a HEAD run.

## 2026-12-17: Sprint 694 refresh the architecture map

Document the shared C/ZIR backend, selected optimizer pipeline, shipped verifier and SIMD gates, and the 680/693 board distinction. No compiler, gate or workflow changes.
## 2026-12-17: Sprint 693 RISC-V FP mixed-width vectorization (Zvfhmin opt-in)

Float<->double widen/narrow loops vectorize on RV64 only behind `-mzvfhmin` / `-march=...+zvfhmin` (plain V, RV32 and SVE scalable FP mix stay refused). Scalable widen/narrow reuse `OP_RVV_VLE_WIDEN`/`OP_RVV_VSE_NARROW` with an esz=4 FP branch in both twins: ratio-preserving e64/m1 <-> e32/mf2 `vsetvli zero,zero` keeps vl, `vle32.v`/`vse32.v` through reserved v31, `vfwcvt.f.f.v`/`vfncvt.f.f.w`. `-march=` parsing is token-wise (the old substring `v` match enabled RVV for `rv64gc`). See `optimization-passes.md` and `isa-backends.md`.

## 2026-12-17: Sprint 692 refresh zero_rt

Separate full freestanding archives, bare-metal startup, bundled musl and host runtime. Document archive selection, installed math coverage, the AArch64 long-double limit and the AArch32/RV32 helper fixes.

## 2026-12-17: Sprint 690 compress the development roadmap

Separate the active claim, completed work and unpicked options. Move Stream 7 task IDs and the release/default criteria into an indexed OKF page, and flag the scorecard evidence gap without changing the gate.

## 2026-12-17: Sprint 689 ratchet the x86 runperf text ceilings

Set the nine x86-64 `-O2` CI ceilings from measured landed compiler output. Keep the original Sprint 467 recovery baseline, benchmark sources, checksums and all compiler code unchanged.

## 2026-12-17: Sprint 688 refresh current docs

Update README, the development plan and the OKF navigator, measured benchmark records and verification snapshot through Sprint 687. Separate native timings, guest instructions and functional gates. Develop 680 remains an open claim. Archive the stale dependency graph beside the retired scripts that referenced it.

## 2026-12-17: Sprint 687 guard and compact the x86 scalar string scan

Keep the closed scalar scanner's bound, separator, hash and word state in registers. Advance the cursor only after a positive-length guard; preserve one ordered byte read per iteration and full signed-int separator matching. Add an independent modulo and defined-signed oracle for both emitted paths.

## 2026-12-17: Sprint 686 compact the existing one-edge Fibonacci loop

Reuse the signed pre-frame leaf return for the proven loop. Keep the recurrence and ordinary SysV slow frame, stage the argument directly in EDI, and carry the nonnegative dword counter to the signed backedge. Test exact branch/call shape and the caller's registers and stack across signed leaf and recursive inputs.

## 2026-12-17: Sprint 685 compact the closed x86 scalar copy loop

Retain explicit forward overlap behavior and signed-count entry guard. Strength-reduce scaled addresses from the same index and use dword-only multiply/add when the proven loop stores the result without other consumers.

## 2026-12-17: Sprint 684 pair AArch64 struct loads only

Use the existing field-displacement proof to combine the adjacent x/y loads in one non-writeback AArch64 LDP. Retain exact stores and arithmetic; verify signed and wrapping unsigned data with hardware alignment checks and 8-byte-only alignment.

## 2026-12-17: Sprint 683 omit exact adjacent spill reloads

Record the generic full-register spill at emission and skip a physically redundant next same-slot reload in the shared LP64 predicate. Keep compiler spill stores and refuse oversized displacements, additional scratch sources, boundaries, ordinary memory and special-width paths. Add a high-register-pressure scalar run with a defined unsigned result oracle.

## 2026-12-17: Sprint 682 four AArch64 matmul columns

Reuse the exact closed-nest matcher and guarded tail dispatch for a four-column AArch64 NEON tile. Two noncontracted accumulators share one broadcast with existing 8-byte-element LD1/ST1 accesses. Check alignment traps in system-mode QEMU and use an independent scalar FP oracle across all tails and both emitters. Other targets, unsafe-state fallback, benchmark input and size ceilings are unchanged.

## 2026-12-17: Sprint 681 four x86 matmul columns
- Share the A broadcast and loop control between two ordered SSE2 output pairs, retaining the pair and scalar tails and the MXCSR scalar route. The driver checks 4–11 columns through both emitters, including exact output bits, FP flags and the SIGFPE store cutoff for each column.

## 2026-12-17: Sprint 679 LP64 scalar struct update loop
- Prove the loop and layout before selecting shared scalar cursor lowering. Only the proven loop enables the late fixed-field address fold. Regression checks preserve signed and wrapping forms, zero trips, and declined neighbors.

## 2026-12-17: Sprint 678 copy AArch32 local VFP aggregate arguments
- Supply the storage address for multiword homogeneous local struct arguments in fixed calls, not their generic identifier value bits. Both emitters share the fix; the rest of the ABI is unchanged.

## 2026-12-17: Sprint 677 share AArch64 and RV64 struct element addresses
- Reuse the existing private-base, unchanged-index and closed conditional proof for both target backends. Allow only the exact RV64 spill/forwarded copy pair, preserving field order, type widths, and declined neighbors.

## 2026-12-17: Sprint 676 align raw AArch64 call staging
- Reserve the aligned outgoing stack area before saving any ABI slots, and make parallel register moves via a separate aligned snapshot block. Keep 8-byte stack argument spacing and the GNU path unchanged.

## 2026-12-17: Sprint 675 guarded AArch64 matmul pairs
- Pack adjacent binary64 outputs with structured element loads/stores, independent ascending multiply/add and a scalar tail. Read FPCR once and use the full scalar path on any trap-enable or alternative FP mode. Test both emitters and leave other ISAs unchanged.

## 2026-12-17: Sprint 674 AArch64 scalar matmul pointers
- Reuse the complete static-shape proof and scalar lowering on AArch64. Carry both input pointers through the dot with one backedge, preserving scalar binary64 operation and result-store order. x86 packing and other ISA behavior stay unchanged.

## 2026-12-17: Sprint 662 loop one scalar Fibonacci edge
- Match the complete typed signed recurrence before lowering, preserve the `n-1` direct call and accumulate while stepping `n-2`. Other bodies and unsafe link or instrumentation modes keep normal lowering.

## 2026-12-17: Sprint 661 AVX-512 IFMA low-half intrinsic
- Added the opt-in unmasked 512-bit low-half multiply-accumulate, with an appended internal IR opcode, paired EVEX emitters, and a native eight-lane oracle. No masked, high-half, or VL APIs.

## 2026-12-17: Sprint 660 physical scalar member load widths
- Plain narrow integer member reads now load their actual storage width before the existing value extension. Keep the bit-field and other special cases; admit the corrected 32-bit load in the existing x86 struct address reuse shape without removing or moving a memory operation.

## 2026-12-17: Sprint 659 scalar struct element addresses
- Reuse one element pointer within the proven hot block, reducing duplicate 24-byte scaling without changing memory access widths/order, scalar values, or the conditional path.

## 2026-12-16: Sprint 658 scalar copy invariant arguments
- Kept four proven private copy_loop arguments in caller-saved registers after the existing closed copy/counter match. Both scaled element operations, arithmetic widths and control flow remain intact.

## 2026-12-17: Sprint 654 runperf ceiling follow-up
- Accept the measured 9-byte `fib_calls` text growth of the recursive base-case fast path. Only this x86-64 `-O2` CI ceiling changes (314 to 323); checksum checks, other ceilings and the historical baseline remain intact.

## 2026-12-16: Sprint 654 recursive scalar base case
- Added a proven frameless early return for the signed base edge of a narrow two-self-call shape on x86-64 SysV. The framed slow path, call structure and other targets are unchanged.

## 2026-12-16: Sprint 656 mixed-width ILP32 integer ternary
- Both selected operands now define the full 64-bit join value, with source-signedness extension shared with constant-condition lowering. Cross-corpus regression covers both arm orders and the narrow high bit.

## 2026-12-16: Sprint 653 scalar copy runtime-bound counter
- Reuse the closed scalar copy match and require a zero preheader initialization, signed runtime bound and sole +1 latch update. Drop the redundant header sign extension and latch copy chain only for allocated, unspilled operands.

## 2026-12-16: Sprint 650 scalar copy scaled addresses
- Keep the scalar loop and replace only the allocated, sole-use shift/add address chains with scale-four MOVL operands when both addresses qualify. Cover raw/text encoding, pressure fallback, overlap in both directions, and nonpositive counts.

## 2026-12-16: Sprint 651 AArch32 signed minimum compare
- Select the same direct CMP in raw and GNU assembly for `INT32_MIN`. Ordinary negative immediates still use CMN. Execution regression exercises a specialized constant-bound branch.

## 2026-12-16: Sprint 649 scalar matmul A scaled load
- Join the existing dot-product and counted-loop proofs to use one scale-eight A load, leaving the original chain as the fallback. Both raw and text paths select the same address.

## 2026-12-16: Sprint 648 in-range loop-counter cleanup
- Mark a proven counted loop's compare and increment sign-extends before allocation; finalize after allocation only when the counter holds a register, the compare is fused, and the increment temp dies at the copy-back. Fallback keeps the original chain.

## 2026-12-16: Sprint 647 indexed scalar matmul B load
- Replace only the existing B byte-offset add and plain scalar double load with a base-plus-index load after allocation proves the operands fit. Retain the old pair for spills, unsuitable registers, extra address uses or flags consumers.

## 2026-12-16: Sprint 645 scalar matmul column base
- Precompute the second load's static double column base when it complements an already proven row load. Add the base to the dead scaled-row offset and keep a plain load. Cover rectangular products, zero-trip, varying columns, side entry and register pressure.

## 2026-12-16: Sprint 643 loop-peel counter identity
- Reject packed scratch reloads and unproven advances before peeling. The nested-loop regression now sums each row once at O3; direct IR checks verify that proven register-carried +1 loops still peel with the existing initial trip check.

## 2026-12-16: Sprint 642 scalar matmul row base
- Hoist a proven static double array row base into an inner loop preheader on x86-64 at O2/O3. Match the same-block address chain and leave memory, floating-point and loop behavior in place. Cover an executing row load, an empty inner trip, side entry, varying row indexes and register pressure.

## 2026-12-16: Sprint 632 static PIE with no relocations
- The linker selects a startup branch that skips the empty relocation table, then restores RX protection before calling `main`. The own-linker gate verifies empty and non-empty no-runtime images.

## 2026-12-16: Sprint 629 RV32 symbolic data relocation width
- Emit one 32-bit word per symbolic pointer relocation in RV32 text output. Keep offsets, following bytes, raw ELF and label-difference widths as before.

## 2026-12-16: Sprint 628 freestanding RV32 smoke link
- The generated CI RV32 wrapper dispatches explicit `-nostdlib` requests directly to its GNU driver in ELF32 mode, while retaining the normal musl C/CRT link path. This lets the existing startup guard run unchanged.

## 2026-12-16: Sprint 627 scoped ILP32 apt sources
- Use only the Ubuntu source configuration for the ILP32 runner's dependency install. This keeps package-signature checks and the existing dependency set, while avoiding unrelated third-party feed failures.

## 2026-12-16: Sprint 626 QEMU guest preflight
- Before either cross differential sweep, run a freestanding assembly guest through the selected emulator and CPU configuration. Abort on a failed marker or exit status; preserve genuine guest return codes and the existing differential baselines.

## 2026-12-16: Sprint 623 offline package NEON consumer
- Stage only a static QEMU from the runner. The pinned Python consumer needs no package install or network, runs unprivileged, and keeps the complete installed-package checks.

## 2026-12-16: Sprint 621 ILP32 function pointer member layout
- Use target pointer width for parenthesized function pointer members, including arrays, while preserving the pointer-to-array path. Compare sizes, alignment and offsets, then call through initialized pointers across GCC/ZeroCC translation units.

## 2026-12-16: Sprint 622 fixed-width diamond masks
- Refuse constant-only diamond arms unless proven zero, and require a vectorizable load-fed operand for negate. Preserve supported Sprint 616 splats. Cover the signed-mask loop and the original GNU NEON interop failure.

## 2026-12-16: Sprint 620 AArch32 text function pointer relocations
- Emit `.long` for file-scope function-symbol references on AArch32, consuming only the four bytes occupied by the raw ELF `R_ARM_ABS32` relocation. Test external and TU-local targets through GNU as and GCC.

## 2026-12-16 - Sprint 618 AArch32 binary16 receive payload
- Scalar initialization and simple assignment preserve the original half bits instead of narrowing the paired double-model value again. Covered in `test/abi_interop/aarch32/fp16_receive_payload/`.

## 2026-12-15 — Sprint 601 non-x86 constant splats
- allow_const_splat keys on fixed-width, not x86-64; NEON/RISC-V64 in-body-constant loops vectorize. Regression `test/isa_qemu/76_vec_const_splat.c`.

## 2026-12-15 — Sprint 599 vectorizer -O2 enablement
- auto_vectorize/SLP/promote_locals_late at -O2, promote_locals O1-only; cheap cost guard (known trip >= two vector widths at -O2). Regression `test/isa_qemu/75_vec_o2_enablement.c`. Exhausts develop 580-599 block.

This file tracks sequential updates to the [ZeroCC OKF Knowledge Graph](./index.md).

## 2026-12-16: Sprint 617 loop-peel counter proof
- Reject scratch step destinations that do not match the header comparison, preserving the scalar initialization that RV32 `-O3` previously skipped in the 77 and 78 fixtures.

## 2026-12-16: Sprint 614 documentation refresh
- Repair the in-flight table, document the five supported ELF targets and current linker gate, and sync live IR and README references with the 520-opcode registry.

## 2026-12-16: Sprint 615 Markdown-only push CI
- Main-branch push CI ignores changes confined to `.md` paths. Mixed pushes, pull requests, nightly and release triggers keep their existing behavior.

## 2026-12-16: Sprint 613 x86-64 byte-copy idiom priority
- Defer large zero-based fixed-trip byte copies of distinct internal arrays to the existing loop idiom pass. Keep the exact `rep movsb` shape gate and check that Sprint 603's fixed and runtime-bound vectorization paths still lower to SIMD.

## 2026-12-16: Sprint 612 AArch32 variadic floating returns
- Move plain `float` and `double` variadic results between core registers and the internal FP value model at AArch32 call and return boundaries. Split-TU GCC controls cover direct and indirect calls, fixed VFP results and integer results.

## 2026-12-16: Sprint 611 AArch32 variadic named float/double
- Route plain named float/double parameters of variadic signatures through the base-PCS GP/stack stream in direct and indirect calls. Mirror widths and alignment in parameter saves and `va_start`. Existing fixed-prototype VFP, binary16 placement and floating return behavior are unchanged.

## 2026-12-16: Sprint 610 SVE 32-bit while emulation
- Up-counting W-operand `svwhilelt`/`svwhilele` now truncate each emulated increment to 32 bits, interpret it with the selected signedness, and stop after the first failed comparison. With an inclusive maximum bound, the comparison never fails, even after wrap. Signed and unsigned boundary controls run against GCC at `-O0` and native SVE; 64-bit and descending forms are unchanged.

## 2026-12-16: Sprint 609 SVE emulated floating min/max reduction
- Emulate f32/f64 FMINV/FMAXV using native adjacent-pair order and raw bits: signaling NaNs take priority within a pair and are quieted, quiet payloads are preserved, and `-0` sorts below `+0`. Masked lanes use the infinity identity. This covers returned bits under default FP controls, not host FP exception flags or non-default FPCR modes. Native SVE is unchanged.

## 2026-12-16: Sprint 608 recognize Linux AVX-512 FP16 flag
- The ABI interop runner accepts both spellings of the exact FP16 CPU token. The `s21_float16` scenario now executes on Linux FP16-capable hosts without changing the skip for unsupported hosts. Runner only.

## 2026-12-16: Sprint 607 RV32 compound literal arguments
- Read the second argument word of a 5-8 byte compound literal from the backing object after initialization. Partial tails load only their object bytes, and the initializer runs once. Existing argument slot placement is unchanged.

## 2026-12-16: Sprint 605 fuzz VLA initialization
- Emit zero stores to each VLA element before any random initializer can read it, matching the model. Regression checks seed 20261216107, whose first random initializer reads `va1[3]`. The random expressions and expected output are unchanged.

## 2026-12-16: Sprint 604 RV32 small aggregate pass-through
- Gate frameless parameter promotion on the RV32 one-GPR aggregate size limit. The existing frame path preserves both words of a 5-8 byte aggregate. Mixed GCC regression covers the two-word pass-through, its five-byte lower edge, and a one-word control. RV32 struct replay seed 20261216000 passes all 40 cases.

## 2026-12-15 — Sprint 600 AArch32 variadic binary16 base-PCS placement
- Variadic calls route `_Float16`/`__bf16` arguments through the core register/stack word stream (caller marshalling, named-parameter save and the va_start mirror), `va_arg` reads the half's low 2 bytes of its word slot on the ARM32 layout, and variadic `_Float16`/`__bf16` results travel in r0 on both sides of the call. Fixed prototypes keep S-lane placement. Regression `test/abi_interop/aarch32/fp16_variadic/`.
## 2026-12-15 — Sprint 602 AArch32 r9 callee-save
- AArch32 target traits add r9 to the initial used-callee-saved mask (previously r8 and r10 only), so functions whose emitters allocate r9 as the second scratch GPR save and restore it; r9's frame slot 28 and its reserve were already in place, and both the asm and MC emitters honor the mask. A caller's r9 (AAPCS v6) now survives va_list reloads, large-displacement halfword addressing and 128-bit high-word scratch. Regression `test/abi_interop/aarch32/r9_save/`.

## 2026-12-15 — Sprint 597 runtime-bound vectorization cross-ISA
- Runtime-trip-count fixed-width vectorization ungated from x86-64 to every SIMD target (AArch64 NEON / RISC-V64 default loops were scalar); nonnegative constant init and `<=` bounds accepted with exact negative-trip handling; runtime mask uses final emitted width. Audit remainders recorded in optimization-passes.md (stencil offsets, single-load, mixed widths, non-x86 splats, -O2 promotion ordering, SLP latent hazards). Regression `test/isa_qemu/74_vec_runtime_bound.c`.

## 2026-12-15: Sprint 595 reduction operand reaching definitions
- `detect_loop_reduction` checks that the indexed load reaches the add operand directly or through one supported forwarding instruction. A reused temp is not proof of data flow. The existing vec256 and vec512 ABI fixtures exercise the weighted sums at `-O3`.

## 2026-12-15: Sprint 594 ABI interop reference driver
- The explicit `--gcc` reference driver now compiles every GCC object and links every control and mixed executable. Fixture selection and skip policy are unchanged.

## 2026-12-15 — Sprint 581 generic atomic builtin vs libatomic prototype
- Semantic argument-count validation skips the four GCC generic atomic builtin names when a TU defines the libatomic runtime entry points of the same names (579 isa_qemu fixture build-failed all ISAs in CI). Regression `test/jit/atomic_generic_libatomic_stub.c`.

## 2026-12-15 — Sprint 579 plain atomic complex load/store
- Plain `_Atomic _Complex` reads snapshot and plain assignment stores whole through CAS128/lock-pool (574 remainder closed); generic `__atomic_*_n`/CAS forms on 16/32-byte complex pointees route whole-object instead of width-4 garbage; semantic result typing for load/exchange/fetch. Regressions `test/jit/atomic_complex_plain_load_store.c`, `test/isa_qemu/70_atomic_complex128.c`.

## 2026-12-15 — Sprint 579 aggregate nested captures by-reference
- Struct/array/complex/vector/int128 captures pass the enclosing object address (was by-value three-way marshalling disagreement, segfault); mirror member/whole-value paths and SROA exclusion. Regressions `test/jit/nested_struct_capture.c`, `test/isa_qemu/15_nested_tramp.c`.

## 2026-12-15 — Sprint 579 complex member brace-init
- Local aggregate-init complex leaf element size derives from member/object size when no base type is carried (`_Complex float` member was stored at double stride). Regression `test/jit/complex_member_brace_init.c`.

## 2026-10-15 — Initial OKF v0.2 Bundle Creation & Sprint 17 (`sret` + Function Pointers)
- **Initialized OKF Bundle (`docs/okf/`)**:
  - Created [index.md](./index.md) as the root navigator for AI coding agents.
  - Created single-concept nodes covering the full compiler architecture:
    - [architecture-pipeline.md](./architecture-pipeline.md)
    - [frontend-and-types.md](./frontend-and-types.md)
    - [ir-and-regalloc.md](./ir-and-regalloc.md)
    - [optimization-passes.md](./optimization-passes.md)
    - [abi-sysv-x86_64.md](./abi-sysv-x86_64.md)
    - [isa-backends.md](./isa-backends.md)
    - [build-and-verification.md](./build-and-verification.md)
- **Recorded Sprint 17 System V AMD64 `sret` Invariants**:
  - Documented hidden return pointer (`%rdi`) handling for structs `>16` bytes across direct calls, member access on call expressions, struct reassignment, tail returns, and indirect function pointer calls (`Task 4.3`).
  - Documented size-aware tail chunk copy (`32`/`16`/`8`-bit load/store) to prevent stack clobbering on non-multiple-of-8 structs (such as 20-byte structs).
  - Documented `tools/okf.py` for validating YAML frontmatter, relative markdown graph links, ranked search, and portable skill setup.

## 2026-10-16 — Updated `isa-backends.md`
- Documented Multi-ISA sret (AArch64 x8 and RISC-V a0) calling conventions and codegen

## 2026-10-16 — Updated `isa-backends.md`
- Multi-ISA SIMD vector emission across x86-64 SSE, AArch64 NEON, and RISC-V RVV

## 2026-10-16 — Updated `optimization-passes.md`
- Auto-vectorization pass safety invariants and loop transformation across ISAs

## 2026-10-16 — Updated `build-and-verification.md`
- Multi-ISA sret cross-verification across x86-64, AArch64, and RISC-V under QEMU

## 2026-10-16 — Updated `optimization-passes.md`
- Expand auto-vectorization pass to support packed 64-bit double precision SIMD loops (OP_VADDPD, OP_VSUBPD, OP_VMULPD, OP_VDIVPD, vec_width=2) across x86-64, AArch64, and RISC-V.

## 2026-10-16 — Updated `optimization-passes.md`
- Add backend peephole optimization: eliminate redundant register self-moves in AOT assembly and JIT machine code, and suppress synthetic OP_NOP assembly comments.

## 2026-10-16 — Updated `frontend-and-types.md`
- Recorded Known Defect: 2-D/3-D array declarations silently miscompiled (parser single-bracket + NODE_INDEX missing pointer decay); plan in docs/MULTIDIM_VLA_PLAN.md

## 2026-10-16 — Updated `optimization-passes.md`
- Implement 32-bit packed integer SIMD auto-vectorization across x86-64 SSE2/SSE4.1, AArch64 NEON, and RISC-V RVV 1.0

## 2026-10-17 — Updated `frontend-and-types.md`
- Multi-dimensional arrays and matrix VLAs (Phase 0 and Phase 1) fully supported

## 2026-10-17 — Updated `frontend-and-types.md`
- Implement C11 core keywords (_Alignas, _Alignof, anonymous structs/unions, _Generic), C11 <threads.h> & atomics, and global variable value load/assignment/ELF object linkage

## 2026-10-17 — Updated `optimization-passes.md`
- Add LICM call-spanning safety invariant to prevent hoisting constants across loops with function calls

## 2026-10-17 — Updated `build-and-verification.md`
- Update build-and-verification guide with 140-test suite, C11/VLA verifiers, and curated tools/ vs tools/archive/ layout

## 2026-10-17 — Updated `index.md`
- List C11 and VLA verifier suites in root OKF index

## 2026-10-17 — Updated `frontend-and-types.md`
- Unify ZeroCCType and TypeInfo construction and AST type queries via canonical type_info.h bridge

## 2026-10-17 — Updated `architecture-pipeline.md`
- Convert ast_lowering.c, ast_lowering_stmt.c, ast_lowering_expr.c, ast_lowering_mc.c, asm_emitter.c, and opt_pass.c from unity-included .c files into standalone .o translation units

## 2026-10-17 — Updated `architecture-pipeline.md`
- Split src/zero_cc/parser/ into parser/ (AST construction), ir/ (IR, lowering, regalloc, codegen), and opt/ (optimization passes)

## 2026-10-17 — Updated `ir-and-regalloc.md`
- Mirror scratch-register spill reload/store in asm_emitter.c, enforce callee-saved-only allocation for spans_call intervals, and emit callee-save stores in emit_prologue_mc

## 2026-10-17 — Updated `ir-and-regalloc.md`
- Unified register allocator spill/reload across JIT/AOT and enabled prologue callee-saved register stores (OP_CALLEE_SAVE_STORES)

## 2026-10-17 — Updated `frontend-and-types.md`
- Verified standalone C99/C11 compilation across 29/29 test files: multi-level pointers, opaque struct typedefs, struct array members, nested brace initializers, multi-declarator extern, and arbitrary va_arg types

## 2026-10-17 — Updated `global-data-relocs.md`
- Add global variables & data reloc concept page: file-scope initializers, ZeroCCDataReloc (JIT patch + AOT .rela.<sec>), ELF writer multi-section reloc support

## 2026-10-17 — Updated `frontend-and-types.md`
- Document float/double struct member tags, NODE_MEMBER s.str/aux union aliasing gotcha, goto/label/switch implementation (CMP/COND_SET/JNE dispatch, break via label_patcher)

## 2026-10-17 — Updated `isa-backends.md`
- Document OP_JE/OP_JNE jump-if-zero/nonzero semantics and JIT global data reloc patching

## 2026-10-17 — Updated `scalar-float-x86.md`
- Added scalar-float-x86 page: double-width FP model, VLOADSS/SD emitters, XMM/VEC classing, WSL2 128-bit RX-read GPF workaround

## 2026-10-17 — Updated `frontend-and-types.md`
- Sprint 22: signedness tags end-to-end, narrow-int width extension at value boundaries, both param parser paths

## 2026-10-17 — Updated `isa-backends.md`
- Sprint 22: OP_SEXT/ZEXT emitters all ISAs, x86 byte-register ModRM trap (verified against GNU as), GAS syntax limits

## 2026-10-18 — Updated `ir-and-regalloc.md`
- C2a: temp-id exhaustion guard (silent miscompilation -> clean diagnostic); temp-id space documented; C2b (16-bit widening) pending

## 2026-10-18 — Updated `ir-and-regalloc.md`
- C2b: temp ids widened to 16-bit (TEMP_NONE=0xFFFF sentinel), LRA 256-cap removed, base-register markers moved to TEMP_NONE, OP_CALL side table is sole arg source

## 2026-10-18 — Updated `frontend-and-types.md`
- Resolve C5 multi-segment member chains through pointer members and width-safe pointer deref stores

## 2026-10-18 — Updated `scalar-float-x86.md`
- Resolve C6 scalar float stack load/store (OP_FLOAD/OP_FSTORE) and FP call arg emission in AOT -S path across x86-64, AArch64, and RISC-V

## 2026-10-18 — Updated `architecture-pipeline.md`
- Resolve H2: ensure compiler diagnostics and syntax errors halt compilation cleanly across JIT and AOT modes

## 2026-10-18 — Updated `frontend-and-types.md`
- Enforce 127-char identifier limit with clean fatal diagnostic (M1 resolved)

## 2026-10-18 — Updated `architecture-pipeline.md`
- Resolve H1: raise stack limit to 64MB and guard expression recursion depth with clean diagnostic

## 2026-10-18 — Updated `isa-backends.md`
- Add OP_CVTSI2SD/OP_CVTTSD2SI asm emission and -S .data section emission across ISAs

## 2026-10-18 — Updated `ir-and-regalloc.md`
- C8 invariants: materialized FP call returns, XMM spans_call forced spill, no-steal-from-spilled guards, class-aware FP spill scratch (fp_scratch_reg1/2 = 15/14), XMM-VEC pool cross-marking

## 2026-10-18 — Updated `optimization-passes.md`
- C11 invariant: auto_vectorize rejects loops whose body contains OP_CALL/OP_CALL_INDIRECT/OP_RET (has_call guard); documented residuals (mid-body branches, increment-rewrite breadth)

## 2026-10-18 — Updated `scalar-float-x86.md`
- Sprint 30: -S float parity (VLOADSS/VSTORESS width, 3-operand FP, ucomisd compares, CMP_ZERO); C12 ucomisd flag mapping; C13 REX-before-prefix invariant

## 2026-10-19 — Updated `frontend-and-types.md`
- Replace Scope TPHT with dynamically resizing separate-chaining hash table, eliminating scope symbol limits

## 2026-10-19 — Updated `ir-and-regalloc.md`
- Document spill philosophy: linear-scan speed vs graph-coloring trade-offs, scratch registers, and mem2reg division of labor

## 2026-10-19 — Updated `optimization-passes.md`
- Document mem2reg loop stack traffic impact and cross-block optimization roadmap

## 2026-10-19 — Updated `optimization-passes.md`
- Document cross-block mem2reg implementation and LICM invariant stack load hoisting

## 2026-10-19 — Updated `optimization-passes.md`
- feat(opt): small function inlining at -O2/-O3 and LICM multi-def safety invariant

## 2026-10-19 — Updated `ir-and-regalloc.md`
- docs(ir): record IR limitations and CFG-first decision (Sprint 35 plan)

## 2026-10-19 — Updated `optimization-passes.md`
- docs(opt): correct stale vectorizer residuals, document -O levels, record Sprint 33 regressions

## 2026-10-19 — Updated `optimization-passes.md`
- Sprint 35 Phase 0: resolved Sprint 33 regressions - LICM shared-header union emission + in-loop source-def invariant, DCE fixpoint liveness, mem2reg conservative slot audit & full post-loop forwarding; make test-opt 87/87

## 2026-10-19 — Updated `build-and-verification.md`
- Documented make test-opt / tools/opt_sweep.py as the mandatory optimizer regression gate

## 2026-10-19 — Updated `isa-backends.md`
- Documented x86 ModRM source/destination placement invariants (setcc dest in r/m; cross-register extend src in r/m) from Sprint 35 Phase 0 fixes

## 2026-10-19 — Updated `ir-and-regalloc.md`
- Corrected opcode count 51 -> 127

## 2026-10-19 — Updated `optimization-passes.md`
- Added loop entry-cleanness guard note (goto_into_loop.c regression test); sweep count 88/88

## 2026-10-20 — Updated `optimization-passes.md`
- Sprint 35 Phase 1: inlining audit - four miscompile classes found (FP signatures, body locals, labels/goto, &param); conservative candidate filters added; 17-test differential battery in corpus

## 2026-10-20 — Updated `ir-and-regalloc.md`
- Sprint 35 Phase 2: CFG layer (opt/cfg.{h,c}) - basic blocks, pred/succ, reachability, backedge loops; versioned lazy cache; -dump-cfg; cfg_verifier.py cross-check

## 2026-10-20 — Updated `build-and-verification.md`
- Sprint 35 Phase 2: add cfg_verifier.py gate and -dump-cfg examples; sweep corpus now 105 tests

## 2026-10-20 — Updated `optimization-passes.md`
- Sprint 35 Phase 3: LICM/mem2reg/vectorizer migrated onto the CFG; vectorizer revived with verified-constant-loop-bound prerequisite

## 2026-10-20 — Updated `ir-and-regalloc.md`
- Sprint 35 Phase 3: pass migration complete; no private loop re-derivations remain in LICM/mem2reg/vectorizer

## 2026-10-20 — Updated `perf-measurements.md`
- Sprint 35 Phase 4: measured per-pass optimizer costs (CFG migration = no regression, 7-10% faster at O2/O3); retracted the 78x JIT-vs-GCC claim with re-measured matrix; recorded 3 fixed 16-bit temp-id OOB bugs (GVN/vectorizer/LICM).

## 2026-10-20 — Updated `ir-and-regalloc.md`
- Sprint 35 Phase 4: retracted 78x JIT claim, linked perf-measurements.md.

## 2026-10-20 — Updated `perf-measurements.md`
- Sprint 36: mem2reg loop promotion restructured to one accumulating scan per loop (O(loops x |IR|)); 1088->3.2ms @O1, 3374->13.8ms @O2 on synth_large.c; -O1 dump-ir byte-identical; GVN is the new dominant pass.

## 2026-10-20 — Updated `frontend-and-types.md`
- Sprint 37: block-scope static locals (data-section allocation + per-call stack mirror; constant-literal init patched at parse time)

## 2026-10-20 — Updated `ir-and-regalloc.md`
- Sprint 37: epilogue hazard note - allocator temps may map onto the return register after return materialization; shield VREG_0 through the frame

## 2026-10-20 — Updated `optimization-passes.md`
- Sprint 38: GVN generation-stamped canonical table (O(1) block reset); corrected pass description

## 2026-10-20 — Updated `perf-measurements.md`
- Sprint 38: GVN resolved (200ms -> 2.3ms); next hotspot LICM

## 2026-10-20 — Updated `optimization-passes.md`
- Sprint 39: branchless conditional select pass (-O3, CFG predecessor checks, -S-safe mask opcodes) + copy_prop generic definition-invalidation fix; known-issues section (FP ternary, 64-bit literals, -S emitter gaps)

## 2026-10-20 — Updated `frontend-and-types.md`
- Sprint 40: array param adjustment, N-D/struct initializer leaf placement, multi-declarator arrays, multiple VLAs, FP conditional expressions, hex literal classification

## 2026-10-20 — Updated `isa-backends.md`
- Sprint 40: -S in-place ALU opcode emitters (ADD_IMM/SUB_IMM/INC/DEC/NOT/LNOT) on all three backends

## 2026-10-20 — Updated `optimization-passes.md`
- Sprint 40: all three Sprint 39 known issues resolved (FP ternary, 64-bit hex literals, -S emitters)

## 2026-10-20 — Updated `global-data-relocs.md`
- Sprint 41: block-scope static locals complete (unsized-array up-front sizing, mirror-direction fix, pointer-to-string initializers via ZeroCCDataReloc), const-eval casts, and stdarg.h va_* -> __builtin_va_* fix

## 2026-10-20 — Updated `build-and-verification.md`
- Documented the stale-build guard (zero_cc_ast_node_size vs sizeof(ZeroCCASTNode) layout check in main.c) and its full-rebuild requirement; added the missing parser.h prototype that silenced the implicit-declaration warning

## 2026-10-20 — Updated `isa-backends.md`
- Sprint 41: documented vtable signature conformance (RISC-V load/store/lea_rip now match their ZeroCCISABackend slots; a mismatch reads garbage for the extra params)

## 2026-10-20 — Updated `build-and-verification.md`
- Sprint 41: noted pre-existing AArch64 sret --target-all failure (sxtw xD,xD source must be a W register); riscv64 + x86-64 pass

## 2026-10-20 — Updated `build-and-verification.md`
- Sprint 41: AArch64 --target-all sxtw bug FIXED (aarch64_asm.c emit_extend_asm now emits x<dst>,w<src> for width-4); noted the separate broken aarch64 binary path (emit_extend encodings + -mabi=lp64d link)

## 2026-10-20 — Updated `build-and-verification.md`
- Sprint 41: aarch64/riscv -o and -c now route through the text emitter + system cross toolchain (raw binary emitter incomplete); cross-target links use -static + -mabi=lp64

## 2026-10-20 — Updated `isa-backends.md`
- Sprint 41: documented cross-target (aarch64/riscv) -o/-c text routing + the incomplete raw binary emitter

## 2026-10-20 — Updated `ir-and-regalloc.md`
- Sprint 41: documented &&/|| straight-line lowering (TK_LOGAND/TK_LOGOR now lower to CMP_ZERO+COND_SET + AND/OR; was default-arm left-operand-only)

## 2026-10-20 — Updated `optimization-passes.md`
- Sprint 41: inliner now rejects value-param writes (zero_cc_ast_assigns_to_param); param writes were dropped during inlining

## 2026-10-20 — Updated `isa-backends.md`
- Sprint 41: OP_CMP_ZERO is ISA-specific in -S (x86 testq / aarch64 cmp r,#0 / riscv mv t0,r); was x86-hardcoded

## 2026-10-20 — Updated `build-and-verification.md`
- Sprint 41: make test-isa-qemu raw-emitter QEMU differential gate + QEMU/cross-gcc dependency

## 2026-10-20 — Updated `isa-backends.md`
- Sprint 41: measured raw-emitter state under QEMU (x86-64 11/11, aarch64 1/11, riscv64/32 0/11) via ZC_RAW_AOT

## 2026-10-21 — Updated `isa-backends.md`
- Document RISC-V raw emitter B/J/S immediate fixes, ELF HI20/LO12 relocation pairs, and comparison live-range tracking

## 2026-10-21 — Updated `build-and-verification.md`
- Document T1 (riscv_enc_check), T2 (reloc_pair_check), and T3 (vtable_check) verification tools

## 2026-10-21 — Updated `isa-backends.md`
- Document raw-emitter verification tools and riscv32 130 active NULL vtable slots finding

## 2026-10-21 — Updated `isa-backends.md`
- Fixed three RISC-V raw-emitter root causes: (1) internal call jal patching at codegen time instead of bare R_RISCV_CALL relocation; (2) RV64 prologue/leave/push/pop/store use sd/ld (f3=3) instead of sw/lw (f3=2); (3) completed RV32 backend vtable wiring all 144 slots using shared RV64 implementations and NULL for vector ops. RV64 text path verified (10_retcode.c returns 79). Remaining RAW emitter issues: startup code hangs (_dl_start→abort), rodata relocations, RV32 asm emitters need 32-bit variants.

## 2026-10-21 — Updated `isa-backends.md`
- Fixed RAW AOT startup for RISC-V: added custom _start code in elf_emitter.h that sets up stack, calls main via jal, and exits via sys_exit (a7=93). Bypasses system linker for ZC_RAW_AOT=1 by adding compile_and_emit_exe path in main.c. Core fixes: (1) internal call jal patching at codegen time; (2) RV64 prologue/leave sd/ld (f3=3); (3) RV32 vtable completion (144 slots). Verified: make test (142/142), make test-opt (106/106), sret_verifier (6/6), RV64 text path (10_retcode.c=79).

## 2026-10-22 — Updated `isa-backends.md`
- Document RISC-V 64 raw AOT execution fixes (slli f3=1, param_save_int -slot(s0), ld f3=3, 10_retcode/11_retstruct passing under QEMU)

## 2026-10-22 — Updated `isa-backends.md`
- Complete RISC-V 64 raw AOT binary emitter and fix psABI relocations (11/11 passing under QEMU)

## 2026-10-22 — Updated `build-and-verification.md`
- Update measured state for raw emitter QEMU gate: riscv64 11/11 passing

## 2026-10-22 — Updated `isa-backends.md`
- Achieve 44/44 green cross-ISA QEMU gate: complete AArch64 and RISC-V 32 raw AOT emitters

## 2026-10-22 — Updated `build-and-verification.md`
- Update cross-ISA raw emitter QEMU gate status to 44/44 green across all 4 target ISAs

## 2026-10-22 — Updated `isa-backends.md`
- Document RAW binary AOT emission default for all 4 ISAs and ZC_TEXT_AOT escape hatch

## 2026-10-22 — Updated `build-and-verification.md`
- Document RAW binary AOT default and cross-ISA QEMU verification instructions

## 2026-10-22 — Updated `frontend-and-types.md`
- Document C23 typeof/typeof_unqual, {} empty initializers, and __STDC_NO_COMPLEX__

## 2026-10-22 — Updated `optimization-passes.md`
- Document LICM fixed-register protection invariant and mem2reg redefinition slot invalidation

## 2026-10-22 — Updated `frontend-and-types.md`
- Preprocessor include-path conformance (Sprint 42): main-file-dir quoted include resolution (C99 6.10.2p2) via zero_cc_preprocess_ext2, missing-include hard error with gcc-style diagnostic, __FILE__ main-file expansion, legacy API contract preserved

## 2026-10-22 — Updated `build-and-verification.md`
- Project-header include convention (Sprint 42): single include-root relative style (-Isrc -Iinclude); 262 non-canonical project includes across 74 files normalized; ../ and bare-sibling project includes disallowed

## 2026-10-22 — Updated `build-and-verification.md`
- Documented include-order prescription and the flat include/ design decision (Sprint 42): why include/<project>/ subdirectory is deliberately not used (threads.h system emulation, single umbrella API) and the revisit trigger (second public header family, e.g. zero_rt); new docs/coding_style.md as the repo style reference

## 2026-10-22 — Updated `build-and-verification.md`
- Added tools/style_check.py (ruff-style C convention checker codifying docs/coding_style.md: include rules, whitespace, EOF newline, header guards, <module>_<action> public-function prefix NAM001, unbounded-string-call warnings) to the verification tool list; corrected the naming convention to the actual per-module prefix scheme; trimmed 921 trailing-whitespace lines + 4 missing EOF newlines across 58 files

## 2026-10-22 — Updated `architecture-pipeline.md`
- Pipeline stage 3 rewritten: the live semantic pass is sem_analyze_ref over each function body from jit/compile.h (new diagnostics set had_error); documented the four enforced C99 constraint violations (6.7.5.3p6 arity via TypeInfo.function.is_prototype / ZeroCCFunction.has_prototype, 6.8.4.3p1 goto labels via sem_collect_labels, 6.5.2.1p3 struct members, 6.8p10 block terminator) and the tag-aware AST-walker requirement (aux.step/aux.alt alias the payload union on non-FOR/IF/TERNARY tags)

## 2026-10-22 — Updated `frontend-and-types.md`
- NODE_CALL now enforces C99 6.7.5.3p6 argument counts against prototype types (is_prototype); unprototyped/enum conversions still accepted

## 2026-10-22 — Updated `architecture-pipeline.md`
- Added 'did you mean' suggestion machinery to the semantic stage: diag_levenshtein (early exit at 3) + diag_best_match (distance <= 2 and <= max(1,len/2), unique-best only — ties suppressed), candidates from scope_chain_names (scope.c) for identifiers and the field table for members; test/semantic/did_you_mean_test.c

## 2026-10-22 — Updated `build-and-verification.md`
- Added tools/diag_battery.py to the verification tool list: differential compiler-diagnostics gate vs gcc over the test/diag/*.c broken-program corpus, category-based comparison with a ratcheting baseline (test/diag/baseline.json); the validation gate for the pending multi-error-recovery work

## 2026-10-22 — Updated `frontend-and-types.md`
- SemContext single-canonical-definition invariant (decl.h/expr.h stale 8-field copies removed after the Sprint 42 multi-error-recovery work exposed a dormant cross-TU ABI stack overflow)

## 2026-10-22 — Updated `build-and-verification.md`
- zero_cc_compiler_free public destroy API; asan-semantic 16/16 (LeakSanitizer-clean semantic harnesses); make asan documented as non-gate with the known remainder

## 2026-10-22 — Updated `build-and-verification.md`
- make asan now a green tracked gate (147/147) after the full teardown sweep; per-compile struct member array teardown documented in frontend-and-types

## 2026-10-22 — Updated `frontend-and-types.md`
- Struct member array lifetime: freed per-compilation by zero_cc_free_all_struct_arrays while the type pool is live

## 2026-10-22 — Updated `multi-tu.md`
- New page: multi-TU driver (T1), JIT image merge, registry snapshot discipline, extern-object load/store, unnamed prototype params

## 2026-10-23 — Updated `own-linker.md`
- T2 own linker: ELF64 reader + ar reader + static ET_EXEC output (--zerocc-link), 14/14 differential gate, latent shndx emitter bug fixed

## 2026-10-23 — Updated `multi-tu.md`
- cross-TU &global pointer initializers fixed: kind-2 by-name data reloc (emitter + AOT UND symbol + JIT merged-registry patch); 21/21 driver, 15/15 linker

## 2026-10-23 — Updated `own-linker.md`
- cross-TU pointer-init limitation closed (see multi-tu.md)

## 2026-10-23 — Updated `ir-and-regalloc.md`
- OP_SYSCALL: __zerocc_syscall OS-boundary builtin (Phase 0 prerequisite) - OP_CALL arg packing, call-position clobber semantics, parallel-move invariant, x86-64 only

## 2026-10-23 — Updated `zero-rt.md`
- Zero_RT Phase 0 (Linux x86-64): runtime compiled by zerocc, --zerocc-link auto-link, zeroc_main_wrapper entry routing

## 2026-10-23 — Updated `frontend-and-types.md`
- String-literal initialization of char arrays (C11 6.7.9p13): parse-time byte expansion, semantic admission, local lowering, symbol-index invariant

## 2026-10-23 — Updated `global-data-relocs.md`
- File-scope string init: unsigned char arrays + struct char-array members copy bytes (not pointers)

## 2026-10-23 — Updated `own-linker.md`
- _start stub target routing: main vs zero_rt zeroc_main_wrapper

## 2026-10-23 — Updated `index.md`
- Add Zero_RT concept page

## 2026-10-23 — Updated `optimization-passes.md`
- Sprint 42: auto-vectorizer unit-stride & value-chain hardening (classify_addr_temp, value_is_vec_chain, has_int_divmod, resolve_const, loop_var_temp reuse) - fixes -O3 miscompiles on v[2*i] and integer div/mod loops

## 2026-10-23 — Updated `frontend-and-types.md`
- Sprint 43: char-array string-init truncation diagnostic (local/static-local/file-scope) + static-local copy clamp + diag_report_warning va_list-UB fix

## 2026-10-23 — Updated `frontend-and-types.md`
- Implement C-only declarator state machine stack in zero_cc_declarator_stack.h and swap into ast_stmt.h

## 2026-10-23 — Updated `frontend-and-types.md`
- Implement C-only declarator state machine in zero_cc_declarator_stack.h and swap into ast_stmt.h

## 2026-10-23 — Updated `frontend-and-types.md`
- Add C literals specification and test suite tools/literal_verifier.py

## 2026-10-23 — Updated `isa-backends.md`
- Add selective callee-saved register spilling and fallthrough jump elimination in prologue/epilogue

## 2026-10-23 — Updated `build-and-verification.md`
- Document prologue_epilogue_verifier.py tool

## 2026-10-23 — Updated `frontend-and-types.md`
- Implement high-ROI GNU/Clang extensions (__builtin_offsetof, case ranges, init ranges, statement expressions)

## 2026-10-24 — Updated `isa-backends.md`
- Document Red Zone, inline epilogue, frameless leaf functions, and extension verifier

## 2026-10-24 — Updated `isa-backends.md`
- Document Red Zone, inline epilogues, and frameless leaf optimizations

## 2026-10-24 — Updated `isa-backends.md`
- Document frameless leaf parameter promotion optimization

## 2026-10-24 — Updated `ir-and-regalloc.md`
- Document OP_PARAM_LOAD opcode and semantics

## 2026-10-24 — Updated `isa-backends.md`
- Document frame pointer omission on fixed-frame functions (-fomit-frame-pointer): per-ISA FP-less prologues/epilogues, frame-slot SP rebasing via zero_cc_frame_base_reg/zero_cc_frame_disp, and RISC-V immediate-range fallback

## 2026-10-24 — Updated `ir-and-regalloc.md`
- Document frame-slot base rebasing (FP-relative IR offsets resolved via frame_delta when the frame pointer is omitted)

## 2026-10-24 — Updated `build-and-verification.md`
- prologue_epilogue_verifier.py now covers omit-frame-pointer shapes and SP-based CSR symmetry

## 2026-10-24 — Updated `frontend-and-types.md`
- Sprint 45: unified C99 6.7.8/6.7.9 aggregate-initializer engine (shared designator/positional resolution, AST abs-stamps, recursive global writer, cursor advancement, string-fill semantics)

## 2026-10-24 — Updated `tls-static.md`
- Sprint 46: static TLS (_Thread_local) end-to-end - OP_TLS_LEA initial-exec idiom, .tdata/.tbss packing, TPOFF32 relocations, -S/ELF/JIT paths

## 2026-10-24 — Updated `index.md`
- Link tls-static concept node

## 2026-10-24 — Updated `abi-sysv-x86_64.md`
- Sprint 47: FP-arg load ordering invariant in OP_CALL (FP loads before stack-arg pushes; fixes float mispass on 7+ int args)

## 2026-10-24 — Updated `frontend-and-types.md`
- Sprint 48: ZERO_CC_MAX_PARAMS (32) and parameter parser bounds

## 2026-10-24 — Updated `abi-sysv-x86_64.md`
- Sprint 48: dynamic SP shift tracking (zero_cc_frame_disp_at) for caller stack arguments

## 2026-10-24 — Updated `frontend-and-types.md`
- Dynamic arena-allocated slices for ZeroCCFunction parameters with C99/C11 127+ parameter limit (ZERO_CC_MAX_PARAMS=256)

## 2026-10-25 — Updated `zero-rt.md`
- Sprint 49: variadic va_list ABI, unsigned div/mod/compare codegen, and zero_rt printf closeout

## 2026-10-25 — Updated `multi-tu.md`
- Document completed Toolchain T0 dependency generation (-MMD/-MF/-MT)

## 2026-10-25 — Updated `multi-tu.md`
- Sprint 50: 27 driver cases; -S default dep target uses .s basename; derive_default_output() refactor

## 2026-10-25 — Updated `multi-tu.md`
- Sprint 51: -E preprocess-only mode (gcc-parity dep defaults, -o single-input)

## 2026-10-25 — Updated `multi-tu.md`
- Sprint 52: build-system compat flags (-U/-include/-isystem + accept-and-ignore list, 37 driver cases)

## 2026-10-25 — Updated `own-linker.md`
- Sprint 53: AArch64 support (e_machine plumbing, R_AARCH64 reloc set with empirically-derived ADRP imm21 layout, bl-based _start stub, 0x400000 base; 18/18 gate incl. QEMU differentials)

## 2026-10-26 — Updated `own-linker.md`
- feat(linker): RISC-V64 support in own linker (T2)

## 2026-10-26 — Updated `zero-rt.md`
- Sprint 55: zero_rt freestanding runtime cross-platform parity across x86-64, AArch64, and RISC-V64

## 2026-10-26 — Updated `frontend-and-types.md`
- Sprint 56: virtual <stdatomic.h>/<stdnoreturn.h>/<threads.h> added to the preprocessor virtual-header set (mirroring include/ reference copies)

## 2026-10-26 — Updated `abi-sysv-x86_64.md`
- Sprint 56: non-identifier by-value struct arg (9-16B) chunk-source convention: locals from stack slot, compound literals/call results from secondary value register (rdx / x1 / a1); >16B by-value args pass by pointer

## 2026-10-26 — Updated `ir-and-regalloc.md`
- Sprint 56: NODE_CALL general-expression indirect calls (a[i](), p->cb(), (*fp)()) share the is_fp=2 indirect machinery; return type from semantic TypeInfo; pointer-to-function deref is identity

## 2026-10-26 — Updated `abi-sysv-x86_64.md`
- Sprint 56 fix: canonical secondary value register is VREG_2 on all ISAs (regalloc maps to rdx/x1/a1); compound literals and call args now use VREG_2 uniformly

## 2026-10-26 — Updated `ir-and-regalloc.md`
- Sprint 56: documented canonical VREG_2 convention for 9-16B value passing; DCE root set marks VREG_0 and VREG_2 live at exit

## 2026-10-26 — Updated `c-torture-gate.md`
- Sprint 57: GCC c-torture conformance gate (tools/torture_run.py, test/torture/baseline.json, 3940 tests: 1714 PASS, 218 MISCOMPILE, 954 REJECT, 699 SKIP-C89, 10 TIMEOUT) and initial MISCOMPILE/TIMEOUT bug fixes

## 2026-10-27 — Updated `c-torture-gate.md`
- Document chunked c-torture burn-down plan (Chunks M1-M3 for 228 TIMEOUT/MISCOMPILE, Chunks R1-R4 for 954 REJECT)

## 2026-10-27 — Updated `c-torture-gate.md`
- M1 hang-triage tooling in tools/torture_run.py (--hang-debug gdb capture, --only-class, --repro, --keep, --timeout); first findings: pr94238 hangs in zero_cc_stmt_enum, 20011126-2 is an O2 runtime infinite loop

## 2026-10-28 — Updated `c-torture-gate.md`
- Complete c-torture Chunk M1: burn down all 10 TIMEOUT cases to 0

## 2026-10-29 — Updated `c-torture-gate.md`
- Chunk M2 partial-mode MISCOMPILE burn-down: 50/67 resolved (was 78 at plan time). Fixed missing external-call symbol registration (`__builtin_*` routines now registered as external `ZeroCCFunction` entries so AOT emits PLT relocations instead of `call +0`) and added builtin lowerings (`__builtin_expect`, `__builtin_prefetch`, `__builtin_constant_p`, `__builtin_bswap32`, `__builtin_ffs`, `__builtin_inf`, `__builtin_mul_overflow`). Remaining 17 involve statement expressions + mem2reg, nested functions, float codegen, JIT-only symbol resolution, and missing builtins (`__builtin_fabsf`, `__builtin_isinf`, etc.).

## 2026-10-28 — Updated `c-torture-gate.md`
- M2 partial-mode MISCOMPILE burn-down progress: 50/67 resolved

## 2026-10-28 — Updated `log.md`
- M2 progress recorded

## 2026-10-28 — Updated `c-torture-gate.md`
- Resolve 20000917-1: dereference assignment evaluation order and multi-chunk struct copying

## 2026-10-28 — Updated `c-torture-gate.md`
- Chunk M2 continued: repaired all 25+ external-registration regressions (implicit return 0, fptr-as-extern, extern-object/function scope distinction, OP_TRAP, ctz/clz/popcount lowerings, >16B struct deref copy, 9-16B struct ident loads); 52 tests fixed (48 partial-mode M2 + 3 M3 + fp-cmp-7 improvement); gate re-baselined to true tree state: 1009->956 bad since 6215d10, M2 49/67 resolved, 0 regressions

## 2026-10-28 — Updated `c-torture-gate.md`
- Support comma-separated --only patterns and --chunk (m1/m2/m3) in torture harness

## 2026-10-28 — Updated `c-torture-gate.md`
- Resolve 6 Chunk M2 tests (overflow builtins & float branches); ratchet baseline PASS 1964->1970, MISCOMPILE 207->201

## 2026-10-28 — Updated `c-torture-gate.md`
- Resolve 5 Chunk M2 miscompiles and 1 reject; ratchet baseline to 1976 PASS, 196 MISCOMPILE

## 2026-10-28 — Updated `c-torture-gate.md`
- Complete Chunk M2 (5/5 PASS): LP64 type macros, HW division regalloc intervals, struct memory lval/rval marshaling, and function identity tracking; PASS reaches 2042

## 2026-10-28 — Updated `c-torture-gate.md`
- Chunk M3: 22 MISCOMPILEs resolved (-22 to 148, PASS +22 to 2064) via generalized lvalues, non-local va_list/va_copy, multi-chunk struct passing & prototype conversion

## 2026-10-29 — Updated `c-torture-gate.md`
- Sprint 57 Chunk M4: burn down 19 MISCOMPILEs and 15 REJECTs (PASS reaches 2101, MISCOMPILE drops to 129)

## 2026-10-29 — Updated `frontend-and-types.md`
- Integer literal typing (C99 6.4.4.1) via type_int_literal + const_eval.h sizeof(literal); mixed 32-bit signed/unsigned binops zext BOTH operands; unary minus width-marked at promoted operand width (6.5.3.3). Fixes c-torture 20020226-1/20020508-2, bitfld-4, pr49039, pr56250; baseline 828 -> 809.

## 2026-10-29 — Updated `isa-backends.md`
- AArch64 FP compare: use fcmpe + IEEE-754 condition codes (mi/ls/gt/ge) for correct NaN handling

## 2026-10-29 — Updated `frontend-and-types.md`
- Torture baseline improved: 809 -> 806 bad (3 fewer failures) via AArch64 IEEE-754 FP compare fix

## 2026-10-29 — Updated `c-torture-gate.md`
- Sprint 58: c-torture MISCOMPILE burn-down down to 81, PASS up to 2154. Fixed sizeof/alignof on arrays/strings, float constant-folding, struct array assignments, compound literal postfix increments, and struct pointer dereference copies.

## 2026-10-29 — Updated `c-torture-gate.md`
- Sprint 58: Fix named variadic macros, sizeof paren consumption, abs builtins, wide characters/strings and target endianness macros; burn down MISCOMPILE to 75 (+16 PASS)

## 2026-10-29 — Updated `c-torture-gate.md`
- Torture baseline improved: 758 -> 758 bad (44 MISCOMPILE, 0 REJECT, 0 SKIP-C89). AArch64 IEEE-754 FP compare fix.

## 2026-10-30 — Updated `c-torture-gate.md`
- Sprint 59 / Chunk M2 Final: resolved the last 7 partial-mode MISCOMPILEs (libc-builtin return typing, JIT param specifier runs, pointer width-mark exclusion); baseline re-recorded to PASS 2209 / MISCOMPILE 48 / 0 partial-mode

## 2026-10-30 — Updated `frontend-and-types.md`
- Documented libc-mapped __builtin_* return typing (type_builtin_libc_return), full specifier-run param parsing in jit/compile.h, and the pointer (&) exclusion from C99 width-mark analysis

## 2026-10-30 — Updated `ir-and-regalloc.md`
- Documented the Instr.width C99 narrow-int mark field and the pointer-result exclusion (no SEXT32 on pointer arithmetic)

## 2026-10-30 — Updated `c-torture-gate.md`
- Chunk M3 Part 0: nested-function definition diagnostic (GNU extension) — 7 execute MISCOMPILEs + 13 compile tests move to SKIP-C89; MISCOMPILE 48->41 (17 vector_size + 24 true bugs remain)

## 2026-10-30 — Updated `frontend-and-types.md`
- Documented GNU nested-function clean rejection (C99 6.9p15): definition path in statement parser errors and brace-skips; local prototypes remain legal

## 2026-10-30 — Updated `c-torture-gate.md`
- Sprint 60: __vector_size__ vector feature — all 17 vector c-torture tests pass; MISCOMPILE 41→23

## 2026-10-30 — Updated `frontend-and-types.md`
- Sprint 60: __vector_size__ vector type semantics documented

## 2026-10-30 — Updated `ir-and-regalloc.md`
- Sprint 60: vector lowering section (per-lane expansion, ABI, FP model, 136 opcodes)

## 2026-10-30 — Updated `c-torture-gate.md`
- Sprint 61: aligned(N) attribute, real overflow builtins, ffs/ctz/clz, VLA-goto crossing rejection + VLA-after-block alloc fix, 11 correctness fixes; PASS 2216->2242, MISCOMPILE 20->10, REJECT 671->658

## 2026-10-30 — Updated `frontend-and-types.md`
- Sprint 61: aligned(N) attribute support in all declaration contexts; pointer-star qualifier/marker parsing

## 2026-10-30 — Updated `ir-and-regalloc.md`
- Sprint 61: VLA hybrid rules + goto-crossing rejection, stashed-symbol VLA resolution, stmt-expr scoping, real __builtin_*_overflow detection

## 2026-10-30 — Updated `c-torture-gate.md`
- Sprint 62: MISCOMPILE 10 -> 0 (last 10 fixed: bitfld-3, pr47538, pr60017, pr53084, 20071202-1, pr66233, 920710-1, 960801-1, alias-3/4); PASS 2242 -> 2252; baseline 668 -> 658 bad

## 2026-10-30 — Updated `frontend-and-types.md`
- Sprint 62: GNU alias attribute (__zc_alias__ marker, alias-transparent find_global_var); nested multi-dim struct member types; whole-member positional initializer placement

## 2026-10-30 — Updated `ir-and-regalloc.md`
- Sprint 62: bit-field arithmetic result reduction (GCC rules + promotion exception), ++/-- bitfield RMW, global-struct by-value returns

## 2026-10-31 — Updated `c-torture-gate.md`
- Sprint 63 baseline: PASS 2393, REJECT 519, 12 newly-exposed MISCOMPILEs tracked

## 2026-10-31 — Updated `frontend-and-types.md`
- Sprint 63: file-scope struct/union declarators, const-expr member array dims, predefined macro set

## 2026-10-31 — Updated `ir-and-regalloc.md`
- Sprint 63: union member float-ness (typeinfo-first, name-before-offset)

## 2026-10-31 — Updated `c-torture-gate.md`
- Sprint 64: MISCOMPILE burn-down to zero (12+5+2 latent bugs); PASS 2,393->2,447, REJECT 519->480

## 2026-10-31 — Updated `frontend-and-types.md`
- Sprint 64: __*_TYPE__ macros, local inline aggregates, FAM initializers, bitfield value rules

## 2026-10-31 — Updated `ir-and-regalloc.md`
- Sprint 64: VREG_2 immediate-capture invariant, scalar-to-vector low-byte casts

## 2026-10-31 — Updated `abi-sysv-x86_64.md`
- Sprint 64: >16B by-value struct args use hidden-pointer convention with deferred callee copies

## 2026-10-31 — Updated `c-torture-gate.md`
- Sprint 65: file-scope REJECT burn-down (K&R, const pointer inits, long double) + 5 MISCOMPILE fixes; PASS 2,447->2,682, REJECT 480->322

## 2026-10-31 — Updated `ir-and-regalloc.md`
- Sprint 65: u64-aware int->float conversion helper (zc_emit_int_to_double), sticky-bit collapse join fix, zero-size struct phantom load/store fix

## 2026-10-31 — Updated `c-torture-gate.md`
- Sprint 66: function-pointer return typing + O2 inlining indirect-call fix + __builtin_choose_expr; PASS 2682->2708, REJECT 322->298, MISCOMPILE 3->0

## 2026-10-31 — Updated `c-torture-gate.md`
- Sprint 67: C99 complex support + function-name hash (PASS 2,708->2,789, REJECT 298->223, MISCOMPILE 0, TIMEOUT 0)

## 2026-10-31 — Updated `frontend-and-types.md`
- Sprint 67: C99 _Complex type representation & lowering invariants

## 2026-10-31 — Updated `c-torture-gate.md`
- Sprint 68: PASS 2,789->2,864, REJECT 223->151; array-decay binop typing, cast const-eval, global-base sentinel

## 2026-10-31 — Updated `frontend-and-types.md`
- Sprint 68: array operands of +/- decay to pointer-to-element in visitor binop typing

## 2026-10-31 — Updated `c-torture-gate.md`
- Sprint 68: inlined-function member access fix (20071120-1 O2/O3) - last MISCOMPILE resolved; PASS 2,865, REJECT 151, MISCOMPILE 0

## 2026-10-31 — Updated `c-torture-gate.md`
- Sprint 69: glibc va_list shadow + math.h/stdio.h + ELF prototype hygiene; baseline PASS 2873 / REJECT 144 / MISCOMPILE 0 / REF-BUG 3

## 2026-10-31 — Updated `abi-sysv-x86_64.md`
- Sprint 69: external va_list shadow section

## 2026-10-31 — Updated `ir-and-regalloc.md`
- Sprint 69: -O1+ branchy clamp/restore fragility note

## 2026-10-31 — Updated `frontend-and-types.md`
- Sprint 69: math.h virtual header + stdio.h/va_end notes

## 2026-11-01 — Updated `frontend-and-types.md`
- Sprint 70: type-identity invariants (const members, K&R stars, comma declarators, funcptr typedef spiral rule, incomplete struct materialization, param tag preservation, anonymous aggregate comma declarators, bswap64, label-table growth)

## 2026-11-01 — Updated `c-torture-gate.md`
- Sprint 70 baseline: PASS 2920, REJECT 103, MISCOMPILE 0

## 2026-11-01 — Updated `c-torture-gate.md`
- Sprint 71: baseline PASS 2,946 / REJECT 80 / MISCOMPILE 0 (last MISCOMPILE va-arg-22 fixed: struct-copy tail family + 9-16B VREG_2 tails + va_arg >16B one-deref rule)

## 2026-11-01 — Updated `abi-sysv-x86_64.md`
- Sprint 71: struct-copy tail completeness (4+2+1 / byte-by-byte), 9-16B VREG_2 tail = exactly size-8 bytes via zc_store_low_bytes, va_arg >16B hidden pointer = one deref

## 2026-11-01 — Updated `frontend-and-types.md`
- Sprint 71: static-local aggregate/funcptr brace initializers (.data direct, has_init pre-detection, data_patch_off=0), funcptr struct members (is_func_ptr propagation), indirect-call return typing from callee TypeInfo

## 2026-11-01 — Updated `ir-and-regalloc.md`
- Sprint 71: zc_store_low_bytes — spill+byte-copy, never shift temps (LRA shift-temp collision), zc_emit_mem_copy 4+2+1 tail

## 2026-11-01 — Updated `global-data-relocs.md`
- Sprint 71: ZeroCCDataReloc kinds 0-4 documented (kind 3 = function symbol for funcptr data initializers)

## 2026-11-01 — Updated `c-torture-gate.md`
- Sprint 72: extern/funcptr/struct-member declarator burn-down + static-local address-of (PASS 2946->2970, REJECT 80->61, MISCOMPILE 0); bool/_Bool typedef work shelved pending pre-existing O2 packed-struct fix

## 2026-11-01 — Updated `frontend-and-types.md`
- Sprint 72: funcptr member pointer-wrap rule (all stars), funcptr/comma struct members, extern specifier runs + funcptr objects, static-local address-of data-section routing

## 2026-11-01 — Updated `ir-and-regalloc.md`
- Sprint 72: static-local address-of routes to data-section __sl_N (pre-scan static_addr_taken), not the dead per-call stack mirror

## 2026-11-02 — Updated `c-torture-gate.md`
- Sprint 73: baseline PASS 2996 / REJECT 38, MISCOMPILE 0 (nested-subscript lexer, const declarators, pointer/null comparison, member pointer-arrays & multi-level pointers, dot-on-array, sizeof extern-object subscript, convertvector).

## 2026-11-02 — Updated `frontend-and-types.md`
- Sprint 73: const-qualified scalar typedefs & const funcptr params, pointer vs null-pointer-constant comparison, [[/]] not two-char tokens, sizeof of extern-object subscript, struct/union member pointer-arrays & multi-level pointers, dot-on-array member access.

## 2026-11-02 — Updated `global-data-relocs.md`
- Sprint 74: Document file-scope compound literals, upfront storage reservation invariant, and member offsetof

## 2026-11-02 — Updated `c-torture-gate.md`
- Sprint 74: Ratchet baseline to PASS 3003, REJECT 31, MISCOMPILE 0

## 2026-11-02 — Updated `c-torture-gate.md`
- Sprint 75: REJECT burned down to 15 (all architectural limits), MISCOMPILE 0, PASS 2,993. Address-of part extractors, large struct TypeInfo preservation, cast/string pointer inits, and GNU designators.

## 2026-11-02 — Updated `architecture-pipeline.md`
- Sprint 76: Modularize ast_lowering_expr.c into ast_lowering_{call,assign,binop,expr}.c

## 2026-11-02 — Updated `architecture-pipeline.md`
- Split GCC/Clang builtins, intrinsics, and atomics out of ast_lowering_call.c into ast_lowering_builtins.c

## 2026-11-02 — Updated `c-torture-gate.md`
- Sprint 77: Fix attribute infinite loop and compound literal brace init regressions; PASS 2,993 -> 3,039, REJECT 15 -> 13, TIMEOUT 73 -> 18, MISCOMPILE 0

## 2026-11-02 — Updated `architecture-pipeline.md`
- Sprint 78: Modularize preprocessor.h, definitions.h, and compile_unit.h into virtual_headers.h, cpp_expr.h, decl_struct.h, decl_enum.h, and const_ptr_eval.h

## 2026-11-02 — Updated `architecture-pipeline.md`
- Modularize const_eval.h into type_parser.h, ast_stmt.h into decl_local.h, and main.c into driver_opts.h and driver_asm.h

## 2026-11-02 — Updated `architecture-pipeline.md`
- Sprint 80: g_compiler & global_vars to compiler context

## 2026-11-02 — Updated `global-data-relocs.md`
- Sprint 80: migrate global_vars to ZeroCCCompiler instance

## 2026-11-02 — Updated `ir-and-regalloc.md`
- Eliminate g_compiler from flat IR emitter, making ZeroCC 100% thread-reentrant

## 2026-11-02 — Updated `architecture-pipeline.md`
- Refactor monolithic header implementations (preprocessor.h, compile_unit.h, decl_struct.h) into standalone .c compilation units

## 2026-11-02 — Updated `sanitizer-roadmap.md`
- Added sanitizer-roadmap.md: analysis & phased roadmap for the optional, parked zero_san target-side safety feature (UBSan-lite signed-overflow v1; bounds/leaks/ASan-LSan scoped out)

## 2026-11-02 — Updated `frontend-and-types.md`
- Consolidate ZeroCCType and TypeInfo classification predicates and bridge conversions

## 2026-11-02 — Updated `frontend-and-types.md`
- Document GNU Extension Labels as Values (&&label) and Computed Goto (goto *ptr;)

## 2026-11-02 — Updated `ir-and-regalloc.md`
- Document OP_LEA_LABEL and OP_JMP_INDIRECT IR instructions and optimizer invariants

## 2026-11-02 — Updated `isa-backends.md`
- Document emit_jmp_reg and emit_lea_label across x86-64, AArch64, and RISC-V backends

## 2026-11-02 — Updated `frontend-and-types.md`
- Document GNU C integer complex support and ABI rules

## 2026-11-02 — Updated `ir-and-regalloc.md`
- ir-and-regalloc: measured 16-bit temp-id calibration (3 temps/stmt, ~22k stmts/function) + code-smell analysis (overloaded ID namespace + non-recycling) and ranked fixes

## 2026-11-02 — Updated `frontend-and-types.md`
- Document __builtin_return_address, __builtin_frame_address, and empty structs (Sprint 86)

## 2026-11-02 — Updated `ir-and-regalloc.md`
- Document linear scan live interval extension across OP_JMP_INDIRECT loop backedges (Sprint 86)

## 2026-11-02 — Updated `c-torture-gate.md`
- Remove return_address from UNSUPPORTED_TARGETS and document Sprint 86 conformance expansion

## 2026-11-02 — Updated `c-torture-gate.md`
- Sprint 87: Unskip label_values, inline asm triage, static label difference relocs, and ratchet baseline (PASS 3,162, MISCOMPILE 0, TIMEOUT 18)

## 2026-11-02 — Updated `global-data-relocs.md`
- Document kind 5 (code label) and kind 6 (static label difference) data relocations

## 2026-11-03 — Updated `ir-and-regalloc.md`
- Replace x86-64-only jmp_runtime.c with multi-ISA inline OP_SETJMP/OP_LONGJMP IR & backend emission, returns_twice LRA/optimizer semantics, and C99 6.7.6.3p7 array-typedef parameter decay

## 2026-11-03 — Updated `c-torture-gate.md`
- Sprint 89: 0 REJECT / 0 MISCOMPILE in c-torture (3,234 PASS, 1 TIMEOUT: memclr JIT at the 5 s budget edge); ratchet invariants corrected to match the harness (bad count + per-test PASS→MISCOMPILE/REJECT)

## 2026-11-03 — Updated `isa-backends.md`
- Sprint 89: 221/221 4-ISA vtable parity and cross-ISA OP_SYSCALL verified under QEMU (52/52)

## 2026-11-03 — Updated `architecture-pipeline.md`
- Fixed O(n²) scope registration in `zero_cc_compile_function` (`src/zero_cc/jit/compile.h`): the per-function registration loop re-scanned ALL previously compiled functions and ALL global variables, performing `zero_cc_type_to_typeinfo` + `type_function` conversion before duplicate checking. Added `scope_lookup_current()` early-exit before type conversion in both the function and global-variable registration loops. c-torture `execute/memclr.c` (2048 static functions) JIT -O1+: 6.7s → 2.0s; -O2/-O3: 7.7s → 2.3s (all under 5s budget). Verified by `make test-torture` (0 regressions) and `make test-opt` (120/120 OK).
- **Phase 1: GNU Nested Functions / Trampolines (JIT-only, x86-64, no closure capture)**: GNU C nested function definitions inside a block (C99 6.9p15 extension) are now accepted instead of rejected. The parser registers the nested function signature, saves the body token range, and skips past the body; after the enclosing function is lowered, each nested function's body is re-parsed, lowered, and emitted as a separate function in the same text section. Non-capturing nested functions (e.g. c-torture `nestfunc-1.c`) compile and run correctly at all optimization levels in both JIT and AOT. Tests requiring capture semantics remain `SKIP-TARGET:trampolines` until Phase 2 implements trampoline/context-pointer support. Files changed: `src/zero_cc/jit/compile.h`, `src/zero_cc/parser/decl_local.h`, `src/zero_cc/types/symbols.h`, `src/zero_cc/types/type_system.h`. Verified by `make test-torture` (8 expected regressions in capture-dependent tests; 0 regressions in non-capture tests) and `make test-opt` (120/120 OK).

## 2026-11-03 — Updated `architecture-pipeline.md`
- Sprint 90: nested-functions Phase 2 — closure capture (by-value hidden leading params) for direct calls; five nested-path codegen fixes (parse-after-table-reset, frame-reset-before-params, sem pass on re-parsed body, explicit lowering fn identity, is_variadic); 21 tests flipped, pr71494/pr22061-3/4 -> SKIP-TARGET:nested_capture_writeback (Phase 3 by-reference writeback)

## 2026-11-03 — Updated `c-torture-gate.md`
- Sprint 90 baseline: PASS 3,253, 0 REJECT / 0 MISCOMPILE / 0 TIMEOUT; new SKIP-TARGET:nested_capture_writeback (3); memclr.c TIMEOUT passed on idle re-record

## 2026-11-03 — Updated `architecture-pipeline.md`
- Phase 3a by-reference nested capture: mirror in/out, mangled nested symbols, enclosing-chain callee resolution, multi-level nesting + pointer-param rename fixes

## 2026-11-03 — Updated `c-torture-gate.md`
- Baseline 3,255 PASS after Phase 3a (pr71494 + 20061220-1 unskipped, 0 bad)

## 2026-11-03 — Updated `architecture-pipeline.md`
- Sprint 92: Phase 3a-2 runtime VLA param dimensions + runtime VLA sizeof (pr22061-3/4 pass, 3257 PASS)

## 2026-11-03 — Updated `c-torture-gate.md`
- Sprint 92: baseline 3257 PASS, nested_capture_writeback category eliminated

## 2026-11-03 — Updated `architecture-pipeline.md`
- Sprint 93 (Phase 3b): real trampoline stubs + pointer-routed by-reference capture; unskipped 8 trampolines tests (PASS 3,266)

## 2026-11-03 — Updated `c-torture-gate.md`
- Sprint 93: trampolines no longer blanket-skipped (11 targeted), PASS 3,266

## 2026-11-03 — Updated `frontend-and-types.md`
- Sprint 94: C11 _Alignas/_Alignof correctness (file-scope any N, local cap 16 + warning, sizeof unchanged) and __STDC_NO_COMPLEX__ removal

## 2026-11-03 — Updated `frontend-and-types.md`
- Sprint 95: _Alignas(N>16) locals via GCC-style runtime SP realign prologue (frame_align mode, and $-N,%rsp, leave epilogue); cap-with-warning only for ineligible fns / other ISAs

## 2026-11-04 — Updated `isa-backends.md`
- Sprint 96: cross-ISA _Alignas(N>16) realign (AArch64 + RISC-V 64/32), encoding pitfalls (64-bit AND masks, SP-as-Rm, RV64 funct7, RV32 large displacements, binutils sym+offset bug)

## 2026-11-04 — Updated `isa-backends.md`
- Sprint 97: trampoline stubs ported to AArch64 + RISC-V64; per-ISA encoding invariants (LDUR/STUR families, PC-relative bl/jal, pre-push pad, separate entry namespaces, RISC-V nested-call relocation) and the >8-arg MC call fix

## 2026-11-04 — Updated `frontend-and-types.md`
- Sprint 98: K&R (old-style) definitions - top-level no-decl-list int default + type-name guard, GCC-matching diagnostics (redefinition / no-such-parameter / storage class), nested K&R with token-rewind chunk rebuild, zero_cc_parse_kr_decl moved to zero_cc_declarator_stack.h, 76 SKIP-C89 -> PASS

## 2026-11-04 — Updated `c-torture-gate.md`
- Sprint 99: nonlocal_goto unskipped; baseline ratcheted to PASS 3,575 (0 bad); SKIP-C89 100; TRAMPOLINES_BLOCKED down to 1 (nested-1 VLA struct member)

## 2026-11-04 — Updated `architecture-pipeline.md`
- Sprint 99: named nonlocal goto across nested scopes (OP_NONLOCAL_GOTO, hidden fp/sp pair params); computed goto to ancestors rejected like GCC; trampolines cluster down to nested-1

## 2026-11-04 — Updated `frontend-and-types.md`
- Sprint 99: fn-ptr prototype params (fn_params), gnu89 implicit decls, extra-paren fnptr params, pp-number atomicity in preprocessor

## 2026-11-04 — Updated `abi-sysv-x86_64.md`
- Sprint 99: effective param signature for indirect calls, no-prototype complex arg rule, mirror-form subscript, VLA param row stride

## 2026-11-04 — Updated `c-torture-gate.md`
- Sprint 100: VLA struct members unblocked nested-1 (last trampolines holdout) + 9 more; PASS 3586, baseline ratcheted

## 2026-11-04 — Updated `frontend-and-types.md`
- Sprint 100: GNU variably-modified struct/union members (type system, definition-time capture, tag-collision diagnostics)

## 2026-11-04 — Updated `abi-sysv-x86_64.md`
- Sprint 100: VLA struct by-value ABI (2 GPR units: pointer + runtime size)

## 2026-11-04 — Updated `architecture-pipeline.md`
- Sprint 100: all 11 trampolines-cluster c-torture tests now run (nested-1 PASS)

## 2026-11-04 — Updated `build-and-verification.md`
- Docs refresh: full test suite 165/165 (13 unit / 17 semantic / 38 abi / 97 jit), optimizer sweep 126 tests, own-linker 21/21, ASan 165/165, QEMU battery 59/59 (15/15 x86-64+aarch64+riscv64, 14/14 riscv32)

## 2026-11-04 — Updated `c-torture-gate.md`
- Docs refresh: mark Sprint 57 chunked burn-down plan complete; corpus state PASS 3,586 / 0 bad; resolve stale bool/packed-struct note (Sprint 74, both PASS on all 8 configs)

## 2026-11-04 — Updated `isa-backends.md`
- Docs refresh: QEMU battery 59/59 (was 44/44), riscv64 raw 15/15, 13_syscall battery note, Sprint 100 VLA-struct 2-GPR-unit trampoline model

## 2026-11-04 — Updated `ir-and-regalloc.md`
- Docs refresh: 141 opcodes (OP_NONLOCAL_GOTO), OP_SYSCALL now all 4 ISAs (Sprint 89)

## 2026-11-04 — Updated `architecture-pipeline.md`
- Docs refresh: 141-opcode lowering, add Sprint 97 cross-ISA trampoline stubs to nested-function notes

## 2026-11-04 — Updated `frontend-and-types.md`
- Docs refresh: nested-function section current-state (JIT + raw AOT on x86-64/AArch64/RISC-V64 since Sprint 97)

## 2026-11-04 — Updated `index.md`
- Docs refresh: 141-opcode IR description, c-torture baseline summary (Sprint 100: PASS 3,586, 0 bad)

## 2026-11-04 — Updated `zero-rt.md`
- Docs refresh: Sprint 55 cross archives (zero_rt_aarch64.a / zero_rt_riscv64.a), per-target auto-linking, title updated

## 2026-11-04 — Updated `own-linker.md`
- Docs refresh: zero_rt per-target auto-linking (Sprint 55) instead of x86-64-only

## 2026-11-04 — Updated `c-torture-gate.md`
- Sprint 101: C89 implicit-int cluster unlocked (PASS 3,615, SKIP-C89 61)

## 2026-11-04 — Updated `frontend-and-types.md`
- Sprint 101: C89 implicit-int & gnu89 tail leniencies documented

## 2026-11-04 — Updated `index.md`
- Sprint 101 gate state (PASS 3,615, SKIP-C89 61)

## 2026-11-04 — Updated `c-torture-gate.md`
- Sprint 102: asm labels, SSO big-endian, mixed-base bit-field packing (PASS 3,626, SKIP-C89 51)

## 2026-11-04 — Updated `frontend-and-types.md`
- Sprint 102: GNU asm labels, scalar_storage_order, __FUNCTION__ documented

## 2026-11-04 — Updated `index.md`
- Sprint 102 gate state (PASS 3,626, SKIP-C89 51)

## 2026-11-04 — Updated `c-torture-gate.md`
- Sprint 103: __builtin_apply/__builtin_apply_args; untyped_assembly fully unskipped (PASS 3,665, SKIP-C89 52)

## 2026-11-04 — Updated `frontend-and-types.md`
- Sprint 103: __builtin_apply/__builtin_apply_args documented

## 2026-11-04 — Updated `index.md`
- Sprint 103 gate state (PASS 3,665, SKIP-C89 52)

## 2026-11-04 — Updated `c-torture-gate.md`
- Sprint 104: standalone _Complex = _Complex double (PASS 3,667, SKIP-C89 50)

## 2026-11-04 — Updated `frontend-and-types.md`
- Sprint 104: standalone _Complex documented

## 2026-11-04 — Updated `index.md`
- Sprint 104 gate state (PASS 3,667, SKIP-C89 50)

## 2026-11-04 — Updated `c-torture-gate.md`
- Sprint 105: floating-literal suffix order (1.0fi ≡ 1.0iF), 3 SKIP-C89 -> PASS (PASS 3,670, SKIP-C89 47)

## 2026-11-04 — Updated `frontend-and-types.md`
- Sprint 105: complex literal suffix order documented

## 2026-11-04 — Updated `index.md`
- Sprint 105 gate state (PASS 3,670, SKIP-C89 47)

## 2026-11-04 — Updated `c-torture-gate.md`
- Docs refresh: corrected SKIP-TARGET bucket total 12 -> 13 (int128 7 + named_sections 3 + unwrapped 2 + arm 1) to match the ratcheted baseline; aligned README + development plan with Sprint 105 gate state (PASS 3,670, SKIP-C89 47)

## 2026-11-04 — Updated `c-torture-gate.md`
- Sprint 106: freopen declared in stdio.h virtual header; SKIP-TARGET:unwrapped unblocked (PASS 3,672, SKIP-TARGET 11)

## 2026-11-04 — Updated `frontend-and-types.md`
- Sprint 106: freopen/stdio virtual header documented

## 2026-11-04 — Updated `index.md`
- Sprint 106 gate state (PASS 3,672)

## 2026-11-04 — Updated `c-torture-gate.md`
- Sprint 107: __attribute__((section)) on objects - SKIP-TARGET:named_sections object tests unblocked (PASS 3,672 -> 3,674, named_sections 3 -> 1; function-section test compile/section.c remains)

## 2026-11-04 — Updated `frontend-and-types.md`
- Sprint 107: GNU __attribute__((section)) named object sections (preprocessor marker, file-scope strip, add_global_var, AOT -c emission)

## 2026-11-04 — Updated `isa-backends.md`
- Sprint 107: named object sections in AOT -c ELF emission

## 2026-11-04 — Updated `c-torture-gate.md`
- Sprint 108: __attribute__((section)) on functions - SKIP-TARGET:named_sections bucket fully eliminated (PASS 3,674 -> 3,675, named_sections 1 -> 0; compile/section.c function in .init.text)

## 2026-11-04 — Updated `frontend-and-types.md`
- Sprint 108: function-section routing (ZeroCCFunction.section, AOT -c copy-out to PROGBITS|EXECINSTR); renamed pending_object_section -> pending_section

## 2026-11-04 — Updated `isa-backends.md`
- Sprint 108: named function sections in AOT -c ELF emission

## 2026-11-04 — Updated `frontend-and-types.md`
- Sprint 109 Phase 1: __int128/__uint128_t 16-byte type foundation (TYPE_INT128/UINT128, TYPE_KIND_INT128); sizeof/_Alignof now 16; __SIZEOF_INT128__ left undefined

## 2026-11-05 — Updated `c-torture-gate.md`
- Sprint 109 value model: int128 local arithmetic on all backends; get_integer_rank fix unblocks pr93335 (SKIP-C89->PASS); gate PASS 3,676 / SKIP-C89 46

## 2026-11-05 — Updated `sanitizer-roadmap.md`
- Refresh sanitizer-roadmap.md: mark REJECT burn-down (0 REJECT, 3,676 PASS) and header-monolith modularization prerequisites completed, update 4-ISA backend count and ast_lowering_builtins.c link

## 2026-11-05 — Updated `zero-rt.md`
- Refresh zero-rt.md: document virtual_headers.h/preprocessor.c split, stdio/immintrin virtual header additions, 4-ISA OP_SYSCALL QEMU gate (13_syscall.c), and inline multi-ISA OP_SETJMP/OP_LONGJMP

## 2026-11-05 — Updated `own-linker.md`
- Refresh own-linker.md: reconcile cross-target zero_rt auto-linking note, document Sprint 107/108 named object/function sections via elf_writer_section_index, and link multi-tu.md

## 2026-11-05 — Updated `perf-measurements.md`
- Refresh perf-measurements.md: add §4 Algorithmic Scaling Fixes (enum/global/function open-addressing hashes, OPT_MAX_BASIC_BLOCKS/INSTRS guards, RegAllocator O(1) temp_to_interval[65536] & temp reuse)

## 2026-11-05 — Updated `isa-backends.md`
- Sprint 109: __int128 division/modulo via zero_rt (portable, no libgcc); documented the cross-ISA 128-bit arith as best-effort/unverified (x86-64 is the fully-verified ISA)

## 2026-11-05 — Updated `isa-backends.md`
- Sprint 109: __int128 add/sub/neg high-half (carry/borrow/negation) fixed on x86-64/AArch64/RISC-V64; division now verified cross-ISA; remaining gaps = return-ABI/arg-ABI/GPR128-spill

## 2026-11-05 — Updated `isa-backends.md`
- Sprint 109: complete __int128 support across x86-64, AArch64, RISC-V64; reserve x16 (AArch64) and t5 (RISC-V) address scratches; fix return ABI and GPR128 dual-slot spills

## 2026-11-05 — Updated `build-and-verification.md`
- Added cross-ISA __int128 differential gate (make test-isa128): tools/isa128_diff.py diffs test/jit/int128_*.c across x86-64/aarch64/riscv64, -O0..-O3, both AOT paths (raw + -S cross-as) under QEMU, against a gcc -static -O2 reference (72/72 green). Permanent guard for Sprint 109 cross-ISA 128-bit codegen.

## 2026-11-05 — Updated `isa-backends.md`
- Sprint 110: __int128 pass-by-value argument ABI (two consecutive int-arg units, lo/hi) on x86-64/aarch64/riscv64. Caller normalizes width + records two int entries (HI128); callee reuses multi-chunk param-save; 128-bit params disable frameless promotion. Fixed two parser misparses (K&R two-name list, bare-128-name defaulting to int64). New test/jit/int128_args.c; isa128 gate now 96/96.

## 2026-11-05 — Updated `abi-sysv-x86_64.md`
- Sprint 110: documented __int128 scalar argument rule (two consecutive integer-arg units, low unit at lower address on stack, register/stack straddle).

## 2026-11-05 — Updated `isa-backends.md`
- Sprint 111: __int128 function-pointer signatures (type_is_compatible INT128 arm) + O2 small-function inliner 128-bit fixes (param_is_128 state, arg width normalization, inlined return MOV128, 128-bit returns inlining-eligible). test/jit/int128_fnptr.c; isa128 gate 120/120.

## 2026-11-05 — Updated `isa-backends.md`
- Sprint 112: __float128 object/value model (16B, double value model) + MC-path OP_CALL FP-arg fix for >64-call functions (capped call_fp_spills table)

## 2026-11-05 — Updated `build-and-verification.md`
- Sprint 112: int128 gate now covers __float128 test (144/144, 6 tests)

## 2026-11-05 — Updated `frontend-and-types.md`
- Sprint 112: is_float128 flag in ZeroCCType/TypeInfo bridges

## 2026-11-05 — Updated `c-torture-gate.md`
- Sprint 113: eliminate SKIP-TARGET:int128 bucket (+8 PASS to 3679); wide bitfields + v2ti vector lanes

## 2026-11-05 — Updated `isa-backends.md`
- Sprint 114: backend registry extraction + RISC-V 64/32 split with copy-based RV32 vtable

## 2026-11-05 — Updated `architecture-pipeline.md`
- Sprint 114: IR lowering module extraction (unop/cast/builtin-helpers/varargs/bitfield)

## 2026-11-05 — Updated `architecture-pipeline.md`
- Sprint 114b: decl_local.h and compile.h converted to translation units (Tier B)

## 2026-11-05 — Updated `architecture-pipeline.md`
- Sprint 114c: const_eval.h, init_common.h, ast_expr.h converted to translation units (Tier C) - Sprint 114 complete

## 2026-11-06 — Updated `c-torture-gate.md`
- Sprint 114d: gate learns dg-timeout-factor + adaptive parallel default; TIMEOUT bucket eliminated (PASS 3,684)

## 2026-11-06 — Updated `c-torture-gate.md`
- Sprint 115: C23 fixed enum underlying types; heavy-test sub-sweep (run_expensive_tests) + TORTURE_GCC reference override

## 2026-11-06 — Updated `c-torture-gate.md`
- Sprint 115b: gate reference compiler moved to gcc-14 (TORTURE_GCC); +11 PASS (3,695); SKIP-TARGET:mips/ia64 classifications

## 2026-11-06 — Updated `c-torture-gate.md`
- Sprint 115e: execute/builtins 2-file family surfaced (SKIP-SUPPORT, -fno-builtin, m4/m5 chunks; NO-REF 169 -> 26, PASS 3,707)

## 2026-11-06 — Updated `c-torture-gate.md`
- Sprint 115f: m4 burn-down complete - REJECT 4 -> 0, +16 PASS (3,723); parenthesized declarators, ptr-init arithmetic, per-level quals, __builtin_X alias, vsprintf prototype

## 2026-11-06 — Updated `c-torture-gate.md`
- Sprint 115g: m5 *-chk.c family burned down - __builtin_object_size compile-time walker (gcc-14-calibrated), __builtin___X_chk(-1)->plain-X rewrite, __builtin_X alias at symbol-resolution time (JIT+AOT cross-TU); MISCOMPILE 23->7, PASS 3733

## 2026-11-06 — Updated `frontend-and-types.md`
- Sprint 115g: __builtin_object_size typed unsigned long in type_builtin_libc_return (folded 64-bit size end-to-end)

## 2026-11-06 — Updated `c-torture-gate.md`
- Sprint 115h: m5 20021127-1.c fixed - abs/llabs substitution rule corrected to GCC's actual semantics (builtin at every recognized site; -fno-builtin[-name] forces real call; __builtin_ form always builtin); MISCOMPILE 7->6, PASS 3734

## 2026-11-06 — Updated `c-torture-gate.md`
- Sprint 115i: m5 mempcpy-2.c SIGSEGV fixed - cast-wrapped global pointer-arithmetic initializers (char *)(arr + 32) now constant-address-evaluated (CPE (expr) primary + data-reloc emission on pointer CPE result); MISCOMPILE 6->5, PASS 3735

## 2026-11-06 — Updated `global-data-relocs.md`
- Sprint 115i: constant pointer initializer expressions documented - CPE accepts (arr + N) primaries (no &), integer-scalar branch emits data reloc on pointer CPE result (mempcpy-2 fix)

## 2026-11-06 — Updated `c-torture-gate.md`
- Sprint 115j: m5 strncmp.c/strncmp-2.c fixed (strncmp n==0 builtin fold + mem2reg loop-promotion snapshot-use guard); MISCOMPILE 5->3, PASS 3,737

## 2026-11-06 — Updated `optimization-passes.md`
- Sprint 115j: documented the loop-promotion snapshot-use guard invariant (head_temp uses after the in-loop store / before the load / post-loop disqualify promotion)

## 2026-11-06 — Updated `c-torture-gate.md`
- Sprint 115k: m5 strstr-asm.c/memops-asm.c fixed (GNU __asm symbol rename + __USER_LABEL_PREFIX__ + too-few-arg macro padding); MISCOMPILE 3->1, PASS 3,739

## 2026-11-06 — Updated `frontend-and-types.md`
- Sprint 115k: documented the __asm function symbol rename (ZeroCCFunction.asm_name, zero_cc_fn_emit_symbol) and the preprocessor empty-arg stringification rules

## 2026-11-06 — Updated `c-torture-gate.md`
- Sprint 115l: m5 eliminated - execute/builtins/complex-1.c fixed (C99 conj*/creal*/cimag* builtins expanded inline, both spellings; float _Complex element sizes). MISCOMPILE 1 -> 0, PASS 3,740 (all-time high).

## 2026-11-06 — Updated `frontend-and-types.md`
- Sprint 115l: C99 conj/creal/cimag builtins (both spellings) expanded inline; esz must be the element size (float _Complex = 4); known residual: float _Complex external call ABI.

## 2026-11-06 — Updated `sanitizer-roadmap.md`
- Re-evaluated zero_san gating: Phase 1 (signed-integer-overflow) promoted to Current Priorities in the development plan under clause (a) (architecture de-risking); int128 gate green (144/144), conformance 0 REJECT / 0 MISCOMPILE (PASS 3,740); real-project differential gate remains an open parallel prerequisite. Companion canary-stack work added as Current Priorities #2.

## 2026-11-06 — Updated `frontend-and-types.md`
- Corrected stale __int128 'Remaining phases' note: Sprints 110-113 implemented all former remaining phases (arithmetic/codegen, two-unit arg ABI, fnptr signatures + inliner, __float128, wide bitfields + v2ti vector lanes + struct members); SKIP-TARGET:int128 eliminated, make test-isa128 144/144.

## 2026-11-06 — Updated `abi-sysv-x86_64.md`
- Sprint 115m: external float/float-Complex call ABI — raw 32-bit boundary ops, one-register _Complex float, %al variadic FP-count in both emitters

## 2026-11-06 — Updated `ir-and-regalloc.md`
- Sprint 115m: raw FP ABI-boundary ops (OP_VLOADSS_RAW/OP_VSTORESS_RAW/OP_CVTTSD2SS); opcode count 166

## 2026-11-06 — Updated `frontend-and-types.md`
- Sprint 115m: function-pointer parameter prototypes (fn_params) kept by both param parsers via declarator re-parse; typeinfo_to_zero_cc_type rebuild

## 2026-11-06 — Updated `c-torture-gate.md`
- Sprint 115m: PASS 3740 held (in-sprint float-funcptr regressions fixed; 115l float-Complex external residual resolved)

## 2026-11-06 — Updated `sanitizer-roadmap.md`
- Phase 1 (signed-integer-overflow) IMPLEMENTED: -fsanitize=undefined, OP_OVF_TRAP, x86-64 both emitters, bare ud2 trap, UAC check width, make test-san gate; open decisions resolved; three width-encoding bugs + two pre-existing follow-ups recorded (4-as-built)

## 2026-11-06 — Updated `ir-and-regalloc.md`
- OP_OVF_TRAP added (167th opcode): check-metadata width usage, adjacency/emitter-exclusion contract, pass conservatism, x86-only scope guard; width-field note updated

## 2026-11-06 — Updated `build-and-verification.md`
- Added make test-san (tools/san_sweep.py, test/san/): zero_san flag-ON soundness gate -O0..-O3 JIT+AOT + cross-ISA qemu smoke

## 2026-11-06 — Updated `sanitizer-roadmap.md`
- Retracted pre-existing issue 2 (unsigned long + negative sum): verified not a bug against gcc (correct 2^64-116 computed in all modes); issue 1 attribution refined (IR correct, RISC-V regalloc/emit layer)

## 2026-11-06 — Updated `ir-and-regalloc.md`
- Sprint 117: ABI parameter pre-coloring (LiveInterval.fixed_reg, entry-liveness, conflict-check generalization, spans/clash escape hatches with guard intervals) — fixes the RISC-V int*long slot-clobber miscompile on all 4 ISAs

## 2026-11-06 — Updated `sanitizer-roadmap.md`
- Sprint 117: pre-existing issue 1 (RISC-V int*long multiply) resolved via parameter pre-coloring; mul_il case restored in cross-ISA smoke

## 2026-11-06 — Updated `ir-and-regalloc.md`
- Sprint 118: Type tags on IR (Slice 1)

## 2026-11-06 — Updated `build-and-verification.md`
- Sprint 118: Type-tag verifier gate

## 2026-11-06 — Updated `ir-and-regalloc.md`
- Sprint 119 (Slice 2): codegen-side tag readers - mark-first extend with tag-driven zero_san clean-value deferral, mark-first DIV/MOD signedness (tag fallback only silent-mark + width>=4, per C promotion; c-torture 20030128-1.c), OVF check width tag-confirmed, branchless scratch tag stamping, verifier I9 coverage stat

## 2026-11-06 — Updated `optimization-passes.md`
- Sprint 119 (Slice 2): branchless select scratch temps tagged INT(8); constant-fold DIV/MOD signedness via the shared tag reader

## 2026-11-06 — Updated `build-and-verification.md`
- Sprint 119 (Slice 2): type-tag verifier I9 unmarked-narrow-op population stat; corpus 152 files

## 2026-11-07 — Updated `ir-and-regalloc.md`
- Sprint 120 (Slice 3): address-form complex/vector tags carry the resolved element size (was PTR); verifier I10 checks a complex/vector temp is never the dest of a scalar FP/128 value op (115l/113 bug class). Re-scoped the remaining Slice-3 items (producer flags = frontend state machine codegen reads nowhere; complex esz = frontend-resolved, now recorded in the tag; retire Instr.width = retracted, per-op parameter + bit-width case)

## 2026-11-07 — Updated `frontend-and-types.md`
- Sprint 120 (Slice 3): complex/vector rvalue temps tagged complex/vector with element size; I10 enforces address-form (never a scalar FP/128 dest)

## 2026-11-07 — Updated `build-and-verification.md`
- Sprint 120 (Slice 3): type-tag verifier I10 (complex/vector address-form) + element-size tagging; 152 files

## 2026-11-07 — Updated `frontend-and-types.md`
- Sprint 121 (prototype unification): direct-call and __builtin_apply parameter resolution consolidated into one canonical accessor zero_cc_effective_call_params (+ zc_call_pointee_typeinfo) in jit/type_info.h - the function table is the single source of truth for a call's argument layout, pointee TypeInfo the fallback (NULL node disables the fallback, preserving __builtin_apply's () => 0-params semantics). No TypeInfo/fn_params back-fill (shared-type mutation risk; value-flow back-fill deferred)

## 2026-11-07 — Updated `frontend-and-types.md`
- Sprint 122 Stage 1: parameter-parser consolidation — the parenthesized-declarator top-level path now captures a VLA parameter's dimension expression into the surviving dim_arena/param_dim_exprs (matching the legacy plain-name path), so sizeof(a[0]) yields the runtime row size. Conversion pattern Stage 2 reuses. Regression test/jit/vla_param_paren.c.

## 2026-11-07 — Updated `frontend-and-types.md`
- Stage 2 SHIPPED: plain-name functions route through the declarator stack (want_param_zt canonical param types, K&R pre-scan, legacy fallback on terminal-position/param_total>16/!param_list_complete); parity gaps burned down (long double 16/16, _Complex both positions, storage classes, per-star-level ptr qualifiers, const array dims vs VLA, struct/union param members). Full c-torture gate clean.

## 2026-11-07 — Updated `build-and-verification.md`
- make asan fully green (180/180): instance teardown frees, pool-resident fn_params, member-array ownership registry, LICM loop-table frees.

## 2026-11-07 — Updated `frontend-and-types.md`
- Stage 3 param-parser parity burn-down: 51 -> 5 legacy-fallback hits (zero on PASS-baseline files; 991213-2 wrapped-name quick-scan off-by-one fixed)

## 2026-11-07 — Updated `c-torture-gate.md`
- ZC_FB_TRACE fallback-sweep diagnostic documented

## 2026-11-07 — Updated `frontend-and-types.md`
- Stage 4: legacy prototype parser retired - declarator stack is the sole prototype parser (plan item #3 complete)

## 2026-11-07 — Updated `c-torture-gate.md`
- 2b legacy-fallback sweep section marked historical (Stage 4 deleted the fallback)

## 2026-11-07 — Updated `frontend-and-types.md`
- Sprint 123: 115l float-Complex external residual verified resolved; arrow-on-array note updated (stale REJECT note cleared)

## 2026-11-07 — Updated `frontend-and-types.md`
- Sprint 124: fnptr-member star topology (innermost star of each (* group is the fnptr layer; void (**a)(void) fixed) + persistent zero_cc_type_to_typeinfo struct memo (4GB arena bloat / 32-bit annotation truncation Heisenbug fixed; sqlite3.c compiles clean)

## 2026-11-07 — Updated `build-and-verification.md`
- Sprint 124: project-differential compile gate (make test-project-diff / tools/project_diff.py; cJSON + zlib + sqlite3.c, 54/54 TU-levels at -O0..-O3)

## 2026-11-08 — Updated `ir-and-regalloc.md`
- Sprint 125: run/matches gate + 9-16B struct-deref address fix, casted fn designators, weak symbols, struct stat, missing POSIX decls

## 2026-11-08 — Updated `global-data-relocs.md`
- Sprint 125: run/matches gate + 9-16B struct-deref address fix, casted fn designators, weak symbols, struct stat, missing POSIX decls

## 2026-11-08 — Updated `multi-tu.md`
- Sprint 125: run/matches gate + 9-16B struct-deref address fix, casted fn designators, weak symbols, struct stat, missing POSIX decls

## 2026-11-08 — Updated `build-and-verification.md`
- Sprint 125: run/matches gate + 9-16B struct-deref address fix, casted fn designators, weak symbols, struct stat, missing POSIX decls

## 2026-11-08 — Updated `ir-and-regalloc.md`
- Sprint 126: floating-point compound assignment (a[i] += x / *p += x) lowering rule - native-width vloadss/vloadsd + scalar FADD, not an integer deref+add on IEEE-754 bits (sqlite3AtoF dekkerMul2 REAL-corruption root cause)

## 2026-11-08 — Updated `optimization-passes.md`
- Sprint 126: LICM instr_has_moving_side_effects now lists OP_VSTORE/VSTORESS/VSTORESD (memory writes must not be hoisted; defensive alongside the integer stores + OP_FSTORE)

## 2026-11-08 — Updated `frontend-and-types.md`
- Document continue inside switch resolution for shell.c quickscan

## 2026-11-08 — Updated `ir-and-regalloc.md`
- Sprint 128: struct ternary and comma expressions address-form lowering

## 2026-11-08 — Updated `optimization-passes.md`
- Sprint 128: inlined callee parameter caller-local shadowing invariant

## 2026-11-08 — Updated `multi-tu.md`
- Multi-TU static local mangling and JIT atexit lifecycle

## 2026-11-08 — Updated `frontend-and-types.md`
- Zero-initialize StructField in type_add_field_ext

## 2026-11-08 — Updated `frontend-and-types.md`
- Sprint 130/131: C23 completion Phase 0 (-std= dialect plumbing + __STDC_VERSION__) and true/false keywords (C23 6.4.4.1, dialect-gated revert to TK_IDENT outside c23/gnu23) + constexpr (C23 6.7.2.4, data-only, gcc-15 diagnostic); sizeof(true) _Bool type fix

## 2026-11-08 — Updated `frontend-and-types.md`
- Sprint 132: unsized-array bound inference from top-level [N] designators (C99 6.7.8p12 / C23 6.7.10) - zc_designator_max_index() probe + bound floor at both file-scope and local-scope sizing sites; regression test/jit/designator_array_size.c

## 2026-11-08 — Updated `architecture-pipeline.md`
- Sprint 133: #warning directive (C23 6.9.1) - preprocessor emits warning: #warning "text" (raw directive text); #pragma GCC diagnostic -Wcpp/-Werror keys suppress/escalate; regression test/jit/warning_directive.c

## 2026-11-08 — Updated `frontend-and-types.md`
- Sprint 134: dependent typeof param types (param_zt_names table in the declarator stack) + multi-declarator __label__ lists

## 2026-11-08 — Updated `architecture-pipeline.md`
- Sprint 134: #error directive (C89 6.10.1) now handled in the preprocessor - emits error: #error <arg> and fails the build

## 2026-11-08 — Updated `build-and-verification.md`
- Sprint 134: make test-c23 gate (24/24 vs gcc-15) + opt_sweep baseline probe (uncompilable-while-gcc-builds is now a FAIL)

## 2026-11-08 — Updated `inline-assembly-roadmap.md`
- Add integrated inline assembly roadmap (Phase 1 AOT, Phase 2 JIT Integrated Assembler)

## 2026-11-08 — Updated `build-and-verification.md`
- Document developer tooling requirements (GCC 15, QEMU, musl cross-wrappers, tmux)

## 2026-11-08 — Updated `ir-and-regalloc.md`
- Sprint 135: OP_ASM + IRAsmArgsArena side table (remapped through LICM/branchless/DCE arena rebuilds); LRA asm operand support: no_spill, fixed-letter pre-coloring in the hardware index space, forbidden_mask clobber exclusion, post-allocation clobber spill pass (def-sensitive pending-return check); regalloc_add_interval now initializes no_spill (latent stale-field bug fixed)

## 2026-11-08 — Updated `optimization-passes.md`
- Sprint 135: OP_ASM barrier contract - CSE/copy-prop reset their block tables at OP_ASM (volatile and memory clobber); GVN mf_reset; mem2reg/LICM/DCE already barrier-safe via side-effect treatment

## 2026-11-08 — Updated `build-and-verification.md`
- Sprint 135: add make test-asm (tools/asm_diff.py) - inline-asm Phase 1 differential gate on the -S text path, -O0..-O3, vs host gcc

## 2026-11-08 — Updated `architecture-pipeline.md`
- Sprint 135: AST-to-IR now 168 opcodes + IRAsmArgsArena side table for OP_ASM inline-asm state

## 2026-11-08 — Updated `c-torture-gate.md`
- Sprint 135: baseline ratcheted to PASS 3,747 (execute/920721-4.c SKIP-C89->PASS via the Sprint 134 multi-name __label__ fix)

## 2026-11-08 — Updated `inline-assembly-roadmap.md`
- Sprint 135: Phase 1 (x86-64 AOT text) implemented - OP_ASM lowering, LRA operand constraints, #APP/#NO_APP emission, make test-asm gate 12/12

## 2026-11-08 — Updated `inline-assembly-roadmap.md`
- Sprint 136: Phase 2 x86-64 integrated inline assembler (JIT and raw AOT)

## 2026-11-08 — Updated `ir-and-regalloc.md`
- Sprint 136: OP_ASM machine code emitter vtable hook (emit_inline_asm_mc)

## 2026-11-08 — Updated `inline-assembly-roadmap.md`
- Sprint 137: Phase 3 asm goto & dialect alternative support

## 2026-11-09 — Updated `frontend-and-types.md`
- Sprint 138: SKIP-C89 strictness burn-down - complex integer struct/union members, flexible pointer-array members, permissive pointer conversion, wide string literal initializers, sizeof of subscripted string literals, inline/auto on nested fns (13 c-torture tests unblocked)

## 2026-11-09 — Updated `build-and-verification.md`
- Sprint 138: opt-sweep gate integrity - include paths for sweep compiles, explicit embedding-test skips, virtual <elf.h> completion

## 2026-11-09 — Updated `c-torture-gate.md`
- Sprint 138: baseline ratcheted PASS 3747 -> 3760 (SKIP-C89 43 -> 30, 13 strictness-burn-down tests, 0 regressions)

## 2026-11-09 — Updated `inline-assembly-roadmap.md`
- Complete Inline Assembly Phase 4 (File-scope asm & Multi-ISA AOT)

## 2026-11-09 — Updated `c-torture-gate.md`
- Sprint 141: c-torture reference made MANDATORY gcc-15 (per-test -std dialects pass through); baseline re-verified and ratcheted PASS 3760 -> 3762 (+uabs-1/pr119291/stpncpy-chk/pr123703), 3 honest SKIP-C89 bucket-moves (asmgoto-3, pr98096, pr117432), NO-REF 26 -> 23, REF-BUG 8 -> 6

## 2026-11-09 — Updated `build-and-verification.md`
- Sprint 142: ISA gate reference oracles moved to gcc-15 (test-isa128 ref builds + x86-64 link; musl-gcc-x86_64 wrapper rebuilt with --ccbin gcc-15); cross targets keep the installed cross gcc (no cross gcc-15 builds exist)

## 2026-11-09 — Updated `build-and-verification.md`
- Sprint 143: remove host-glibc dependency via vendored static musl + self-hosting dlfcn

## 2026-11-09 — Updated `zero-rt.md`
- Sprint 143: document self-hosting dlfcn reading /proc/self/exe for static musl builds

## 2026-11-09 — Updated `build-and-verification.md`
- Sprint 143: JIT far-external-call trampoline pool (ff 25 0 + abs64) in the RX mapping; in-process JIT needs no jit_mode

## 2026-11-09 — Updated `zero-rt.md`
- Sprint 143: dlfcn self-hosting note (unchanged file, timestamp bump)

## 2026-11-09 — Updated `own-linker.md`
- Sprint 144: own linker gains the x86-64 far-rel32 detour-thunk pool (far call/jmp re-aimed at 14-byte ff25+abs64 slots; far rip-relative data refs hard-error) and a static-PIE link (--zerocc-link-pie, x86-64: ET_DYN base-0 layout, R_64->RELATIVE .rela.dyn, RWX first PT_LOAD, 95-byte self-relocating _start stub that mprotects RX and applies absolute writes; pinned by test/linker/far_thunk.c + test/linker/pie_test.c)

## 2026-11-09 — Updated `zero-rt.md`
- Sprint 144: Add complex.c (__divdc3 MIT clean-room) and document dual-path threading architecture (musl pthreads vs zero_rt C11 threads.h)

## 2026-11-09 — Updated `own-linker.md`
- Sprint 145: RV32 own linker & zero_rt_riscv32.a (all 4 target ISAs complete under --zerocc-link)

## 2026-11-09 — Updated `zero-rt.md`
- Sprint 145: RV32 zero_rt_riscv32.a and pointer-size agnostic heap/os

## 2026-11-09 — Updated `zero-rt.md`
- Sprint 146: C11 <threads.h> multithreading runtime, __zerocc_clone intrinsic, futex mutex/cond, pthread shims, and cross-ISA verification

## 2026-11-09 — Updated `zero-rt.md`
- Sprint 147: Cross-ISA stack protection (-fstack-protector) canary guard and failure handling

## 2026-11-09 — Updated `own-linker.md`
- Sprint 148: Native ar archive writer (ar_writer.c) and self-contained runtime archive generation

## 2026-11-09 — Updated `zero-rt.md`
- Sprint 148: zero_rt archives built using zerocc --ar rcs, eliminating host ar dependency

## 2026-11-09 — Updated `optimization-passes.md`
- Sprint 149: Dominator & Post-dominator CFG dataflow engine (cfg_idom, cfg_post_idom, dominance queries, LoopAnalysisState integration)

## 2026-11-09 — Updated `build-and-verification.md`
- Sprint 149: Add cfg_verifier.py checks 6 and 7 (dominator and post-dominator verification)

## 2026-11-10 — Updated `optimization-passes.md`
- Sprint 150: Loop unrolling (full unroll of constant-trip loops, -O3, plan item 3 Phase 1)

## 2026-11-10 — Updated `ir-and-regalloc.md`
- Sprint 151: LRA clamp/restore defect hunt conclusive - NOT reproducible (branchy clamp restored in shadow: vprintf-1 gcc-matching at -O0..-O3 JIT/AOT/text; 240+ variants clean; elision site provably safe). Treated as incidentally fixed by Sprints 109/117/135; pinned by test/jit/lra_clamp_restore.c. Side finding: () now a parse error (gcc-parity) + test/diag/16_empty_paren_expr.c.

## 2026-11-10 — Updated `ir-and-regalloc.md`
- Sprint 151b: Temp-ID widening to 32-bit and liveness-based renumbering pass

## 2026-11-10 — Updated `isa-backends.md`
- Sprint 151b: RISC-V text comparison flag materialization and text-AOT FP spill fixes

## 2026-11-10 — Updated `host-runtime-and-portability.md`
- Host Runtime, In-Process Dynamic Loading & Portability Architecture (static-musl, dynlink.c adaptation, freestanding/baremetal, macOS/Windows/BSD)

## 2026-11-10 — Updated `ir-and-regalloc.md`
- Sprint 151c: IR cleanup - removed IRCallArgs side table, call args now travel inline via OP_CALL_ARG pseudo-instructions

## 2026-11-10 — Updated `frontend-and-types.md`
- Sprint 152: burn down Type System Hardening #4 (local wchar_t[] = L"..." whole-string init and dot-on-array d.x rejection)

## 2026-11-10 — Updated `ir-and-regalloc.md`
- Sprint 152: fix Sprint 151c/151b OP_CALL/OP_SYSCALL/OP_CLONE OP_CALL_ARG and temp_dest arg_count invariants

## 2026-11-10 — Updated `host-runtime-and-portability.md`
- Sprint 153: pre-baked .rodata symtab for self-hosting dlfcn (Host Runtime #11 Phase 1); /proc/self/exe now fallback-only

## 2026-11-10 — Updated `ir-and-regalloc.md`
- Sprint 153: struct assignment expressions (>8B) yield the destination address (chained-assign c = a = y fix, c-torture pr71109)

## 2026-11-10 — Updated `optimization-passes.md`
- Sprint 153: inlined non-void body fallthrough materializes the result temp from VREG_0 (pr37913/20080613-1/20001124-1)

## 2026-11-10 — Updated `ir-and-regalloc.md`
- Sprint 153: removed lower_stmt_if temp-counter rewind (Sprint-89 churn-budget relic) - next_temp_id stays monotonic through lowering; renumber pass compacts

## 2026-11-10 — Updated `optimization-passes.md`
- Sprint 153: inlined-call result-temp definition invariant - fallthrough AND inlined void returns materialize VREG_0 (c-torture compile/pr39394: ternary over inline void calls)

## 2026-11-10 — Updated `ir-and-regalloc.md`
- Sprint 154: Fold IRAsmArgs side table into the instruction stream as OP_ASM_ARG/OP_ASM_LABEL pseudo-instructions (172 opcodes, ir_asm_args_collect, IRAsmArgsArena removed)

## 2026-11-11 — Updated `ir-and-regalloc.md`
- Sprint 155: VREG/TEMP_NONE decoupling (VREG_* tokens carry VREG_TAG_BIT 0x40000000, user temps [16,0x40000000), TEMP_NONE 0x7FFFFFFF); zc_temp_is_*/zc_vreg_* are the sanctioned classifiers; invariant to always pass VREG_* tokens not raw literals (struct-return secondary-chunk bug); position-aware lu_resolve_const/resolve_const for renumber-soundness.

## 2026-11-11 — Updated `host-runtime-and-portability.md`
- Sprint 155: self-hosting dlfcn dlopen/dlsym/dlclose/dlerror marked visibility(hidden) so a dynamic (ASan) build does not interpose the host libc's dlfcn (ASan runtime startup probe crash); static build unaffected.

## 2026-11-11 — Updated `optimization-passes.md`
- Sprint 156: partial loop unroll (factor 2/4) + remainder peel for runtime-bound loops; CSE-tolerant increment trace; LU_MAX_PARTIAL_BODY; expect-partial gate markers (24/24)

## 2026-11-11 — Updated `optimization-passes.md`
- Sprint 156: added the lu_is_enclosed re-entry soundness guard (nested-loop counter carryover, c-torture execute/20041213-2) and the unroll_part_nested rejection pin (corpus 15 -> 25)

## 2026-11-11 — Updated `build-and-verification.md`
- Sprint 157: RV32 musl-cross prefix un-hardcoded (ZC_RV32_MUSL / in-tree binary-relative discovery, committed riscv32 prefix); setup_musl_cross.sh machine-relative defaults

## 2026-11-11 — Updated `abi-sysv-x86_64.md`
- Sprint 158: external ABI interop gate + System V struct-classification fixes. 9-16B per-8-byte-unit class merge (SSE/SSEup) for args/returns; >16B by-value struct args as System V MEMORY args (caller stack, range metadata for >32 chunks, dynamic-SP rebasing); OP_CALL.imm carries arg0/arg1 stack positions (IR_CALL_ARG01_REG); x86-64 variadic conformance: glibc va_list pointer decay, named memory-arg accounting in va_start, va_arg overflow-value model for >16B, SSEup returns always RAX (c-torture pr92904, va-arg-4, stdarg-3, vprintf-1); mixed int/float compound-assignment usual arithmetic conversions.

## 2026-11-11 — Updated `build-and-verification.md`
- Sprint 158: new make test-abi-interop gate (bidirectional zerocc.o <-> gcc.o interop, 15 scenarios x 3 binaries x -O0/1/2) added to the verification matrix and the mandatory-gate list.

## 2026-11-11 — Updated `c-torture-gate.md`
- Sprint 159: clause-aware DejaGnu target evaluation (dg-options/dg-do/dg-skip-if/dg-error { target } clauses + EFFECTIVE_TARGETS + dg-skip-if options arg); REF-BUG build-failure classification; NO-REF 23 -> 1; PASS 3762 -> 3775; baseline ratcheted

## 2026-11-11 — Updated `ir-and-regalloc.md`
- Sprint 159: __builtin_{add,sub,mul}_overflow{,_p} corrected to the GCC model (own-signedness operands, both-unsigned domain, exact-result-vs-r-range; 128-bit-precision limit tests for signed-domain mul; OF analysis for add/sub)

## 2026-11-11 — Updated `c-torture-gate.md`
- Sprint 160: __builtin_issignaling + C23 _FloatN types/literals + sNaN-preserving 4-byte FP load/store; 6 issignaling tests PASS (SKIP-REFSEM -> PASS), 3 honestly SKIP-TARGET (float16/bfloat16/float128x runtime); -fsignaling-nans un-skipped; PASS 3775 -> 3781 (all-time high); also repaired the file truncated in the Sprint 159 commit (restored from d1612a8 + ported 159/160 bucket rows)

## 2026-11-11 — Updated `frontend-and-types.md`
- Sprint 160: C23 _FloatN type specifiers (all resolution paths + K&R guard) and float-literal width suffixes (lexer bits 4-7, semantic width-before-f-fallback); __builtin_{inf,nan,nans}* semantic typing

## 2026-11-11 — Updated `ir-and-regalloc.md`
- Sprint 160: sNaN-preserving ir_emit_vstoress/vloadss (moved to ast_lowering_builtin_helpers.c, ISA-uniform IR fixups: float quiet bit 22 / double quiet bit 51) + __builtin_issignaling lowering; structure trap: the converting load must always run, fixup is the conditional tail

## 2026-11-11 — Updated `sanitizer-roadmap.md`
- Sprint 161: zero_san signed-overflow check extended to ++/-- and compound assignment (+= -= *=); §4b-as-built records the shared UAC width rule, the three entry points, and the deliberate false-negative exclusions.

## 2026-11-11 — Updated `ir-and-regalloc.md`
- Sprint 161: OP_OVF_TRAP coverage extended to ++/-- and compound assignment (new bullet documenting zc_ovf_uac_width + the three entry points).

## 2026-11-11 — Updated `sanitizer-roadmap.md`
- Sprint 161 correction: array-element lvalues (arr[i], a[i][j], p[i]) ARE checked at the element type (they carry the element TypeInfo) — the 'not checked / false-negative' claim was wrong; only a decayed array in pointer arithmetic is excluded. Added san_trap_arr_elem regression test.

## 2026-11-11 — Updated `ir-and-regalloc.md`
- Sprint 161 correction: array-element lvalues are checked at the element width (element TypeInfo), not skipped; only decayed-array pointer arithmetic is excluded.

## 2026-11-12 — Updated `sanitizer-roadmap.md`
- Sprint 163 plan: cross-ISA OP_OVF_TRAP (aarch64/riscv64/riscv32) design, gate, pitfalls (§4c)

## 2026-11-12 — Updated `sanitizer-roadmap.md`
- Sprint 163: cross-ISA OP_OVF_TRAP as-built (aarch64/riscv64/riscv32-w4), hooks, trap encodings, gate

## 2026-11-12 — Updated `ir-and-regalloc.md`
- Sprint 163: OP_OVF_TRAP non-x86 operand/imm form + ISA hooks

## 2026-11-12 — Updated `sanitizer-roadmap.md`
- Sprint 164: riscv raw-path gap = RV64 lui+addi immediate miscompile (addiw fix); rv32 width-8 blocked on missing rv32 i64 lowering (§4d)

## 2026-11-12 — Updated `build-and-verification.md`
- Document stale-binary branch-switch/worktree guidance and make rebuild best practice

## 2026-11-12 — Updated `sanitizer-roadmap.md`
- Sprint 166 follow-on: zero_san div-by-zero / rem-by-zero / shift-count checks on all 4 ISAs (pre-op placement, per-ISA emitters, cross-ISA gate corpus, aarch64 raw udiv miscompile fix); documented the pre-existing cross-ISA -O2 f64loop issue

## 2026-11-12 — Updated `sanitizer-roadmap.md`
- Sprint 167: -fsanitize-trap runtime report (shim __zerocsan_report, all 4 ISAs, raw+text, sweep asserts message+signal) + rv32 musl libgcc-shim __*di3 single-provider link fix

## 2026-11-12 — Updated `sanitizer-roadmap.md`
- Sprint 168: OVF-check live-operand clobber fixed (f64loop -O2/-O3 cross-ISA miscompile) - check temporaries moved to LRA-unallocated scratch (x16/x17, t3/t4), shift-count bound t0->t4, cross sweep now -O0..-O3

## 2026-11-12 — Updated `sanitizer-roadmap.md`
- Sprint 169: -fsanitize=leak freestanding atexit leak report shipped (no-codegen heap walk, exit 23, zeroc_rt_leak_ignore, link-time entry-wrapper enablement) + latent own-linker multi-object BSS-overlap fix; new section 4h

## 2026-11-12 — Updated `own-linker.md`
- Sprint 169: BSS merge invariant (NOBITS cursor advance) documented; entry_wrapper routing for the -fsanitize=leak leak wrapper

## 2026-11-12 — Updated `zero-rt.md`
- Sprint 169: heap.c atexit leak report + zeroc_leak_main_wrapper entry documented

## 2026-11-12 — Updated `isa-backends.md`
- Sprint 170: Phase 1 RV32 i64 (64-bit pair arithmetic, core ops, dispatch & frontend lowering)

## 2026-11-12 — Updated `rv32-i64-roadmap.md`
- Create RV32 64-bit integer support roadmap (Phase 1-4 architecture)

## 2026-11-13 — Updated `rv32-i64-roadmap.md`
- Complete Phase 1 of RV32 64-bit integer support

## 2026-11-13 — Updated `rv32-i64-roadmap.md`
- Sprint 172: Phase 2 RV32 i64 ABI and ILP32 long distinction

## 2026-11-13 — Updated `rv32-i64-roadmap.md`
- Sprint 173: Phase 3 RV32 i64 64-bit div/rem via libgcc and GPR64 spill displacement fix

## 2026-11-13 — Updated `rv32-i64-roadmap.md`
- Phase 4: rv32 64-bit sanitizer width-8 checks

## 2026-11-13 — Updated `sanitizer-roadmap.md`
- Phase 4: rv32 64-bit sanitizer width-8 checks

## 2026-11-13 — Updated `ir-and-regalloc.md`
- Sprint 175: churn-proof test (131,093 churned ids -> peak-live 34) for the liveness renumber pass + ZC_RENUMBER_DEBUG probe; retired the stale 'caps at 65,534 total-allocated' cap claim and dangling Calibration&scale reference

## 2026-11-13 — Updated `build-and-verification.md`
- Sprint 176: -E preprocessor differential gate (tools/verify/preproc_diff.py, make test-preproc) — gcc-15 differential over test/preproc/ (18 cases), ratcheted baseline; fixed C11 6.10.3.1p2 hash-before-expansion, ## token fusion, GNU comma-drop no-paste, splice newline/__LINE__ parity, param-list splice infinite loop, -E pragma retention

## 2026-11-13 — Updated `build-and-verification.md`
- Sprint 177: differential fuzzing gate (tools/fuzz/fuzz_diff.py, make test-fuzz) — seeded random-C self-checking programs (Python model of the same AST, UB-free) differential-executed vs gcc-15 at -O0 AOT+JIT, ratcheted test/fuzz/ baseline; 106/106; fixed lower_stmt_decl dangling s.str segfault (aux.step identity) and unsigned-64 -> signed-__int128 sign-extension (4 sites, C 6.3.1.3 source-signedness rule)

## 2026-11-13 — Updated `frontend-and-types.md`
- Sprint 177: 64->128 widening follows the SOURCE expression's signedness (C 6.3.1.3) - all four GPR128 widen sites (128-bit local store, non-inlined + inlined return, explicit cast) now use zero_cc_expr_int_info on the source; regression test/jit/int128_unsigned_widen.c (fuzz seed 20261137)

## 2026-11-13 — Updated `perf-measurements.md`
- Sprint 178: compile-performance budget gate (make test-perf, tools/verify/perf_budget.py) - ratcheted wall-time + per-pass budgets over an increasing-size corpus (bench, churn, cJSON, deflate, sqlite3, pinned 20-file c-torture sample); tolerance design: wall 50% (host load), per-pass max(40%, 3ms) after measuring +-20% in-process jitter on the big single-function workloads (GVN on churn: 6.5-10.6ms over 12 runs); first ratchet 20/20 within budget

## 2026-11-13 — Updated `build-and-verification.md`
- Sprint 178: make test-perf compile-performance budget gate section (tools/verify/perf_budget.py + test/perf/baseline.json) - corpus, two-metric design (wall 50% / per-pass max(40%,3ms)), median-of-5-7 methodology, ratchet semantics, run-after guidance

## 2026-11-13 — Updated `frontend-and-types.md`
- Implemented C23 auto type deduction and constexpr functions (CTFE) with semantic-analysis integration

## 2026-11-13 — Updated `frontend-and-types.md`
- Added auto type deduction cases to C23 differential gate (tools/c23/test_c23.py)

## 2026-11-13 — Updated `frontend-and-types.md`
- Extended CTFE to support if/else, while, for loops, blocks, local variables, and assignments in constexpr function bodies

## 2026-11-13 — Updated `frontend-and-types.md`
- Support floating-point evaluation and local variables in CTFE bodies

## 2026-11-13 — Updated `frontend-and-types.md`
- C23 #embed parameters, __has_embed, __has_c_attribute, #elifdef/#elifndef, attribute grammar, and stddef.h additions

## 2026-11-13 — Updated `dwarf-debug-info.md`
- Sprint 179: DWARF 4 debug information (-g) for GDB/LLDB

## 2026-11-14 — Updated `frontend-and-types.md`
- Add pointer, string literal, and array support in C23 constexpr CTFE (ZC_CV_PTR)

## 2026-11-14 — Updated `architecture-pipeline.md`
- Split all .c files >2,500 lines into focused translation units (preprocessor_directives.c, ctfe.c, ast_lowering_ctrl.c, ast_lowering_lvalue.c, ast_lowering_mc_call.c, x86_64_ext.c, plus helpers moved to ast_lowering_builtin_helpers.c, init_common.c, compile.c, riscv32.c) and resolve OP_CALL variadic %al and AArch64 x3-x7 TODOs

## 2026-11-14 — Updated `host-runtime-and-portability.md`
- Ship zero_rt/dlfcn/dynlink.c Phase 2 in-process ELF64 .so dynamic loader (exact PT_LOAD mapping, PT_DYNAMIC/DT_GNU_HASH/DT_HASH lookup, RELA relocations, DT_INIT_ARRAY constructors, test/unit/dlfcn_dynlink.c)

## 2026-11-14 — Updated `host-runtime-and-portability.md`
- Host Runtime #11 Phase 3: Search Paths, Recursive DT_NEEDED Dependencies, and GNU Symbol Versioning

## 2026-11-14 — Updated `host-runtime-and-portability.md`
- Document ZeroCC differentiator: in-process dynamic loading in static host vs glibc, musl, and Clang

## 2026-11-14 — Updated `host-runtime-and-portability.md`
- Document host cache independence: direct filesystem walk without /etc/ld.so.cache or .path dependency

## 2026-11-14 — Updated `host-runtime-and-portability.md`
- Document trade-off on /etc/ld.so.conf.d snippets and non-standard vendor directory resolution patterns

## 2026-11-14 — Updated `host-runtime-and-portability.md`
- Add Section 2.2: Loading shared libraries and proprietary drivers with feature table and verified X-Macro example

## 2026-11-14 — Updated `host-runtime-and-portability.md`
- Expand Section 2.2 with all 4 shared library loading patterns (ORIGIN layout, X-Macros, environment fallback, and build-time dynamic link)

## 2026-11-14 — Updated `dwarf-debug-info.md`
- Support composite DWARF types: structs, unions, enums, typedefs, bitfields, and 128-bit types

## 2026-11-14 — Updated `host-runtime-and-portability.md`
- Document Dynamic Loading Phases 4-6 roadmap (POSIX completeness, multi-ISA relocations, AOT packaging, Windows/macOS/baremetal portability)

## 2026-11-14 — Updated `host-runtime-and-portability.md`
- Ship Dynamic Loading Phase 4 (POSIX completeness: dladdr, dlsym RTLD_NEXT, destructors/munmap, explicit path override)

## 2026-11-14 — Updated `host-runtime-and-portability.md`
- Sprint 182: Phase 5 Multi-ISA Dynamic Loading across Backends (x86-64, AArch64, RISC-V 64, RISC-V 32)

## 2026-11-14 — Updated `build-and-verification.md`
- Sprint 182: add test-dlfcn-isa gate

## 2026-11-14 — Updated `host-runtime-and-portability.md`
- Sprint 183: Phase 6 Standalone Target AOT Packaging & Non-POSIX Portability

## 2026-11-14 — Updated `host-runtime-and-portability.md`
- Document Host vs Target and Target OS Matrix (Android, iOS, Windows)

## 2026-11-14 — Updated `zero-rt.md`
- Document Bare-Metal & Embedded Execution Architecture and BSP layer

## 2026-11-14 — Updated `zero-rt.md`
- Document Custom RTOS Construction Pattern with zero_rt

## 2026-11-14 — Updated `isa-backends.md`
- Document target SIMD invariants, regalloc aliasing, and backend codegen gaps

## 2026-11-14 — Updated `isa-backends.md`
- Document GPU Compute Accelerator Targets (NVIDIA PTX and Khronos SPIR-V)

## 2026-11-14 — Updated `build-and-verification.md`
- Sprint 184: Stage 1 Self-Hosting Audit (100% 76/76 clean compilation under zerocc -c)

## 2026-11-14 — Updated `build-and-verification.md`
- Sprint 184: Stage 2 self-hosted binary zerocc-stage1 built and verified

## 2026-11-15 — Updated `build-and-verification.md`
- Sprint 184: Stage 3 self-hosting fixed-point bootstrap verified (Stage 1 == Stage 2 bit-for-bit)

## 2026-11-15 — Updated `own-linker.md`
- Sprint 184 Stage 4: Own-linker self-hosting, weak symbol override, GOTPCRELX relaxation, and fixed-point convergence

## 2026-11-15 — Updated `build-and-verification.md`
- Sprint 184 Stage 4: Added own-linker stage1/stage2 and test-self-host-ownlink targets

## 2026-11-15 — Updated `isa-backends.md`
- Sprint 185: AArch32 (ARMv7-A) backend, MC emission, and own linker integration

## 2026-11-15 — Updated `isa-backends.md`
- Document target architecture refactoring roadmap (TargetTraits, table-driven regalloc, baremetal LMA/VMA) and decouple GPU PTX/SPIR-V compilation to standalone zero-gpu Python package

## 2026-11-16 — Updated `isa-backends.md`
- AArch32 Phase 2: VFPv3 FP, NEON 128-bit vector, GPR64 64-bit integer operations

## 2026-11-16 — Updated `architecture-pipeline.md`
- AArch32 Phase 2: VFPv3 FP pipeline, NEON 128-bit vector, GPR64 64-bit integer operations in regalloc

## 2026-11-16 — Updated `ir-and-regalloc.md`
- AArch32 Phase 2: GPR64 register class allocation for 64-bit integers (r4-r11 callee-saved pool)

## 2026-11-16 — Updated `build-and-verification.md`
- AArch32 Phase 2: zero_rt 64-bit divide helpers (zc_sdiv64/zc_udiv64/zc_smod64/zc_umod64) for ARMv7-A

## 2026-11-16 — Updated `frontend-and-types.md`
- AArch32 Phase 2: 64-bit integer frontend integration (local/global load/store, param/return handling)

## 2026-11-16 — Updated `isa-backends.md`
- Document AArch32 ARMv7-A backend, AAPCS32 ABI, 64-bit pair lowering, and target-aware pointer sizing

## 2026-11-18 — Updated `isa-backends.md`
- Document AArch32 64-bit multiply, in-instruction MOVW/MOVT addends, AAPCS32 va_arg alignment, and stdio %lld support

## 2026-11-18 — Updated `target-abstraction-roadmap.md`
- Add Multi-ISA Target Architecture & Modular Backend Roadmap

## 2026-11-18 — Updated `target-abstraction-roadmap.md`
- Complete Phases 2-5 of Multi-ISA Target Architecture Refactoring

## 2026-11-18 — Updated `target-abstraction-roadmap.md`
- Complete embedded baremetal CPU support (linker scripts, LMA/VMA separation, boundary symbols, freestanding env, baremetal_test.py)

## 2026-11-18 — Updated `build-and-verification.md`
- Add AArch32 to cross-ISA QEMU gate (78/78)

## 2026-11-18 — Updated `isa-backends.md`
- Sprint 189: 32-bit capturing nested function trampolines for AArch32 and RV32

## 2026-11-18 — Updated `build-and-verification.md`
- Sprint 189: Cross-ISA raw-emitter QEMU gate achieves 80/80 green across all 5 ISAs

## 2026-11-18 — Updated `architecture-pipeline.md`
- Sprint 189: Capturing nested function trampolines across all 5 target ISAs

## 2026-11-18 — Updated `own-linker.md`
- Implement cross-TU dead code stripping (--gc-sections), KEEP directive, and -ffunction-sections/-fdata-sections in own-linker (Sprint 190)

## 2026-11-18 — Updated `isa-backends.md`
- Sprint 179: Multi-ISA SIMD / Vector Pipeline Enhancements (AArch64 NEON & RVV 1.0 MC emission, vector regalloc decoupling)

## 2026-11-18 — Updated `optimization-passes.md`
- Sprint 179: Auto-vectorizer induction classification across SEXT/ZEXT and 16-bit temp space mapping

## 2026-11-18 — Updated `zero-rt.md`
- Implement freestanding baremetal runtime zero_rt_baremetal and MMIO UART driver

## 2026-11-18 — Updated `target-abstraction-roadmap.md`
- Document zero_gpu as separate project with its own repository

## 2026-11-18 — Updated `isa-backends.md`
- Document zero_gpu as separate project with its own repository

## 2026-11-18 — Updated `host-runtime-and-portability.md`
- Add Linux-host PE/COFF Win64 ABI and Mach-O verification plan (T3-Win / T4-Mac)

## 2026-11-21 — Updated `frontend-and-types.md`
- Sprint 194: Anonymous/inline aggregate parameter member semantics and nested qualifier normalization in _Generic

## 2026-11-21 — Updated `isa-backends.md`
- Sprint 194: AArch32 -S text assembly dynamic stack realignment (_Alignas(N > 16)) and large-frame displacement support

## 2026-11-21 — Updated `multi-tu.md`
- Sprint 195: Implement cross-TU link-time optimization (-flto) with Fat-LTO .o/.a support, cross-TU inlining, IPCP, const global propagation, and demand-driven DCE

## 2026-11-22 — Updated `optimization-passes.md`
- Sprint 196 Track 1: Auto-vectorizer pass ordering & hardening

## 2026-11-22 — Updated `isa-backends.md`
- Sprint 196 Track 1: SIMD vendor intrinsics (<immintrin.h> & <arm_neon.h>) and __builtin_zerocc_v* builtins

## 2026-11-22 — Updated `optimization-passes.md`
- Document remainder-loop peeling and extended SIMD arithmetic in auto-vectorizer

## 2026-11-22 — Updated `isa-backends.md`
- Document multi-ISA raw MC vector bitwise emitters

## 2026-11-22 — Updated `target-abstraction-roadmap.md`
- Sprint 198: Phase 1 TargetTraits consolidation across lowering, vectorization, and DWARF

## 2026-11-22 — Updated `isa-backends.md`
- AVX/AVX2 256-bit SIMD emission and auto-vectorization scaling

## 2026-11-23 — Updated `isa-backends.md`
- Sprint 200: AVX-512 foundation with 512-bit ZMM registers, EVEX encoding, and 16-lane auto-vectorization

## 2026-11-23 — Updated `isa-backends.md`
- Document Sprint 201 AVX-512 Opmask / Predication (k0-k7, masked load/store/arith/cmp)

## 2026-11-23 — Updated `isa-backends.md`
- Document Sprint 202 AVX-512 Integer SIMD (__m512i, AVX-512BW, AVX-512DQ)

## 2026-11-23 — Updated `isa-backends.md`
- Document Sprint 203 ARM SVE / SVE2 Scalable Vector Extension

## 2026-11-24 — Updated `isa-backends.md`
- Document Sprint 204 RISC-V Vector Extension (RVV 1.0)

## 2026-11-24 — Updated `isa-backends.md`
- Implement AVX-512 dedicated mask registers and instructions (Sprint 205 - Phase 11)

## 2026-11-24 — Updated `isa-backends.md`
- Phase 12: RISC-V Vector Strided & Indexed Operations (RVV 1.0 vlse/vsse/vluxei/vsuxei)

## 2026-11-24 — Updated `optimization-passes.md`
- Sprint 207: Phase 13 Scalable Loop Auto-Vectorization (RVV vsetvli and SVE whilelt)

## 2026-11-24 — Updated `isa-backends.md`
- Sprint 207: RVV dynamic vl bypass and SVE encoding fixes

## 2026-11-24 — Updated `target-abstraction-roadmap.md`
- Sprint 208: Consolidate target metrics into TargetTraits and clean up ad-hoc ISA checks

## 2026-11-24 — Updated `target-abstraction-roadmap.md`
- Complete Phase 2 table-driven regalloc and Phase 3 decoupled ABI lowering hooks

## 2026-11-24 — Updated `optimization-passes.md`
- Implement SIMD horizontal reduction auto-vectorization

## 2026-11-24 — Updated `optimization-passes.md`
- Implement strided & non-unit stride SIMD auto-vectorization

## 2026-11-24 — Updated `optimization-passes.md`
- Implement SLP superword-level parallelism auto-vectorization

## 2026-11-24 — Updated `own-linker.md`
- Document direct ELF -ffunction-sections/-fdata-sections, 4096 section capacity, and -e/-u roots under --gc-sections (Sprint 213)

## 2026-11-24 — Updated `isa-backends.md`
- Item #16 Phase 2 & 3: Table-driven regalloc and decoupled ABI lowering hooks

## 2026-11-24 — Updated `ir-and-regalloc.md`
- Item #16 Phase 2: Table-driven FP register allocator and scratch reservation

## 2026-11-24 — Updated `optimization-passes.md`
- Sprint 215: LICM Store Hoisting and Loop Fusion / Jamming

## 2026-11-24 — Updated `optimization-passes.md`
- Sprint 216: Loop Unswitching and Loop Peeling

## 2026-11-24 — Updated `optimization-passes.md`
- Document Function Cloning & IPCP Specialization and SIMD Epilogue Vectorization (Sprint 217)

## 2026-11-24 — Updated `isa-backends.md`
- Document Multi-ISA Linker Relocations & ASM Backend Hooks (Sprint 217)

## 2026-11-25 — Updated `optimization-passes.md`
- Sprint 218: Indexed Gather & Scatter SIMD Auto-Vectorization

## 2026-11-25 — Updated `optimization-passes.md`
- Sprint 219: SIMD if-conversion & conditional vectorization (predication and blend via OP_V128_CMP and OP_V128_SELECT)

## 2026-11-25 — Updated `optimization-passes.md`
- Document narrow integer SIMD vectorization (8-bit char and 16-bit short) across x86-64, AArch64, and RISC-V in Sprint 220

## 2026-11-25 — Updated `zero-rt.md`
- Document accelerated string and memory primitives in zero_rt/core/string.c in Sprint 221

## 2026-11-25 — Updated `optimization-passes.md`
- Sprint 222: Loop Collapsing & Outer Loop Auto-Vectorization (opt_loop_collapse.c)

## 2026-11-25 — Updated `optimization-passes.md`
- Sprint 223: LICM Store Hoisting & SROA enhancements (stack-slot invariant address tracking, dedicated accumulator temporaries, multi-exit support, downstream SIMD reduction integration)

## 2026-11-25 — Updated `optimization-passes.md`
- Sprint 224: Advanced SLP Tree Vectorization (multi-expression DAG bundling, topological tree emission, shared leaf load deduplication)

## 2026-11-25 — Updated `optimization-passes.md`
- Sprint 225: Whole-Program IPO / Inlining Expansion & Cross-TU Devirtualization

## 2026-11-25 — Updated `optimization-passes.md`
- Sprint 226-228: Cross-Block GVN, Complex SIMD, and Interprocedural Dead Stripping

## 2026-11-25 — Updated `optimization-passes.md`
- Add TCO, ADCE, SROA, and DSE documentation (Sprints 229-231)

## 2026-11-26 — Updated `optimization-passes.md`
- Sprint 232-234: Loop Idiom Memcpy/Memset, Escape Analysis Heap-to-Stack, General Sibling Calls

## 2026-11-26 — Updated `optimization-passes.md`
- Add Sprints 235 (IVSR), 236 (TBAA), and 237 (SCCP)

## 2026-11-26 — Updated `optimization-passes.md`
- Complete Sprints 238-240: Dead Loop Deletion, Join/Diamond Mem2Reg, Advanced Algebraic & Peephole Simplification

## 2026-11-26 — Updated `c-torture-gate.md`
- Burn down 25 SKIP-C89 tests (33 -> 8); PASS 3781 -> 3806

## 2026-11-26 — Updated `c-torture-gate.md`
- Sprint 242: SKIP-C89 Burn-Down to 3 tests, inline asm =c RCX constraint, multidimensional array param declarators

## 2026-11-26 — Updated `inline-assembly-roadmap.md`
- Sprint 242: Enable fixed register constraint c (%rcx) in inline assembly

## 2026-11-26 — Updated `build-and-verification.md`
- Sprint 243: Add test-lto gate and verify cross-TU Link-Time Optimization

## 2026-11-26 — Updated `build-and-verification.md`
- Sprint 244: Implement Profile-Guided Optimization (-fprofile-generate / -fprofile-use)

## 2026-11-26 — Updated `frontend-and-types.md`
- Sprint 245: C23 wb/uwb suffixes and static compound literals

## 2026-11-26 — Updated `build-and-verification.md`
- Sprint 246: Cross-Platform Native Binary Output (T3-Win PE/COFF)

## 2026-11-26 — Updated `c-torture-gate.md`
- Sprint 247: GCC c-torture SKIP-C89 Final Burn-Down (3 to 0) with variable offsetof, __builtin_shufflevector, and VLA struct dynamic member offsets

## 2026-11-26 — Updated `frontend-and-types.md`
- Sprint 248: ISO C23 #embed & Modern C23 Dialect Completion (empty param lists as void in C23, embed params, typeof_unqual)

## 2026-11-26 — Updated `build-and-verification.md`
- Sprint 249: Windows PE/COFF Toolchain Expansion (.dll, .edata, msvcrt, -mwindows)

## 2026-11-26 — Updated `multi-tu.md`
- Sprint 250: Full Multi-TU In-Memory JIT for Large Projects (SQLite3 Amalgamation directly in RAM)

## 2026-11-26 — Updated `c-torture-gate.md`
- Update c-torture gate statistics: 3,811 PASS / 0 bad / 0 SKIP-C89 (Sprint 247)

## 2026-11-26 — Updated `build-and-verification.md`
- Update project_runs (51/51 JIT + AOT) and Windows PE/COFF verification battery

## 2026-11-26 — Updated `own-linker.md`
- Document Windows PE/COFF (pe_writer) native binary output

## 2026-11-26 — Updated `build-and-verification.md`
- Add macOS Mach-O 64-bit verification battery (Sprint 251)

## 2026-11-26 — Updated `own-linker.md`
- Add macOS Mach-O 64-bit writer documentation (Sprint 251)

## 2026-11-26 — Updated `target-abstraction-roadmap.md`
- Sprint 252: Embedded hardware interrupts (__attribute__((interrupt))) across RISC-V and ARM baremetal targets

## 2026-11-26 — Updated `abi-sysv-x86_64.md`
- Sprint 253: Microsoft x64 Native Calling Convention (ABI_WIN64 / ms_abi / -mabi=ms)

## 2026-11-26 — Updated `frontend-and-types.md`
- Sprint 254: Full ISO C23 Standard Attribute & Enum Syntax Completion

## 2026-11-26 — Updated `own-linker.md`
- Mach-O 64-bit multi-TU native object linking parity

## 2026-11-27 — Updated `sanitizer-roadmap.md`
- Target AddressSanitizer (-fsanitize=address) shadow memory and stack redzones

## 2026-11-27 — Updated `target-abstraction-roadmap.md`
- Sprint 257: Extended GNU Linker Script Support for Baremetal Firmware (MEMORY blocks, AT>, ALIGN, NOLOAD, PROVIDE/PROVIDE_HIDDEN)

## 2026-11-27 — Updated `dwarf-debug-info.md`
- Sprint 258: DWARF 5 Debug Information Architecture (-gdwarf-5, .debug_line_str, .debug_rnglists)

## 2026-11-27 — Updated `target-abstraction-roadmap.md`
- Sprint 259: Windows PE/COFF Multi-TU Native Linking Parity

## 2026-11-27 — Updated `sanitizer-roadmap.md`
- Sprint 260: Target ASan Global Variable Redzones & Multi-ISA Support

## 2026-11-27 — Updated `build-and-verification.md`
- Sprint 261: Linux-Host In-Process Execution Loader for PE32+ and Mach-O 64-bit Binaries (foreign_loader, ms_abi shims, foreign_exec_tests)

## 2026-11-27 — Updated `rv32-i64-roadmap.md`
- Sprint 262: RV32 Variadic Raw-Binary Spilling, Even-Odd Pair Alignment & CRT0 Runtime Fixes

## 2026-11-27 — Updated `isa-backends.md`
- Sprint 263: Windows PE/COFF dynamic linking, import address table (.idata), and __declspec(dllimport/dllexport)

## 2026-11-28 — Updated `optimization-passes.md`
- Sprint 264: 256-bit AVX/AVX2 vector operations, VEX prefix emission, and loop auto-vectorization

## 2026-11-28 — Updated `host-runtime-and-portability.md`
- Record Sprint 265 Mach-O 64-bit dynamic linking and foreign loader dynamic resolution

## 2026-11-28 — Updated `sanitizer-roadmap.md`
- Sprint 266: Full UndefinedBehaviorSanitizer (UBSan) Soundness & Trapping Battery

## 2026-11-28 — Updated `sanitizer-roadmap.md`
- Sprint 268: Target ASan Multi-ISA Raw Emitters

## 2026-11-28 — Updated `frontend-and-types.md`
- Sprint 269: Complete ISO C23 #embed Directive Parameters

## 2026-11-28 — Updated `target-abstraction-roadmap.md`
- Sprint 270: Mach-O Multi-Architecture Universal / Fat Binary Packaging

## 2026-11-28 — Updated `sanitizer-roadmap.md`
- Sprint 271: Target-Side AddressSanitizer (ASan) AArch32 Multi-ISA Completion

## 2026-11-28 — Updated `optimization-passes.md`
- Sprint 272: Whole-Program LTO Dead Global Data Stripping & Const Aggregate Propagation

## 2026-11-28 — Updated `frontend-and-types.md`
- Sprint 273: Modern ISO C23 <stdbit.h> Type-Generic Bit Operations & Builtin Lowering

## 2026-11-28 — Updated `target-abstraction-roadmap.md`
- Sprint 274: Windows PE/COFF Structured Exception Handling (SEH) & Unwind Tables

## 2026-11-28 — Updated `isa-backends.md`
- Sprint 277: AVX-512 encoding differential gate; vpmin/vpmax/vperm ops

## 2026-11-28 — Updated `isa-backends.md`
- Sprint 275 Cortex-M Thumb-2 & Sprint 276 RV32 soft-float

## 2026-11-28 — Updated `frontend-and-types.md`
- Sprint 279 Declarator stack parameter bounds protection

## 2026-11-28 — Updated `isa-backends.md`
- Sprint 278 AVX-512 extensions: float/double min/max, 64-bit int min/max, CD conflict detection, expand/compress

## 2026-11-28 — Updated `own-linker.md`
- Sprint 282/283: PE/Mach-O static archive linking and Cortex-M vector table generation

## 2026-11-28 — Updated `own-linker.md`
- Sprint 284-288: C23 stdckdint, semihosting across 5 ISAs, AVX-512VL 128/256-bit extensions, PE/COFF and Mach-O gc-sections, C23 elifdef/unreachable

## 2026-12-01 — Updated `isa-backends.md`
- Mark AVX-512VL (Sprint 286) as implemented in isa-backends.md; move high-vector-registers/gather-scatter/sae to not-yet-implemented

## 2026-12-01 — Updated `zero-rt.md`
- Add semihosting traps section (Sprint 285) and update complex.c entry to include task 7.1a libgcc replacements (__muldc3, __mulsc3, __mulxc3, __popcountdi2)

## 2026-12-01 — Updated `frontend-and-types.md`
- Add C23 <stdckdint.h> checked arithmetic documentation (Sprint 284)

## 2026-12-01 — Updated `multi-tu.md`
- Fix stale 'DWARF not implemented' note — DWARF 4/5 implemented in Sprint 258

## 2026-12-01 — Updated `ir-and-regalloc.md`
- Correct stale 'dominators not implemented' note — dominators implemented in Sprint 149

## 2026-12-01 — Updated `abi-sysv-x86_64.md`
- Document long-double external ABI and runtime helper convention

## 2026-12-01 — Updated `optimization-passes.md`
- Preserve implicit x87 ABI operations through optimization

## 2026-12-01 — Updated `optimization-passes.md`
- Fix SLP stale instruction indexes after broadcast insertion

## 2026-12-01 — Updated `own-linker.md`
- Task 7.2: document AArch32 and RV32 relocation sets; fix rv32 duplicate __udivdi3 on --zerocc-link (test-linker 57/57)

## 2026-12-01 — Updated `isa-backends.md`
- Fix AVX-512 hardware execution (UND STT_NOTYPE, kortestb for __mmask8, vmovupd 64-bit mask ld/st, V512 scatter side effects, avx512_hw_exec.sh)

## 2026-12-01 — Updated `own-linker.md`
- Document RISC-V GOT_HI20 relaxation, RVC_BRANCH, ADD32/SUB32, and __global_pointer$ synthesis

## 2026-12-01 — Updated `isa-backends.md`
- AVX-512F variable/immediate shifts, int<->float conversion, sqrt, abs, reductions (mask/maskz); fix loop_idiom guarded-store miscompile

## 2026-12-01 — Updated `isa-backends.md`
- SysV x86-64 ABI: 16-byte vectors pass in XMM0-5 and return in XMM0 (gcc-compatible); call side tables raised to 2048 calls

## 2026-12-01 — Updated `isa-backends.md`
- SysV x86-64: FP/vector argument registers are xmm0-7 (was xmm0-5), matching gcc

## 2026-12-01 — Updated `isa-backends.md`
- SysV x86-64 + -mavx: 32-byte vectors pass in YMM0-7 and return in YMM0 (gcc-compatible)

## 2026-12-01 — Updated `isa-backends.md`
- SysV x86-64 + -mavx512f: 64-byte vectors pass in ZMM0-7 and return in ZMM0 (gcc-compatible)

## 2026-12-01 — Updated `isa-backends.md`
- x86-64 vzeroupper is now per-function: before calls without wide args and in the epilogue

## 2026-12-01 — Updated `isa-backends.md`
- AVX-512 VNNI and VPOPCNTDQ ops added; optional AVX-512 extensions use -mavx512<ext> flags and __AVX512<EXT>__ macros

## 2026-12-01 — Updated `isa-backends.md`
- loop_idiom keeps the per-call side tables (call_fp_spills etc.) in step when it inserts a memset/memcpy call

## 2026-12-01 - Updated `isa-backends.md`
- Added AVX-512 VBMI vpermb and vpmultishiftqb.

## 2026-12-01 - Updated `isa-backends.md`
- Added VBMI2 expand/compress b/w, vpermi2b and wide opmask moves.

## 2026-12-01 - Updated `isa-backends.md`
- Added AVX-512 BF16 vdpbf16ps and vcvtne2ps2bf16.

## 2026-12-01 - Updated `isa-backends.md`
- Added AVX-512 FP16 packed arithmetic subset.

## 2026-12-01 - Call side-table alignment fix
- `ir_note_helper_call` / `ir_remove_call_side_entry` keep the per-call float-arg side tables aligned with the emitters' running OP_CALL ordinal across optimizer call removal (escape, sccp) and lowering-time helper calls (PGO, ASan, VLA memcpy, 128-bit helpers).

## 2026-12-01 - Opmask width for byte/word masked forms
- Masked 512-bit ops always loaded the opmask with a 16-bit kmovw, silently dropping mask bits 16+ for epi8/epi16/fp16 forms. `OP_KMOVW_TO_K1` width now derives from element size in the hwops512/mask_binops512 tables, and masked VBMI/fp16 header wrappers lowered to the real masked instructions instead of C blends.

## 2026-12-01 - Updated `isa-backends.md`
- Added AVX-512VL masked integer arith/logic/min/max/abs (epi32/epi64, 128/256, mask+maskz).

## 2026-12-01 - AVX-512VL masked compares + blends
- `OP_V128_CMP_MASK` / `OP_V256_CMP_MASK` lower VL integer compares (eq/lt/gt, signed+unsigned, epi32/epi64) to vpcmp into k1 + kmovw; `OP_V128_BLEND` / `OP_V256_BLEND` emit vpblendmd/q {k1} for the mask_blend forms.

## 2026-12-01 - AVX-512VL masked loads/stores
- `OP_V128_MASK_LOAD` / `OP_V256_MASK_LOAD` / `OP_V128_MASK_STORE` / `OP_V256_MASK_STORE`: vmovups/upd + vmovdqu32/64 with {k1}/{k1}{z} at 128/256 bits; semantic fallback types maskz-load builtins (no vector arg) to the enclosing vector return type.

## 2026-12-02 - AVX-512BW+VL masked byte/word integer ops
- OP_V128_MASK_PINT / OP_V256_MASK_PINT extended to epi8/epi16 (imm bits 0x40/0x80): vpaddb/w, vpsubb/w, vpmullw, vpminsb/w, vpmaxsb/w, vpminub/w, vpmaxub/w, vpabsb/w with {k1}/{k1}{z}; opmask move width picked by lane count (kmovd for 32-lane 256-bit epi8).


## 2026-12-02 - Coding style: SOLID principles section
- `docs/coding_style.md` gains section 8 mapping SOLID onto zero_cc's C conventions: one-file-per-pass, `ir_op_flags()` property table over per-pass opcode switches, vtable substitution contracts (NULL for missing capability, never approximating stubs), capability sub-vtables, registry-mediated backend access.
## 2026-12-02 - Declarative IR-op property flags
- `ir_op_flags()` / `ir_op_has_flags()` in `ir.h`: per-opcode property bitmask (memory writes/reads, calls, atomics, barriers, traps, control flow, stack/frame ops, flag writes). DCE, ADCE, LICM, loop-delete, loop-unroll and mem2reg migrated from per-pass opcode switch lists to composed masks. Behavior-preserving; per-site set equality against the old switch lists verified by script.

## 2026-12-02 - ISA backend capability sub-vtables
- `ZeroCCISABackend`'s 731 function pointers split into seven embedded sub-vtables (core / simd128 / simd256 / avx512 / sve / rvv / int128); all backends, RV32/AArch32 copy-override inits, `BE(c)->` call sites and token-pasting lowering macros migrated. Behavior-preserving (group embedding keeps zero-init semantics identical).

## 2026-12-02 - SIMD builtin lowering split into per-family files
- `zc_lower_simd_builtin` split behind `g_simd_builtin_handlers`: `ast_lowering_simd_avx512vl.c` (VL masked), `ast_lowering_simd_avx512.c` (512-bit), `ast_lowering_simd_generic.c` (generic 128/256), shared helpers in `ast_lowering_simd_common.c` / `ast_lowering_simd.h`. Blocks moved verbatim (text-equality verified per file); behavior-preserving.

## 2026-12-02 - Driver compile_and_link split into pipeline stages
- `compile_and_link` in `src/main.c` split into named stages over `ZcLinkPipeline`: `pipeline_init` / `pipeline_compile_inputs` / `pipeline_resolve_target` / `pipeline_link_zerocc` / `pipeline_link_system`; PE, Mach-O fat and Mach-O outputs are self-contained `link_*` entry points. Stage bodies moved verbatim (prefix/suffix identity + per-region text-equality verified); behavior-preserving.

## 2026-12-02 - SysV vector arguments past the register window go through the caller stack
- Caller: a vector argument that misses the SSE/AVX/AVX-512 register window (or the 16-entry FP-spill table) takes the Sprint-158 MEMORY path (`big_mem_arg`): contiguous 8-byte stack slots in argument order, slot index rounded up to the vector width, no register consumed. `max_outgoing_align` records the widest such argument per function; frame planning folds it into the `_Alignas` realign decision so call sites keep SP aligned, and the MC + `-S` emitters pad the outgoing area to the frame alignment.
- Callee: a vector parameter that took no register branch reads its chunks from `16 + 8*stack_idx` with the same slot rounding and no `int_idx` consumption, mirroring the caller.
- Verified against gcc both directions at widths 16/32/64 including mixed scalar+vector layouts with slot padding; 40-run ASLR stress of the aligned-load crash class clean on both emitters. `...`/`va_arg` vectors remain unsupported.

## 2026-12-02 - Vector types aligned to their size
- `zero_cc_type_vector` (`types/type_funcs.h`) now sets `align` = size for power-of-two vectors of 16..64 bytes (was 16). Locals reuse the `_Alignas(N>16)` prologue realign; struct layout and globals follow `align`. Verified `_Alignof`, local/member/global addresses against gcc at -O0..-O3 (`test/jit/vector_align_test.c`).

## 2026-12-02 - AVX-512 FP16 conversions
- Added `OP_V512_CVTPS2PHX/CVTPH2PSX/CVTW2PH/CVTPH2W/CVTTPH2W` (EVEX MAP5/MAP6, JIT + asm paths) and the `_mm512_cvt*_ph` / `_ph_*` intrinsics with mask/maskz. Verified lane-for-lane against gcc at -O0..-O3 with and without `-mavx512fp16`; objdump of the zerocc object shows all five mnemonics. Test: `test/jit/avx512_fp16_cvt_test.c`.

## 2026-12-02 - AVX-512 FP16 compares
- `vcmpph` added as `OP_V512_CMP_MASK` cmp_type 6 with a 32-bit `kmovd` mask read-out (JIT + asm). `_mm512_cmp_ph_mask` / `_mm512_mask_cmp_ph_mask` cover all 32 predicates; verified against gcc (hardware) at -O0..-O3 with and without `-mavx512fp16`, including NaN/inf/signed-zero lanes. Test: `test/jit/avx512_fp16_cmp_test.c`.

## 2026-12-02 - AVX-512 FP16 scalar _sh intrinsics
- `__m128h` and the scalar `_mm_*_sh` family added as header-level C (lane 0 math through `__zc_h2f`/`__zc_f2h`, upper lanes from the first operand). Verified against gcc hardware output at -O0..-O3 with and without `-mavx512fp16`. No new IR ops; hardware `v*sh` encodings left as a follow-up. Test: `test/jit/avx512_fp16_scalar_test.c`.

## 2026-12-02 - AVX-512 FP16 complex ops
- `OP_V512_FMADDCPH/FCMADDCPH/MULCPH/CMULCPH` added (JIT + asm). dst-aliases-source is guarded with a `zmm31` scratch copy sequence (verified by forcing the path for every op). Matches gcc hardware output at -O0..-O3 with and without `-mavx512fp16`. Test: `test/jit/avx512_fp16_complex_test.c`.

## 2026-12-02 - AVX-512 FP16 scalar EVEX encodings
- `_mm_*_sh` arithmetic, fma, ss/sd <-> sh conversions and `_mm_cmp_sh_mask` (predicates 0-7/13/14) now emit real `v*sh` / `vcmpsh` EVEX (L'L=0) under `-mavx512fp16`; software fallback unchanged otherwise. Output matches gcc hardware at -O0..-O3 with and without `-mavx512fp16`; encodings checked with objdump. Not yet hardware: vcomish, GPR conversions.

## 2026-12-02 - AVX-512 FP16 scalar comi, GPR conversions, embedded rounding
- `_mm_comi*_sh`, `_mm_cvt[t]si{32,64}_sh` / `_mm_cvt[t]sh_i{32,64}` and `_mm_*_round_sh` / `_mm_cvt_round*` now emit real EVEX under `-mavx512fp16` (hardware-only for non-nearest rounding). Matches gcc hardware output at -O0..-O3 (JIT and `-S` asm path); encodings checked with objdump. Tests: `test/jit/avx512_fp16_scalar_gpr_test.c`, `test/jit/avx512_fp16_scalar_round_test.c`.

## 2026-12-02 - Vector va_arg (16-byte)
- Variadic functions on x86-64 SysV reserve 8 x 16B slots directly below the 8-byte save area (movups of xmm0-7); `va_arg(ap, __m128)` returns the slot address (`3*fp_end - 2*fp_ptr`, advancing the FP stream by one 8B slot) or the 16B-aligned overflow address. Matches gcc at -O0..-O3 (JIT, -S, and AOT callee with gcc caller). `__m256`/`__m512` in `...` remain unsupported.

## 2026-12-02 - _Float16 scalar type (x86-64)
- `_Float16` is a ushort-tagged `ZeroCCType`/`TypeInfo` with an `is_half` flag (2-byte storage, binary16 bits). Rvalues use the double model: loads widen through `OP_CVTSI2SD imm=1` (vcvtph2ps), stores/casts/arith results narrow through `OP_CVTTSD2SI imm=1` (vcvtps2ph, xmm15 scratch) via `ir_emit_cvth2d` / `ir_emit_cvtd2h` and the `emit_fp_cvth2d` / `emit_fp_cvtd2h` backend hooks (x86-64 only). `lower_expr` widens half-typed integer-path nodes and re-rounds float-path ones; `type_promote` leaves half alone and `type_common_arithmetic_type` keeps half op half/int as half. Constant data uses `zero_cc_double_to_half_bits` (RNE via float). Call args/returns pass the bits in a GPR (inlined bodies read the same bits), so the call boundary is self-consistent but not gcc-xmm-ABI compatible. Test: `test/jit/float16_scalar_test.c` (self-checking, expected output from gcc hardware `_Float16`).

## 2026-12-02 - Vector va_arg (32/64-byte)
- SysV x86-64 passes an unnamed `__m256`/`__m512` in memory, size-aligned. Call lowering (`ast_lowering_call.c`) skips the ymm/zmm register path for vector args at or past the first variadic position (`unnamed_wide_vec` / `is_callee_variadic && param_idx > named_params`) so they take the existing MEMORY-class stack path with size alignment. `lower_expr_va_arg` handles 32/64-byte vectors from the overflow area only: `res = (ov + size-1) & -size; ov = res + size`, returning the address (address-form). 16-byte vectors keep the xmm save-area path. Test: `test/jit/avx512_va_arg_wide_test.c`.

## 2026-12-03 — Updated `isa-backends.md`
- Sync AVX-512 FP16, AVX-512VL, _Float16, and vector va_arg status across OKF nodes

## 2026-12-03 — Updated `abi-sysv-x86_64.md`
- _Float16 call boundary now follows gcc xmm ABI (SSE stream, xmm0 return, FP save area va_arg)

## 2026-12-03 - _Float16 on all backends, single rounding, variadic literals
- `_Float16` is no longer x86-64-only: the FP-register call ABI (`zc_half_fp_abi`) covers x86-64 SysV, AAPCS64, AAPCS (VFP) and RISC-V psABI; `OP_PARAM_SAVE_FP` cond 5 is implemented on all four backend families. Conversions go through shared wrappers (`zc_emit_cvth2d`/`zc_emit_cvtd2h`): AArch64 FCVT natively, everything else narrows via the new zero_rt `__truncdfhf2` and (on aarch32/riscv) widens via `__extendhfdf2`; both helpers are also linked into the compiler binary for JIT. The wrappers preserve sNaN signaling-ness, which `__builtin_issignaling` on `_Float16` requires.
- `double`->half is single-rounding in the constant folder (`zero_cc_double_to_half_bits`) and at runtime (`__truncdfhf2`); the old through-float path mismatched gcc on 19/~6100 adversarial values. Test: `test/jit/float16_single_round_test.c`.
- `f16`-suffix literals now carry a `_Float16` type through semantic analysis, so variadic calls no longer promote them to `double` (regression: `vs(2, 1.5f16, 2.5f16)` printed 0.00). Tests: `test/jit/float16_variadic_literal_test.c`, `test/abi_interop/s21_halfvar*`.
- AVX-512 FP16 `_mm_*_round_sh` forms and SAE-only forms have software fallbacks in the virtual header without `-mavx512fp16`. Test: `test/jit/float16_round_fallback_test.c`.
- c-torture: `float16_runtime` removed from the skip-target set; `float16-builtin-issignaling-1.c` passes at all 8 configs; baseline re-recorded.
- Follow-up fix in the same series: `_Float16` returns of a just-widened value (object load / call result) no longer re-narrow through `__truncdfhf2` - `zc_emit_cvth2d` records its bits temp (`last_half_bits_temp`/`last_half_value_temp` in the compiler state) and the return path reuses it. Without this, zero_rt's own `__truncdfhf2` definition recursed into itself until stack exhaustion in AOT binaries (caught by the float16 c-torture AOT configs; the JIT path resolves the helper from the gcc-built object and was unaffected). The soft-float helpers keep libgcc's exact `_Float16` signatures - an earlier uint16_t-typed version interposed wrongly in gcc-compiled test binaries, and a private rename broke the abi_interop link model.

## 2026-12-03 — NULL-able backend capability groups
- `ZeroCCISABackend` optional groups (simd128, simd256, avx512, sve, rvv, int128) became NULL-able pointers; NULL means the capability is absent. `core` stays embedded. Guarded probes in generic code; per-backend static group storage; riscv32 deep-copies inherited groups before overrides.

## 2026-12-03 — Updated `frontend-and-types.md`
- Fixed __float128 call results being consumed as addresses: the call-return path now returns the value form (FP temp holding the double model value loaded from the materialized xmm0:xmm1 stack object, last_expr_is_float=1) instead of the object's address temp, which assignment/init/cast/arg/return consumers cvtsi2sd'd as an integer. Regression test test/jit/float128_call_result_test.c.

## 2026-12-03 — Updated `optimization-passes.md`
- ADCE: TempDefs gained a defs_live flag - after the first full def-list scan for a temp (which marks every def live; is_live is monotone per run), later uses skip the rescan. Removes the O(uses x defs) blowup on multi-def recycled temps (temp_renumber_churn.c: ADCE 18,491 ms -> 59 ms, -O3 compile 23.6s -> 2.2s).

## 2026-12-03 — Updated `frontend-and-types.md`
- Added the __bf16 scalar type end-to-end: TYPE_UINT16 storage + is_bf16 flag mirroring _Float16, bf16/f16b literal suffixes, single-rounding __truncdfbf2 narrowing and exact native widening in zero_rt/soft_float, _Float16-style FP-register ABI on all targets, sNaN-preserving narrowing; test/jit/bf16_scalar_test.c and abi_interop s26; c-torture bfloat16_runtime skip removed

## 2026-12-03 — Updated `frontend-and-types.md`
- Item 1: registered the _FloatN builtin typedefs (returns of _Float32/_Float64/_Float32x no longer default to int) and added the is_float32 flag - _Float32 variadic arguments are no longer default-promoted, matching gcc/C23; s23/s24 interop scenarios

## 2026-12-03 — Updated `frontend-and-types.md`
- x86-64 __float128 is now a true IEEE binary128 address-form object model (was: double in the low 8 bytes); _Float16/__bf16 noted as full scalar models; _Float64x/_Float128x documented as the x87 float80 gap family. Semantic builtin typing: 128-family special constants and *f128 libm spellings now carry is_float128.

## 2026-12-03 — Updated `ir-and-regalloc.md`
- Quad FP classification: issignaling/isnan/isinf/isfinite/isnormal/signbit/fabs/copysign/isless family classify __float128 operands from bit patterns (zc_f128_classify); f128 special constants emit binary128 patterns directly; isnan strncmp length fixed 13 -> 15 (was shadowing __builtin_isnormal).

## 2026-12-03 — Updated `abi-sysv-x86_64.md`
- __float128 marshalling corrected to gcc's SSE+SSEUP model: the whole 16-byte value rides ONE xmm register (param save width code 2, ZC_FPSLOT_V128 call slots, single-register return, va_arg mirrors __m128); the earlier two-register classification was ZeroCC-only.

## 2026-12-03 — Updated `zero-rt.md`
- soft_quad.c: __addtf3/__subtf3/__multf3/__divtf3/__sqrttf2 are now true binary128 implementations (were double fallbacks), bit-exact vs libquadmath (2,053,950 checks); by-value exports use libgcc __float128 signatures, compares return long; wired into x86-64 zero_rt.a and the JIT link.

## 2026-12-03 — Updated `frontend-and-types.md`
- P3: __float128 static initializers fold arithmetic via a typed host constant folder (parser/quad_fold.h, a soft_quad port verified bit-exact vs libquadmath, 1,950,956 checks); integer literal tokens typed by suffix in the token evaluators (ULL/hex patterns no longer fold as -1); file-scope quad globals route paren/cast/identifier initializers to the FP path.

## 2026-12-03 — Updated `isa-backends.md`
- R9/B4 QEMU re-audit: isa128 168/168, isa-qemu 70/80 with pre-existing mismatches attributed (nested trampolines, aarch32 struct return + float params, riscv32 struct copy, rv32 musl printf tf trap stubs); audit fixes noted

## 2026-12-03 — Updated `zero-rt.md`
- soft_float.c: __extendhfdf2/__extendbfdf2 extract param bits via memcpy (self-recursion on riscv/aarch32 fixed)

## 2026-12-03 — Updated `frontend-and-types.md`
- Implicit conversions from __float128 via zc_f128_convert_from; brace-init 128-bit leaf stores

## 2026-12-03 — Updated `frontend-and-types.md`
- C23 _Decimal32/64/128: is_decimal plumbing, BID value forms, df/dd/dl scan-time literal conversion, ABI, static-init folding via dec_fold.h, callee-save-reserve floor for decimal frame slots

## 2026-12-03 — Updated `zero-rt.md`
- core/soft_decimal.c: __bid_* BID runtime (arith, compares returning long, int/width/binary conversions), verification numbers vs libgcc, known divergences

## 2026-12-04 — Updated `ir-and-regalloc.md`
- Type-tag checker flag-hygiene fixes: &&/|| is_128 leak + 128-bit condition reduction, __int128 ++/-- carry loss, __int128 ternary high-half loss

## 2026-12-04 — Updated `frontend-and-types.md`
- int128 brace-init high-half fix: 128-bit const evaluator in the static walker, type-size-keyed high-half write, store128 runtime init leaves, typedef'd __int128 struct members recorded with their real tag

## 2026-12-04 — Updated `ir-and-regalloc.md`
- Extended AVX-512 vector register file: EVEX.X from rm bit 4, gather/scatter VSIB V' fix, 32-entry tables + reserved_vec_mask (zmm31 scratch), EVEX-only allocator policy via ir_opcode_is_evex_vec

## 2026-12-05 — Updated `optimization-passes.md`
- catch-up: PASS headers squash (9a562e1d), vectorizer indexed-access degrade guard (60f6da2a), SLP orphan-reader fix (c96eb7f4), opt_alias.h include Sprint 291 (007e29fb)

## 2026-12-05 — Updated `build-and-verification.md`
- catch-up: CI DFP gcc for soft_decimal (a4d07966), CI IR verifier scan gate (982c67cd), host-gcc decimal test exclusion Sprint 292 (0a5b96d9), style-doc design-pattern joints (8f78b837)

## 2026-12-05 — Updated `host-runtime-and-portability.md`
- catch-up: virtual signal.h SIGBUS definition (8492f2f5)

## 2026-12-05 — Updated `frontend-and-types.md`
- Sprint 293: packed-attr marker consumed at struct-tag positions (c-torture pr70602 cluster), const_eval pure paren-run iterative collapse (limits-exprparen), positional brace-init whole-element fix for arrays of structs (strlen-5)

## 2026-12-05 — Updated `build-and-verification.md`
- Sprint 296: avx512_fp16_cvt_test GPF fix - memcpy load instead of an alignment-promising __m256h cast on a uint16_t stack array

## 2026-12-05 — Updated `build-and-verification.md`
- Sprint 298: emitter_diff links text side with -static - Bootlin glibc 2.43 versioned libm symbols (sqrtf) broke CI text binaries at startup

## 2026-12-05 — Updated `build-and-verification.md`
- Sprint 299: ci.yml opt-sweep step shims gcc to /usr/bin/gcc - Bootlin-linked AOT binaries died at startup on the runner's older glibc
## 2026-12-05 — Updated `frontend-and-types.md`
- Sprint 293: packed-attr marker consumed at struct-tag positions (c-torture pr70602 cluster), const_eval pure paren-run iterative collapse (limits-exprparen), positional brace-init whole-element fix for arrays of structs (strlen-5)

## 2026-12-05 — Updated `frontend-and-types.md`
- Sprint 295: braced struct-member initializer values resolve to the whole member (scalar-element members such as char a[4]); fixes sibling-brace leak on all three init paths

## 2026-12-05 — Updated `optimization-passes.md`
- Sprint 297: exclude bit-field structs from SROA - independent slots drop RMW masking semantics (fixes torture 921016-1, 20031211-2, compndlit-1)

## 2026-12-05 — Updated `optimization-passes.md`
- Sprint 300: TCO refuses functions with address-taken locals; fixes c-torture 20000412-2, 20000706-4, 20000706-5

## 2026-12-05 — Updated `optimization-passes.md`
- Sprint 301: LICM store hoist refuses branch-shared header/exit labels; fixes c-torture 991016-1

## 2026-12-05 — Updated `frontend-and-types.md`
- Sprint 302: semantic visitor stamps ternary nodes with the C99 6.5.15 common type (was then-arm type); fixes int-arm -> float double-rounding on return/assignment paths

## 2026-12-05 — Updated `frontend-and-types.md`
- Sprint 303: explicit __int128 -> _Float16/__bf16 casts route through zc_emit_128_to_fp instead of a low-64-bit cvtsi2sd

## 2026-12-05 — Updated `optimization-passes.md`
- Sprint 304: loop idiom memcpy requires same-width load/store elements; fixes c-torture pr51933

## 2026-12-05 — Updated `optimization-passes.md`
- Sprint 305: unswitch preheader guard and peel 0-trip guard recompute the branch condition; fixes c-torture 20100416-1

## 2026-12-05 — Updated `ir-and-regalloc.md`
- Sprint 306: inlined integer-return functions now convert a float/double return expression to integer (zc_inline_ret_to_fp); fixes c-torture cvt-1.

## 2026-12-05 — Updated `optimization-passes.md`
- Sprint 307: alloca marks the function as having a runtime VLA, so no sibling tail call; fixes c-torture 20010122-1

## 2026-12-05 — Updated `optimization-passes.md`
- Sprint 308: SCCP keeps labeled blocks reachable when a nested function can goto them; fixes c-torture nestfunc-5 and pr51447

## 2026-12-05 — Updated `dwarf-debug-info.md`
- Sprint 309: DWARF keys anonymous structs by member-array identity so a self-referential anonymous member no longer recurses forever under -g; fixes c-torture pr67106

## 2026-12-05 — Updated `frontend-and-types.md`
- Sprint 310: const-eval paren-run collapse requires the innermost opener to close next to the outer closer; fixes c-torture compile/920428-2

## 2026-12-05 — Updated `build-and-verification.md`
- Sprint 311: AVX-512 jit tests without a host-CPU guard now skip on non-AVX-512 runners; fixes CI failure on e39fd798

## 2026-12-05 — Updated `ir-and-regalloc.md`
- Sprint 312: verifier checks OP_SVE_* operand roles (SVE A1, narrowed: predicates are not temps yet)

## 2026-12-05 — Updated `isa-backends.md`
- Sprint 313: aarch64 SVE emitters honor pd/pg predicate registers in both twins (SVE A2a)

## 2026-12-05 — Updated `optimization-passes.md`
- Sprint 314: pass pipeline Strategy, per-(level, ISA) pipelines from the catalog (SVE A3)

## 2026-12-05 — Updated `isa-backends.md`
- Sprint 315: SVE predicate spill model on the -msve path (PSTORE/PLOAD, svbool_t as a 64-byte slot), LD1H/ST1H encoding fix, sve_qemu runs -msve

## 2026-12-05 — Updated `isa-backends.md`
- Sprint 316: SVE integer cmp base encodings fixed for esz 0..3

## 2026-12-06 — Updated `isa-backends.md`
- Sprint 317: SVE predicate-logic builtins (and, orr, eor, not)


## 2026-12-06 — Updated `optimization-passes.md`
- Sprint 318: SVE auto-vectorizer qemu corpus (sve_autovec)


## 2026-12-06 — Updated `optimization-passes.md`
- Sprint 319: SVE vectorizer sum-reduction miscompile fixed


## 2026-12-06 — Updated `optimization-passes.md`
- Sprint 320: SVE vectorizer short-trip cost model, int8/int16 element size fix

## 2026-12-06 — Updated `isa-backends.md`
- Sprint 321: moved the x86-64 backend files (x86_64.c, x86_64_asm.c, x86_64_ext.c, x86_64_inline_asm.c, x86_64_common.h) into src/zero_cc/isa/x86/ with no code edits (stage D/E move commit); paths in OKF pages, Makefile and style baseline updated.

## 2026-12-06 — Updated `isa-backends.md`
- Sprint 322: split the x86-64 AVX-512 raw binary emitters (170 functions, 1215 lines) out of x86_64.c into x86_64_avx512.c as a separate translation unit; the functions lose static and are declared in x86_64_internal.h. No logic edits; -S and -c output unchanged.

## 2026-12-06 — Updated `isa-backends.md`
- Sprint 323: split the x86-64 AVX-512 text emitters (164 functions, 808 lines) out of x86_64_asm.c into x86_64_asm_avx512.c as a separate translation unit, the twin of Sprint 322; five register-name helpers lose static and are declared in x86_64_asm_internal.h. No logic edits; -S and -c output unchanged.

## 2026-12-05 — Updated `build-and-verification.md`
- Sprint 324: untrack the machine-generated riscv32 musl-cross outputs (musl-gcc.specs embeds the checkout path, lib/libgcc.a is a host-built shim) and regenerate them via setup_musl_cross.sh instead; the Sprint 157 contract is updated so the driver validates lib/libgcc.a alongside lib/crt1.o and a fresh clone runs the riscv32 setup once before the RV32 system-link path.

## 2026-12-05 — Updated `architecture-pipeline.md`
- Sprint 325: split the compile-and-link stage out of src/main.c into src/zero_cc/driver/link_pipeline.c (+ link_pipeline.h sharing the per-TU helpers that stay in main.c). Pure mechanical move: main.c 3345 -> 2222 lines, retiring the SIZ001 overage from Sprint 324; link_pipeline.o links into zerocc only (not EXTRA_OBJS - the standalone test binaries have no main.o to satisfy its helper calls).

## 2026-12-06 — Updated `optimization-passes.md`
- Sprint 326: AST clone and the parser.c AST walkers iterate over ->next instead of recursing with depth + 1. Fixes the -O2 SEGV on a loop body of 246 or more statements (clone dropped the tail) and the missed parameter write after about 120 statements (wrong specialization, endless loop). Two fail-on-base tests.

## 2026-12-06 — Updated `optimization-passes.md`
- Sprint 327: the remaining AST walkers iterate over ->next (core/lto.h dirty scan, cross-safe, prereach, IPCP collect; has_label_or_case; va_arg_pack splice). Fixes the lost case body after about 60 dead statements in -flto.

## 2026-12-06 — Updated `optimization-passes.md`
- Sprint 328: -flto keeps user label names (fn->nl_labels) in the perm arena via arena_strdup. They pointed into the freed semantic tmp arena, so any function with a goto label crashed the compiler (use after free in zero_cc_lower_ast).

## 2026-12-06 — Updated `zero-rt.md`
- Sprint 329: compile_and_link reference now points at src/zero_cc/driver/link_pipeline.c (moved out of main.c in Sprint 325). README and the development plan refreshed for the x86 split, the simd/ tree, the SVE gate and the SVE A1 to A4 status.

## 2026-12-06 — Updated `isa-backends.md`
- Sprint 330: stage E split, the x86-64 packed 128-bit and 256-bit vector raw emitters (47 functions, SSE and AVX/AVX2 ALU ops) move from x86_64.c (3491 to 3004 lines) into x86_64_vec.c. Code moved verbatim (static dropped, prototypes in x86_64_internal.h); -c and -S output identical to the pre-split build.

## 2026-12-06 — Updated `isa-backends.md`
- Sprint 331: stage E split, the x86-64 128-bit helper block (28 functions: horizontal add/min/max, lane insert, strided load/store, gather/scatter, select, compare) moves from x86_64.c (3004 to 2434 lines) into x86_64_vec128.c. Code moved verbatim; x86_emit_fp_cvtss2sd loses static and is declared in x86_64_internal.h. -c and -S output identical to the pre-split build.

## 2026-12-06 — Updated `optimization-passes.md`
- Sprint 332: stage D split, opt_vectorize.c (3439 lines) is divided into opt_vectorize.c (167), vec_util.c (829), vec_analyze.c (983), vec_ops.c (284) and vec_transform.c (1122) with shared declarations in opt_vectorize_internal.h. Functions moved verbatim (static dropped, two chain flags become extern globals); -c and -S output identical to the pre-split build at -O3 on x86-64, aarch64 and riscv64.

## 2026-12-06 — Updated `isa-backends.md`
- Sprint 333: stage E split, the x86-64 text (GAS) vector block (72 functions: packed 128-bit and 256-bit ops, scalar FP converts and compares, v128 helpers, v256 ops; twins of x86_64_vec.c and x86_64_vec128.c) moves from x86_64_asm.c (2880 to 2140 lines) into x86_64_asm_vec.c. Code moved verbatim (static dropped, prototypes in x86_64_asm_internal.h); -S and -c output identical to the pre-split build.

## 2026-12-06 — Updated `isa-backends.md`
- Sprint 334: stage E split, the x86-64 text (GAS) __int128 and GNU inline-asm emitters (22 functions, add128 through x86_emit_inline_asm_asm and its dialect helpers) move from x86_64_asm.c (2140 to 1678 lines) into x86_64_asm_ext.c. Code moved verbatim (static dropped, prototypes in x86_64_asm_internal.h); -S and -c output identical to the pre-split build.

## 2026-12-06 — Updated `inline-assembly-roadmap.md`
- Sprint 335: fix the asm_goto -S -O2/-O3 crash. compile.c cloned static bodies with GNU asm into the TU arena for LTO/IPCP, but the asm payload operand refs point into the original arena, so the prescan followed a self-referencing ref until stack overflow. Bodies with asm are no longer cloned for LTO/IPCP. make test-asm passes 72/72 (it failed on asm_goto at -O2 and -O3 before).

## 2026-12-06 — Updated `isa-backends.md`
- Sprint 336: stage F move, the AArch64 backend moves into src/zero_cc/isa/aarch64/ (aarch64.c and aarch64_asm.c). Pure move: only the include path in aarch64.c, the Makefile object path, the SIZ001 baseline keys, the README tree line and OKF page paths change; -S and -c output identical to the pre-move build.

## 2026-12-06 — Updated `isa-backends.md`
- Sprint 337: stage F split, the AArch64 raw NEON, SVE and 128-bit vector helper emitters (50 functions, aarch64_emit_vload through aarch64_emit_v128_cmp) move from aarch64.c (2936 to 2478 lines) into aarch64_vec.c. Code moved verbatim (static dropped, prototypes and the arm64_emit_u32 helper in the new aarch64_internal.h; aarch64_emit_mov_imm becomes non-static); -c and -S output identical to the pre-split build.

## 2026-12-06 — Updated `isa-backends.md`
- Sprint 338: AArch64 text vector emitters move from aarch64_asm.c into aarch64_asm_vec.c

## 2026-12-06 — Updated `isa-backends.md`
- Sprint 339: RISC-V backend moves into isa/riscv/

## 2026-12-06 — Updated `build-and-verification.md`
- Sprint 340: undeclared _mm*_ intrinsic calls are a compile error

## 2026-12-06 — Updated `isa-backends.md`
- Sprint 341: 75 AVX-512 integer intrinsics filled as portable C in virtual_headers_avx512_fill.h; avx512_fill_test.c added

## 2026-12-06 — Updated `optimization-passes.md`
- Sprint 342: auto-vectorizer refuses conditional select over 8/16-bit elements (dword compare miscompile at -O3)

## 2026-12-06 — Updated `build-and-verification.md`
- Sprint 343: AVX-512 intrinsic fuzzer added (tools/fuzz/avx512_fuzz.py, make test-fuzz-avx512)

## 2026-12-06 — Updated `build-and-verification.md`
- Sprint 344: AVX-512 execution under Intel SDE (avx512_sde.py, icl/zen4/spr profiles, non-blocking CI step)

## 2026-12-06 — Updated `isa-backends.md`
- Sprint 345: AVX512-BF16 128/256-bit intrinsics, cvtpbh_ps, scalar cvtsbh_ss/cvtness_sbh added; 512-bit dpbf16 fallback order fixed

## 2026-12-06 — Updated `ir-and-regalloc.md`
- Sprint 346: opcode name table moved to ir_opcode_names.h, 5 missing rows added, OP__COUNT sentinel, opcode_table_check.py

## 2026-12-06 — Updated `ir-and-regalloc.md`
- Sprint 347: opcode classifiers moved to ir_opcode_class.h; all classifier switches (is_float/is_simd/is_evex_vec/op_flags, narrow-int, cfg terminal/branch) exhaustive over 507 opcodes, no default: - -Wswitch tripwire like 346's name table

## 2026-12-06 — Updated `build-and-verification.md`
- Sprint 349: avx512_hw_exec.sh skips avx512bf16 tests on AVX-512 hosts without BF16 (suspected CI AVX-512 gate failure)

## 2026-12-06 — Updated `isa-backends.md`
- Sprint 348: RISC-V RVV/128-bit vector text emitters (68 functions) split from riscv_asm.c (2879 -> 2284) into new TU riscv_asm_vec.c + riscv_internal.h; verbatim move, byte-identical -S/-c output

## 2026-12-06 — Updated `build-and-verification.md`
- Sprint 350: avx512_diff.py skips hardware exec of avx512bf16 tests on hosts without BF16 (confirmed cause of CI AVX-512 gate failure, bf16vl SIGILL)

## 2026-12-06 — Updated `isa-backends.md`
- Sprint 352: RISC-V raw RVV/128-bit vector/__int128 emitters (45 functions) split from riscv64.c (2760 -> 2392) into riscv64_vec.c; verbatim move, byte-identical output

## 2026-12-06 — Updated `isa-backends.md`
- Sprint 353: RV32 aggregate ABI: >8B struct/vector args and returns go by hidden pointer / sret, 4-byte word copies on 32-bit targets

## 2026-12-06 — Updated `build-and-verification.md`
- Sprint 353: isa_qemu_diff.py runs riscv64 under qemu with V enabled; prebuilt musl.cc cross toolchains documented

## 2026-12-06 — Updated `isa-backends.md`
- Sprint 354: AArch32 vector sret/hidden-pointer, struct-init word copy, nested-function captures on stack

## 2026-12-06 — Updated `isa-backends.md`
- Sprint 355: AArch32 by-value structs over 8 bytes go by hidden pointer

## 2026-12-06 — Updated `isa-backends.md`
- Sprint 356: ILP32 8-byte initializer leaves store both words; aggregate zero-fill by words
- Sprint 357: aarch32.c split into aarch32.c, aarch32_fp64.c, aarch32_sys.c and aarch32_internal.h (2424 to 1168 lines, no codegen change)

## 2026-12-06 — Updated `isa-backends.md`
- Sprint 358: riscv64.c trampoline stub moves to riscv64_tramp.c (2392 to 2095 lines, no codegen change)

## 2026-12-06 — Updated `isa-backends.md`
- Sprint 359: riscv64.c FP/vector and syscall/semihosting/ASan blocks move to riscv64_fp.c and riscv64_sys.c (2095 to 1465 lines, no codegen change)

## 2026-12-06 — Updated `isa-backends.md`
- Sprint 360: riscv_asm.c int128 and rv32 i64 emitters move to riscv_asm_i64.c (2285 to 1810 lines, no codegen change)

## 2026-12-06 — Updated `isa-backends.md`
- Sprint 361: riscv_asm.c inline asm, overflow-trap and ASan emitters move to riscv_asm_trap.c (1810 to 1434 lines, no codegen change)

## 2026-12-06 — Updated `isa-backends.md`
- Sprint 362: aarch64.c trampoline, int128, syscall/trap/ASan and scalar FP emitters move to aarch64_tramp.c, aarch64_i128.c, aarch64_sys.c, aarch64_fp.c (2478 to 1466 lines, no codegen change)

## 2026-12-06 — Updated `build-and-verification.md`
- Sprint 363: AVX-512 gate prints the host CPU model and avx512 flags first, so a hardware-exec failure on CI names the runner CPU

## 2026-12-06 — Updated `isa-backends.md`
- Sprint 364: x86_64.c FP, ALU and control-flow emitters move to x86_64_fp.c, x86_64_alu.c, x86_64_ctl.c (2434 to 1201 lines, no codegen change)

## 2026-12-06 — Updated `isa-backends.md`
- Sprint 365: x86_64_asm.c call and syscall text emitters move to x86_64_asm_call.c (1678 to 1158 lines, no codegen change)

## 2026-12-06 — Updated `isa-backends.md`
- Sprint 366: aarch64_asm.c call, syscall, clone, ASan, overflow-trap and inline-asm text emitters move to aarch64_asm_call.c (1624 to 1114 lines, no codegen change)

## 2026-12-07 — Updated `ir-and-regalloc.md`
- Sprint 367: split SVE/RVV/k-mask builtin lowering out of ast_lowering_builtins.c

## 2026-12-07 — Updated `ir-and-regalloc.md`
- Sprint 368: split lower_expr_builtin into group functions across ast_lowering_builtins_g1..g3.c

## 2026-12-07 — Updated `isa-backends.md`
- Sprint 369: split extension vtables out of isa_backend.h into isa_backend_<ext>.h

## 2026-12-07 — Updated `ir-and-regalloc.md`
- Sprint 370: split ir_emit helpers out of ir.h into ir_emit_inline.h

## 2026-12-07 — Updated `optimization-passes.md`
- Sprint 371: vectorizer chain flags become a VecChainCtx parameter

## 2026-12-07 — Updated `multi-tu.md`
- Sprint 371: JIT atexit table moved to a single definition in jit_atexit.c

## 2026-12-07 — Updated `ir-and-regalloc.md`
- Sprint 372: split emit_ir_to_machine_code opcode switch into mc_emit_chunkN across ast_lowering_mc_ops1..3.c

## 2026-12-07 — Updated `ir-and-regalloc.md`
- Sprint 373: split lower_expr_assign guard blocks into zc_assign_guard_gN in ast_lowering_assign_g1.c

## 2026-12-07 — Updated `ir-and-regalloc.md`
- Sprint 374: split rest of lower_expr_assign into zc_assign_path_gN in ast_lowering_assign_g2.c and g3.c

## 2026-12-07 — Updated `isa-backends.md`
- Sprint 375: zero-init stack_pos_list in the AArch32/AArch64/RISC-V text call emitters (deterministic -S output)

## 2026-12-07 — Updated `ir-and-regalloc.md`
- Sprint 376: move ir/ast_lowering*.c into ir/lowering/ (assign/, builtins/, mc/), prefix dropped; no code change

## 2026-12-07 — Updated `abi-sysv-x86_64.md`
- Sprint 376: lowering source paths updated to ir/lowering/

## 2026-12-07 — Updated `architecture-pipeline.md`
- Sprint 376: lowering source paths updated to ir/lowering/

## 2026-12-07 — Updated `c-torture-gate.md`
- Sprint 376: lowering source paths updated to ir/lowering/

## 2026-12-07 — Updated `dwarf-debug-info.md`
- Sprint 376: lowering source paths updated to ir/lowering/

## 2026-12-07 — Updated `frontend-and-types.md`
- Sprint 376: lowering source paths updated to ir/lowering/

## 2026-12-07 — Updated `global-data-relocs.md`
- Sprint 376: lowering source paths updated to ir/lowering/

## 2026-12-07 — Updated `inline-assembly-roadmap.md`
- Sprint 376: lowering source paths updated to ir/lowering/

## 2026-12-07 — Updated `isa-backends.md`
- Sprint 376: lowering source paths updated to ir/lowering/

## 2026-12-07 — Updated `multi-tu.md`
- Sprint 376: lowering source paths updated to ir/lowering/

## 2026-12-07 — Updated `optimization-passes.md`
- Sprint 376: lowering source paths updated to ir/lowering/

## 2026-12-07 — Updated `perf-measurements.md`
- Sprint 376: lowering source paths updated to ir/lowering/

## 2026-12-07 — Updated `rv32-i64-roadmap.md`
- Sprint 376: lowering source paths updated to ir/lowering/

## 2026-12-07 — Updated `sanitizer-roadmap.md`
- Sprint 376: lowering source paths updated to ir/lowering/

## 2026-12-07 — Updated `scalar-float-x86.md`
- Sprint 376: lowering source paths updated to ir/lowering/

## 2026-12-07 — Updated `target-abstraction-roadmap.md`
- Sprint 376: lowering source paths updated to ir/lowering/

## 2026-12-07 — Updated `tls-static.md`
- Sprint 376: lowering source paths updated to ir/lowering/

## 2026-12-07 — Updated `ir-and-regalloc.md`
- Sprint 377: regroup lowering/mc opcode emit functions by opcode family (zc_mc_emit_<family>)

## 2026-12-07 — Updated `ir-and-regalloc.md`
- Sprint 378: builtin lowering groups renamed to zc_lower_builtin_<family>, one file each

## 2026-12-07 — Updated `ir-and-regalloc.md`
- Sprint 379: assign guard and path functions renamed to zc_assign_<what>, one file each

## 2026-12-07 — Updated `isa-backends.md`
- Sprint 380: aarch32 moved into isa/aarch32/; ext and sys files renamed by content

## 2026-12-07 — Updated `ir-and-regalloc.md`
- Sprint 381: lower_expr_body cases split into lowering/expr/ files

## 2026-12-07 — Updated `ir-and-regalloc.md`
- Sprint 382: ZeroCCCompiler jit fields grouped into c->jit (mode, argc, argv)

## 2026-12-07 — Updated `tls-static.md`
- Sprint 382: ZeroCCCompiler jit fields grouped into c->jit (mode, argc, argv)

## 2026-12-07 — Updated `build-and-verification.md`
- Sprint 382: ZeroCCCompiler jit fields grouped into c->jit (mode, argc, argv)

## 2026-12-07 — Updated `ir-and-regalloc.md`
- Sprint 383: ZeroCCCompiler dwarf fields grouped into c->dwarf (enabled, version, lines, line_count, line_capacity, pending_prologue_end); output unchanged

## 2026-12-07 — Updated `ir-and-regalloc.md`
- Sprint 384: ZeroCCCompiler asm fields grouped into c->asm_st (emit, out, call_seq, san_check_seq, stmts, file_scope, operand lists); output unchanged

## 2026-12-07 — Updated `inline-assembly-roadmap.md`
- Sprint 384: c->file_scope_asm is now c->asm_st.file_scope

## 2026-12-07 — Updated `ir-and-regalloc.md`
- Sprint 385: ZeroCCCompiler diag fields grouped into c->diag (had_error, error_msg, buf, arena, pragma); output unchanged

## 2026-12-07 — Updated `ir-and-regalloc.md`
- Sprint 386: ZeroCCCompiler pending attribute fields grouped into c->pend; output unchanged

## 2026-12-07 — Updated `frontend-and-types.md`
- Sprint 386: c->pending_* attribute fields are now c->pend.*

## 2026-12-07 — Updated `ir-and-regalloc.md`
- Sprint 387: ZeroCCCompiler expression-state fields grouped into c->expr; output unchanged

## 2026-12-07 — Updated `ir-and-regalloc.md`
- Sprint 388: ZeroCCCompiler locals fields grouped into c->loc; output unchanged

## 2026-12-07 — Updated `ir-and-regalloc.md`
- Sprint 389: ZeroCCCompiler IR fields grouped into c->ir; output unchanged
## 2026-12-07 — Updated `build-and-verification.md`
- Sprint 390: avx512 gate reference build drops -mavx512fp16/bf16 when host lacks them (Zen 4 SIGILL on vmovw)

## 2026-12-07 — Updated `ir-and-regalloc.md`
- Sprint 391: ZeroCCCompiler options fields grouped into c->opts; output unchanged

## 2026-12-07 — Updated `ir-and-regalloc.md`
- Sprint 392: ZeroCCCompiler target fields grouped into c->tgt; output unchanged

## 2026-12-07 — Updated `ir-and-regalloc.md`
- Sprint 393: ZeroCCCompiler output fields grouped into c->out; output unchanged

## 2026-12-07 — Updated `ir-and-regalloc.md`
- Sprint 394: ZeroCCCompiler symbol table fields grouped into c->syms; output unchanged

## 2026-12-07 — Updated `ir-and-regalloc.md`
- Sprint 395: ZeroCCCompiler token and source position fields grouped into c->lex; output unchanged

## 2026-12-07 — Updated `ir-and-regalloc.md`
- Sprint 396: lower_expr_call builtin alias block extracted into lower_call_builtin_alias; output unchanged

## 2026-12-07 — Updated `ir-and-regalloc.md`
- Sprint 397: lower_expr_call inlining block extracted into lower_call_try_inline; output unchanged

## 2026-12-07 — Updated `ir-and-regalloc.md`
- Sprint 398: lower_expr_call IPCP specialization block extracted into lower_call_specialize; output unchanged

## 2026-12-07 — Updated `ir-and-regalloc.md`
- Sprint 400: split the return-shaping blocks out of lower_expr_call

## 2026-12-07 — Updated `ir-and-regalloc.md`
- Sprint 401: split three argument-loop blocks out of lower_expr_call

## 2026-12-07 — Updated `ir-and-regalloc.md`
- Sprint 402: move the non-FP argument branch out of lower_expr_call

## 2026-12-07 — Updated `ir-and-regalloc.md`
- Sprint 403: split two blocks out of lower_call_arg_by_value

## 2026-12-07 — Updated `build-and-verification.md`
- Sprint 404: drop -g from default CFLAGS

## 2026-12-08 — Updated `ir-and-regalloc.md`
- Sprint 405: opcode names baseline and checker

## 2026-12-08 — Updated `ir-and-regalloc.md`
- Sprint 406: zc_ir_verify, error-returning verifier core (V1)

## 2026-12-08 — Updated `ir-and-regalloc.md`
- Sprint 407: opcode signature table (V2)

## 2026-12-08 — Updated `ir-and-regalloc.md`
- Sprint 408: verifier V3, operand shape checks in AOT_FULL/HOSTED_V1

## 2026-12-08 — Updated `ir-and-regalloc.md`
- Sprint 409: verifier V4, call argument stream checks

## 2026-12-08 — Updated `ir-and-regalloc.md`
- Sprint 410: verifier V5, HOSTED_V1 subset and fall-off-end

## 2026-12-08 — Updated `ir-and-regalloc.md`
- Sprint 411: fix LICM store hoist exit placement (pr42833, pr81595)

## 2026-12-08 — Updated `ir-and-regalloc.md`
- Sprint 412: LICM header side-entry guard (pr30984)

## 2026-12-08 — Updated `ir-and-regalloc.md`
- Sprint 413: verifier indirect jump reaches address-taken labels only

## 2026-12-08 — Updated `ir-and-regalloc.md`
- Sprint 414: narrowed LICM side-entry rule with a preheader label

## 2026-12-08 — Updated `ir-and-regalloc.md`
- Sprint 415: verifier V6 negative suite, mutation fuzz, corpus gate job

## 2026-12-08 — Updated `ir-and-regalloc.md`
- Sprint 416: extracted extern block from zero_cc_compile_c99; corpus output identical

## 2026-12-08 — Updated `ir-and-regalloc.md`
- Sprint 417: verifier width check and unreachable warning count

## 2026-12-08 — Updated `ir-and-regalloc.md`
- Sprint 418: torture baseline refreshed for 3 stale entries

## 2026-12-08 — Updated `ir-and-regalloc.md`
- Sprint 419: anonymous struct brace init (pr87053)

## 2026-12-08 — Updated `ir-and-regalloc.md`
- Sprint 420: refuse tail calls with local arrays (pr36339)

## 2026-12-08 — Updated `ir-and-regalloc.md`
- Sprint 421: escape pass dead-allocation check (pr42614)

## 2026-12-08 — Updated `ir-and-regalloc.md`
- Sprint 422: loop_peel bound def fix; -O3 verify corpus clean

## 2026-12-08 — Updated `ir-and-regalloc.md`
- Sprint 423: split global-declaration block out of compile_c99

## 2026-12-08 — Updated `ir-and-regalloc.md`
- Sprint 424: 32-bit struct copy chunking; removed stray '-' asm dump

## 2026-12-08 — Updated `ir-and-regalloc.md`
- Sprint 425: init ancestor_label_count

## 2026-12-08 — Updated `ir-and-regalloc.md`
- Sprint 426: complex long return pair

## 2026-12-08 — Updated `ir-and-regalloc.md`
- Sprint 427: 32-bit complex int params

## 2026-12-08 — Updated `ir-and-regalloc.md`
- Sprint 428: 32-bit struct copy siblings

## 2026-12-08 — Updated `ir-and-regalloc.md`
- Sprint 429: aarch32 long long stack params use the caller arg offset.

## 2026-12-08 — Updated `ir-and-regalloc.md`
- Sprint 431: silent-degradation hardening for the verifier and ZC_OPT_SKIP.

## 2026-12-08 — Updated `ir-and-regalloc.md`
- Sprint 432: fix tail-call struct-member-array decay and nested anonymous-group braced initializers

## 2026-12-08 — Updated `ir-and-regalloc.md`
- Sprint 433: move call_fp_spills and call_range_* side tables into in-stream OP_CALL_FPSLOT/OP_CALL_RANGE

## 2026-12-08 — Updated `build-and-verification.md`
- Sprint 434: document gcc-riscv64-unknown-elf rv32 libgcc.a in setup and verification docs

## 2026-12-08 — Updated `ir-and-regalloc.md`
- Sprint 435: single meaning for label_idx (call_fp_regs/call_ret_size, OP_ASM_ARG imm64) and ZcExprVal/lower_expr_val for cx_* and half_*

## 2026-12-08 — Updated `ir-and-regalloc.md`
- Sprint 436: migrate is_64/is_128 consumers to ZcExprVal, delete dead IREmitterContext, move type_info.h to types/

## 2026-12-08 — Updated `optimization-passes.md`
- Sprint 437: OptContext* pass interface with pipeline-owned scratch arena and zc_reset_func_state

## 2026-12-08 — Updated `isa-backends.md`
- Sprint 438: colocate x86-64 ALU, control, and scalar FP text-asm twins with their MC emitters

## 2026-12-09 — Updated `ir-and-regalloc.md`
- Sprint 439: reject _Complex long long on riscv32 and aarch32.

## 2026-12-09 — Updated `ir-and-regalloc.md`
- Sprint 440: struct return pair helper, struct copy matrix test

## 2026-12-09 — Updated `ir-and-regalloc.md`
- Sprint 441: 32-bit 5-8B struct copy and return

## 2026-12-09 — Updated `ir-and-regalloc.md`
- Sprint 442: 32-bit struct params, deref/member stores; full matrix

## 2026-12-09 — Updated `ir-and-regalloc.md`
- Sprint 443: ILP32 predefines and limits.h/stdint.h width-correct

## 2026-12-09 — Updated `ir-and-regalloc.md`
- Sprint 444: aarch32 long double is 8 bytes

## 2026-12-09 — Updated `ir-and-regalloc.md`
- Sprint 445: long double comma declarators and aarch32 vcvt encodings

## 2026-12-09 — Updated `ir-and-regalloc.md`
- Sprint 448: aarch32 OP_SHL64/OP_SHR64/OP_SAR64 recorded as call positions in live_range (helper-call clobber barrier); zero_rt memset n>=8 segfault fixed

## 2026-12-09 — Updated `abi-sysv-x86_64.md`
- Sprint 449: recursive eightbyte FP classification through array/complex/nested members; classifier twins must agree

## 2026-12-09 — Updated `frontend-and-types.md`
- Sprint 450: bit-field layout follows gcc bit-position model; 64-bit containers on 32-bit targets are GPR64 pairs in the RMW; packed straddle uses byte-window access

## 2026-12-09 — Updated `isa-backends.md`
- Sprint 451: 32-bit struct/union va_arg reads two word slots (5-8B, materialized) or the hidden pointer (>8B); va_start aggregate accounting matches

## 2026-12-09 — Updated `frontend-and-types.md`
- Sprint 452: plain char/wchar_t signedness per-ABI

## 2026-12-09 — Updated `ir-and-regalloc.md`
- Sprint 453: add the ILP32 differential fuzzer (tools/verify/ilp32_fuzz.py)

## 2026-12-09 — Updated `ir-and-regalloc.md`
- Sprint 454: fix label-collector walk into VLA dim slot (CI IR verifier timeout)

## 2026-12-09 — Updated `ir-and-regalloc.md`
- Sprint 455: fix double/float negation on 32-bit

## 2026-12-09 — Updated `ir-and-regalloc.md`
- Sprint 456: wide int<->fp conversions on 32-bit, aarch32 vcvt scratch

## 2026-12-09 — Updated `ir-and-regalloc.md`
- Sprint 457: fix plain %u width in freestanding printf on LP64

## 2026-12-09 — Updated `ir-and-regalloc.md`
- Sprint 458: aarch64 unsigned 64-bit compares used signed condition codes (fixes printf %f of doubles >= 2^32 via ryu)

## 2026-12-09 — Updated `ir-and-regalloc.md`
- Sprint 459: negate scratch slot must not overlap the callee-save area

## 2026-12-09 — Updated `ir-and-regalloc.md`
- Sprint 460: ~ on narrow unsigned types applies integer promotion

## 2026-12-09 — Updated `ir-and-regalloc.md`
- Sprint 461: float with a long long operand on 32-bit targets

## 2026-12-09 — Updated `ir-and-regalloc.md`
- Sprint 462: 32-bit call ABI layer abi32.c (no callers yet)

## 2026-12-09 — Updated `ir-and-regalloc.md`
- Sprint 463: optimizer folds and simplifies 64-bit pair ops (opt_pair64.c)

## 2026-12-09 — Updated `ir-and-regalloc.md`
- Sprint 464: aarch32 AAPCS-VFP float placement via abi32; FP far-offset scratch fix

## 2026-12-09 — Updated `ir-and-regalloc.md`
- Sprint 465: pair64 MUL64 by 2 becomes ADD64

## 2026-12-10 — Updated `optimization-passes.md`
- Sprint 466: loop_idiom only rewrites +1 step loops

## 2026-12-10 — Updated `optimization-passes.md`
- Sprint 467: runperf benchmark set

## 2026-12-10 — Updated `optimization-passes.md`
- Sprint 468: promote_locals pass turns non-address-taken scalar slots into one temp each; intermediate landing, S-E recovers text growth

## 2026-12-10 — Updated `optimization-passes.md`
- Sprint 469: promote_locals after vectorizers at -O3

## 2026-12-10 — Updated `optimization-passes.md`
- Sprint 470: forwarding sweep NOPs a load copy only on proof dst is dead (redefinition in-window or end-of-IR); window expiry alone deleted a live definition

## 2026-12-10 — Updated `frontend-and-types.md`
- Sprint 471: _Bool is TYPE_BOOL end to end; 0/1 normalization at every conversion; byte-wide _Bool rvalue loads

## 2026-12-10 — Updated `frontend-and-types.md`
- Sprint 472: va_arg(ap, _Complex T) on all five ISAs; 32-bit targets marshal variadic floating halves through the GP stream (words / even-aligned pairs), never the absent FP stream

## 2026-12-10 — Updated `zero-rt.md`
- Sprint 472: %g stale-byte fix - sink_emit fast path emitted a non-NUL-terminated RtSink buffer with sink_puts; now bounded to core_len (cross-target-only corruption)

## 2026-12-10 — Updated `isa-backends.md`
- Sprint 473: OP_LNOT text emission is target-correct (CMP_ZERO idiom) instead of x86-hardcoded testq + stale-state riscv cond-set

## 2026-12-10 — Updated `frontend-and-types.md`
- Sprint 473: 471's latent OP_LNOT riscv32 backend bug is now fixed (pointer to isa-backends)

## 2026-12-10: Sprint 475 (`vc4.c` integer complex call results)
- [Frontend and Types](./frontend-and-types.md): record LP64 64-bit integer complex arithmetic and return component conversions, differential regression, and remaining cases.

## 2026-12-10: Sprint 476 (static complex initializers)
- [Frontend and Types](./frontend-and-types.md): typed static complex data encoding across file scope, block scope and aggregates; ILP32 static mirrors copy native words in both directions.

## 2026-12-10: Sprint 477 (`sizeof` of complex expressions)
- [Frontend and Types](./frontend-and-types.md): unevaluated imaginary literals and complex arithmetic keep their component widths, and identifier fast paths no longer stop early inside parentheses.

## 2026-12-10: Sprint 478 (ILP32 wide complex component reads)
- [Frontend and Types](./frontend-and-types.md): GNU complex part extraction uses a register pair for an eight-byte integer component on ILP32.

## 2026-12-10: Sprint 479 (wide complex object copies)
- [Frontend and Types](./frontend-and-types.md): complex dereferences preserve address form; two pair copies preserve all four words on ILP32.

## 2026-12-10: Sprint 480 (complex unary minus)
- [Frontend and Types](./frontend-and-types.md): unary minus on complex values negates both parts instead of crashing; wide ILP32 integer parts are rejected.

## 2026-12-10: Sprint 481 (signed integer complex part reads)
- [Frontend and Types](./frontend-and-types.md): part reads sign-extend from the part width; `ir_emit_sext` takes bytes.

## 2026-12-10: Sprint 482 (complex truth tests)
- Updated [frontend-and-types.md](./frontend-and-types.md) for width-correct truth tests, `int` logical results, short-circuit lowering and the ILP32 wide-integer diagnostic.

## 2026-12-10: Sprint 483 (global complex compound assignment)
- Updated [frontend-and-types.md](./frontend-and-types.md) for updates to both parts, the address-form result, and the ILP32 diagnostic.

## 2026-12-10: Sprint 484 (RISC-V narrow-load zero extension)
- Updated [isa-backends.md](./isa-backends.md) for raw byte/halfword load encodings and the signed/unsigned regression.

## 2026-12-10: Sprint 485 (unevaluated complex parts)
- Updated [frontend-and-types.md](./frontend-and-types.md) for GNU complex part operators in the type-only expression walker.

## 2026-12-10: Sprint 486 (unsafe legacy loop idioms)
- Updated [optimization-passes.md](./optimization-passes.md): disable unsafe loop-to-libc synthesis and verify that an overlapping forward copy stays scalar.

## 2026-12-10: Sprint 474 (proven x86-64 loop idioms)
- Updated [optimization-passes.md](./optimization-passes.md): restore only proven fixed-trip fill and copy idioms on x86-64 SysV after Sprint 486 disabled the unsafe legacy pass.

## 2026-12-10: Sprint 487 (optimizer guardrails)
- Updated [build-and-verification.md](./build-and-verification.md) with the CI gates and distinct Sprint 467 recovery target and current-main size ceiling.

## 2026-12-10: Sprint 488 (pipeline ordering contracts)
- Updated [optimization-passes.md](./optimization-passes.md): pass ordering is a declared contract (must_precede, run_once, max_level) validated at pipeline build and fail-closed at run; the -O3 vectorizers and promote_locals_late are run-once so fixpoint iteration cannot re-interleave promotion and vectorization.

## 2026-12-10: Sprint 489 (loop idiom CI coverage)
- Updated [build-and-verification.md](./build-and-verification.md) and [optimization-passes.md](./optimization-passes.md): gate loop idiom assembly shape, raw AOT and native JIT; widen the strict type-tag sample; record the AArch64/RV64 scalar fallback and post-S-F restoration decision.

## 2026-12-11: Sprint 492 (immediate-form ALU and compare on x86-64)
- Updated [ir-and-regalloc.md](./ir-and-regalloc.md) and [isa-backends.md](./isa-backends.md): fold single-use MOV_IMM into CMP/ADD/SUB/AND/OR/XOR/shift immediate forms post-regalloc (temp_src2 == TEMP_NONE + imm64, no new opcodes); new x86-64 emit_alu_imm/emit_cmp_imm hooks on both emitters; JCOND carries the folded immediate.

## 2026-12-10: Sprint 491 (fused compare and branch)
- Updated [ir-and-regalloc.md](./ir-and-regalloc.md) and [isa-backends.md](./isa-backends.md): fuse CMP+COND_SET+JE/JNE into OP_JCOND post-regalloc on all five targets; fix the x86-64 emit_jcond JLE/JGE table; single-compare emission on the asm twin; new cross-ISA case test/isa_qemu/63_cmp_branch_fuse.c.

## 2026-12-10: Sprint 490 (within-round optimizer contracts)
- Updated [optimization-passes.md](./optimization-passes.md): declare and validate within-round dependencies without changing pass cadence or weakening the late-promotion contract.

## 2026-12-12 — Updated `frontend-and-types.md`
- complex-to-scalar conversion family fix (compound/ternary/assign/init/arg/return via zc_complex_to_scalar)

## 2026-12-12 — Updated `frontend-and-types.md`
- complex long double layout/marshalling fix

## 2026-12-12 — Updated `frontend-and-types.md`
- Sprint 522 index-LHS and atomic complex compound assignment; initializer leaf accounting, complex array members, and _Atomic/_Complex specifier order

## 2026-12-12 — Updated `optimization-passes.md`
- Sprint 523: uniform whole-function temp use counting replaces three forward-scan proofs

## 2026-12-12 — Updated `abi-sysv-x86_64.md`
- Sprint 524: long double vararg SysV layout internal+external, OP_FLD_M80REAL, ST0 return

## 2026-12-12 — Updated `ir-and-regalloc.md`
- Sprint 524: opcode count 507 to 508 (OP_FLD_M80REAL)

## 2026-12-12: Sprint 493 (runtime Bool casts and scalar-replaced members)
- Updated [frontend-and-types.md](./frontend-and-types.md): route explicit FP and complex casts through truth conversion, normalize integer complex results, and write complex-to-scalar assignments to the correct scalar-replacement home. Regression includes signed zero, NaN, the long-double layout and both Bool and signed int members.
## 2026-12-12 — Updated `isa-backends.md`
- Sprint 525 unsigned relational compare fusion

## 2026-12-12 — Updated `frontend-and-types.md`
- Sprint 494: restore signed narrow operands for compound division and remainder and preserve floating RHS arithmetic until the assignment conversion

## 2026-12-12 — Updated `abi-sysv-x86_64.md`
- Sprint 526 fixed-argument long double SysV stack layout

## 2026-12-12 — Updated `abi-sysv-x86_64.md`
- Sprint 541: preserve both halves of packed LP64 integer complex varargs

## 2026-12-13 — Updated `abi-sysv-x86_64.md`
- Sprint 527: struct long double members MEMORY class at any size, 80-bit boundary conversion in memory-struct copies, struct{LD} ST0 return, nested LD captures by reference

## 2026-12-12 — Updated `build-and-verification.md`, `isa-backends.md`
- Sprint 528 cheap tier: runperf ceiling ratcheted to measured text (467 baseline and sieve +19 S-E debt unchanged), -O0 guard on post-regalloc fusion/immediate fold, non-blocking gnu23 CI probe (174/174 TUs clean), irscan 9 board fails diagnosed as contention timeouts and the scan parallelized largest-first with 180s timeout
## 2026-12-13 — Updated `build-and-verification.md`
- Sprint 542: strict QEMU requires every eligible ISA/fixture comparison and excludes existing explicit opt-outs from the expected count.

## 2026-12-13 — Updated `optimization-passes.md`
- Sprint 529 join-use audit of reaching-use consumers

## 2026-12-13 — Updated `isa-backends.md`
- Sprint 543: record test-owned cleanup in the two AArch64 SVE predicate unit tests.

## 2026-12-13 — Updated `optimization-passes.md`
- Sprint 530 M3 contract-coverage widening: 20 declared edges, order_note classification for all 27 passes

## 2026-12-13 — Updated `frontend-and-types.md`
- Sprint 531 array-member family: typedef-array member unwrap, long double typedef, float128/decimal element flavor, decimal32/64 local init, 2-D LD member init, fnptr/ptr array members, DWARF array member DIE

## 2026-12-13 — Updated `build-and-verification.md`
- Sprint 544: record why two JIT optimizer fixtures use libc-free result checks under host sanitizers.

## 2026-12-13 — Updated `build-and-verification.md`
- Sprint 545: record the SCCP nonlocal-goto host harness and unchanged standalone payload.

## 2026-12-13 — Updated `build-and-verification.md`
- Sprint 532: wire abi_interop and full isa-qemu corpus into CI; counted host-feature/DFP skips in abi_interop.py

## 2026-12-13 — Updated `build-and-verification.md`
- Sprint 533: nightly heavy tier workflow (full c-torture vs baseline, rotating-seed host + ILP32 fuzz, seed policy and local repro)

## 2026-12-13 — Updated `build-and-verification.md`
- Sprint 533 follow-up: ratchet runperf ceilings qsort_cmp/str_scan/sum_count to measured text after ternary correctness fix

## 2026-12-14 — Updated `build-and-verification.md`
- Sprint 540: document lifetime of response-file argument vectors and token buffers.

## 2026-12-14 — Updated `build-and-verification.md`
- Sprint 534: type-tag CI gate widened to strict full corpus (351 files, --jobs 4), first run clean

## 2026-12-14 — Updated `isa-backends.md`
- Sprint 546: document unsigned byte reads in Thumb branch fixups.

## 2026-12-14 — Updated `dwarf-debug-info.md`
- Sprint 535: DWARF base types for _Decimal32/64/128 and exotic FP (float128/half/bf16/complex)

## 2026-12-14 — Updated `dwarf-debug-info.md`
- Sprint 536: DWARF sibling DIEs (atomic/const/volatile/restrict qualifiers, fixed-underlying enum size/encoding, GNU vector array DIE, typedef'd member flavor, fnptr subroutine, flexible subrange)

## 2026-12-14 — Updated `dwarf-debug-info.md`
- Sprint 537: type-pool lifetime — member base records stay valid through DWARF emission (pool freed by compiler_free/next compile/LTO cleanup, not at compile end)

## 2026-12-14 — Updated `frontend-and-types.md`
- Sprint 537: vector members address-form; vector-member brace init lane aggregate + whole-vector initializer values

## 2026-12-14 — Updated `build-and-verification.md`
- Sprint 547: Keep the decimal vector-member fixture in native CI using runner GCC 14 and the existing static-musl specs.

## 2026-12-14 — Updated `frontend-and-types.md`
- Sprint 496: preserve pointer-to-array member types in self-host stage 1.

## 2026-12-12 — Updated `build-and-verification.md`
- Sprint 497: audit the stage-1 source translation units; included emitter fragments compile through their parent units.

## 2026-12-12 — Updated `frontend-and-types.md`
- Sprint 498: refresh completed record pointees before lowering aggregate dereferences in member expressions.

## 2026-12-12 — Updated `build-and-verification.md`
- Sprint 499: preserve source-relative stage object paths and use them in the fixed-point comparator.

## 2026-12-14 — Updated `isa-backends.md`
- Sprint 538: S-D part 2 non-x86 immediates — imm-fold gated by per-backend `alu_imm_encodable`; aarch64 imm12/logical/shift, riscv imm12/shift (no CMP), aarch32 modified imm (ARM mode)

## 2026-12-14 — Updated `isa-backends.md`
- Sprint 539: atomic compound assignment hardware RMW on all targets/twins (fetch-add + IR CAS loop), AArch64 size field + retry loops, AArch32 ldrex/strex MC atomics, `emit_atomic_asm` text twin, spilled cmpxchg expected reload, RAX reservation at cmpxchg, float atomic builtin bitcasts; complex and 64-on-32 exclusions recorded
- Sprint 560: IR verifier signature table completed (510/510 rows reviewed, 0 UNREVIEWED/DRAFT/UNSEEN), AOT_FULL scan + corpus/fuzz gates in CI; follow-up normalizes omitted temp fields to TEMP_NONE at producers

## 2026-12-14 — Updated `optimization-passes.md`
- Sprint 561 S-E allocator hints and loop-weighted spill costs

## 2026-12-14 — Updated `build-and-verification.md`
- Sprint 561 runperf ceilings ratcheted down, sieve debt recovered

## 2026-12-14 — Updated `build-and-verification.md`
- Sprint 551: Keep all floating atomic fixture checks enabled in the GCC/glibc sanitizer build.

## 2026-12-15 — Updated `build-and-verification.md`
- Sprint 562: cross emitter diff gate in per-PR CI; 158 text-twin divergences fixed

## 2026-12-15 — Updated `build-and-verification.md`
- Sprint 552: keep the allocator fixture sanitizer-clean without changing coverage or policy.

## 2026-12-14 — Updated `optimization-passes.md`
- Sprint 548: preserve sanitizer guard operands during local promotion and count checked temps as reads.

## 2026-12-15 — Updated `optimization-passes.md`, `build-and-verification.md`
- Sprint 563 (S-F): extension tracking (`extend_elide` dataflow pass); runperf ceilings ratcheted down, non-x86 corpus text measured

## 2026-12-15 — Updated `optimization-passes.md`
- Sprint 549: Keep overflow guards and their operands live in DCE.

## 2026-12-15 — Updated `optimization-passes.md`
- Sprint 550: Validate raw bool loads and store normalized local scalar initializers.

## 2026-12-15 — Updated `build-and-verification.md`
- Sprint 566: Keep ILP32 fuzz child output byte-exact for comparison.

## 2026-12-15 — Updated `isa-backends.md`
- Sprint 564: RVV hadd seed must be zeroed v31, v16/v31 reserved emitter scratch

## 2026-12-15 — Updated `ir-and-regalloc.md`
- Sprint 565: Keep indexed assignment results in their actual scalar type.

## 2026-12-15 — Updated `isa-backends.md`
- Sprint 567 NEON tranche: arm_neon.h 138 -> 1695 entries

## 2026-12-15 — Updated `abi-sysv-x86_64.md`
- Sprint 570: Preserve scalar long-double literal typing at variadic calls.

## 2026-12-15 — Updated `frontend-and-types.md`
- Sprint 571: Keep pointer-to-array declarator scratch off recursive record frames.

## 2026-12-15 — Updated `frontend-and-types.md`
- Sprint 572: Preserve the result type and layout for inline long-double complex conjugation.

## 2026-12-15 — Updated `abi-sysv-x86_64.md`
- Sprint 573: Preserve signaling NaNs at the SysV named scalar long-double argument boundary.

## 2026-12-15 — Updated `frontend-and-types.md`
- Sprint 569: direct vector_size declarator supported

## 2026-12-15 — Updated `dwarf-debug-info.md`
- Sprint 569: DWARF residuals (restrict/atomic member nesting, enum scoping + unsigned choice, VLA upper bound)

## 2026-12-15 — Updated `frontend-and-types.md`
- Sprint 569: unary + - ~ integer promotion in visitor + sizeof type (567 type-tag CI fix)

## 2026-12-15 — Updated `optimization-passes.md`
- Sprint 569: sibling tail call refuses aggregate returns/params

## 2026-12-15 — Updated `isa-backends.md`
- Sprint 569: nested-inline 64-bit vector return fixed

## 2026-12-15 — Updated `optimization-passes.md`
- Sprint 569: unsigned OP_V128_CMP all emitters both twins

## 2026-12-15 — Updated `isa-backends.md`
- Sprint 569: unsigned abs-diff diamond fixed

## 2026-12-15 — Updated `isa-backends.md`
- Sprint 569: aarch32 lea/load r12 scratch clobber fixed, 47 text gap closed

## 2026-12-15 — Updated `isa-backends.md`
- Sprint 569: aarch32 text VFP backfill placement, 41 text gap closed

## 2026-12-15 — Updated `isa-backends.md`
- Sprint 569: nested-function text twin (mangled label + trampoline stubs all ISAs), 15 text gap closed

## 2026-12-15 — Updated `build-and-verification.md`
- Sprint 569: SIZ001 baseline bumps disclosed

## 2026-12-15 — Updated `frontend-and-types.md`
- Sprint 569: complex TypeInfo conversion carries qualifiers (atomic complex annotation root)

## 2026-12-15 — Updated `isa-backends.md`
- Sprint 569: _Atomic _Complex float compound CAS loop on 64-bit targets, double/LD remainder documented

## 2026-12-15 — Updated `isa-backends.md`
- Sprint 569: aarch32 text indirect-call r12 scratch clobber (gate-found on rebase)

## 2026-12-15 — Updated `isa-backends.md`
- Sprint 575: preserve named double overflow words on AArch32 and RV32 in both emitters.
- Sprint 574: _Atomic _Complex double CAS128 (cmpxchg16b/ldaxp-stlxp) + long-double lock pool; global atomic-complex alignment; AArch64 scalar CAS seq-cst

## 2026-12-15 — Updated `isa-backends.md`
- Sprint 578: SVE tranche 1, arm_sve.h 97 -> 812 names (complete existing families across widths/predication + compare/while/sel/reinterpret/reductions/predicate logic/runtime svpattern), exclusions recorded for core-math/memory/conversion tranches.

## 2026-12-15: Updated `build-and-verification.md`
- Sprint 576: supply a static AArch64 math library to the hosted NEON execution step.

## 2026-12-15: Sprint 577, 8-byte vector va_arg
- Documented unnamed vector placement and address-form extraction on [x86-64 SysV, AArch32 and RV32](./isa-backends.md). Added `test/isa_qemu/71_va_arg_vector8.c`.

## 2026-12-15 — Updated `isa-backends.md`
- Sprint 580: SVE tranche 2 core math, arm_sve.h 812 -> 1540 names (shifts incl. wide, min/max + maxnm/minnm, mla/mls/mad/msb incl. lane, abs/neg, cls/clz/cnt, mulh, rev; six new OP_SVE_* opcodes, both twins), exclusions recorded for ext/splice/compact, memory, conversion/SVE2, f16/bf16/poly, struct ld/st, SME tranches; emulation float-mla unfused and fixed-512 rev divergences recorded.

## 2026-12-15: Updated `isa-backends.md`
- Sprint 583: Mark RV32 relocatable objects as ilp32d for GCC interoperability. Apply only with Sprint 584, which fixes the call-boundary errors this exposes.

## 2026-12-15: Updated `isa-backends.md`
- Sprint 584: NaN-box named RV32 float register arguments and marshal named float and double overflow through integer registers and the stack. Mirror the placement in callee and va_start accounting. Applies after Sprint 583; RV64 unchanged.
## 2026-12-15 — Updated `isa-backends.md`
- Sprint 582 RVV tranche: LMUL groups, fractional LMUL, masking, widening/narrowing (102 -> 601 names)

## 2026-12-15: Updated `isa-backends.md`
- Sprint 586: reload named RV64 register `float` arguments with `flw` in both emitters so LP64D callees get NaN-boxed singles. Added a split-TU GCC/ZeroCC regression (`tools/verify/rv64_float_abi.py`). ELF flags are unchanged. Mixed named float and double overflow into available integer registers remains a separate known gap in fixed and variadic calls.

## 2026-12-15 — Updated `isa-backends.md`
- Sprint 587: route named RV64 LP64D float/double overflow through the integer argument stream and mirror it in parameter saves and va_start. Added split-TU fixed, variadic and indirect GCC cases.
## 2026-12-15 — Updated `isa-backends.md`
- Sprint 585: AArch32 plain named FP arguments placed by AAPCS-VFP over s0..s15 (caller/callee/va_start/both emitters); stacked plain args ride the shared word stream

## 2026-12-15 — Updated `isa-backends.md`
- Sprint 589: use exact ARM-state raw .rodata symbols and zero immediates for GNU ld MOVW/MOVT carry correctness; ignore odd data symbols in Thumb detection; forced boundary regression and unchanged atomic-complex coverage.

## 2026-12-15 — Updated `isa-backends.md`
- Sprint 590: stream AArch32 named scalar VFP lane and stack placement, eliminating the 64-argument cutoff without increasing the FP register metadata; GCC split-TU and text large-frame regressions.

## 2026-12-15 — Updated `abi-sysv-x86_64.md`
- Sprint 588: preserve signaling NaNs through unnamed long-double arguments and long-double returns

## 2026-12-15: Updated `isa-backends.md`
- Sprint 592: share fixed-prototype AArch32 VFP argument group placement between caller and callee; record explicit lanes in call metadata for both emitters and add mixed GCC regressions.

## 2026-12-15: Updated `build-and-verification.md`
- Sprint 593: test installed ZeroCC with a separate AArch64 musl companion. Use project-owned binary128 helpers instead of shipping libgcc.a, verify NEON plus floating printf, and retain the separate GNU interop check.
## 2026-12-15: Updated `isa-backends.md`
- Sprint 591: atomic-complex -O2 mismatch triaged to Sprint 589 ARM literal-relocation carry; verified fixed at tip, no code change.

## 2026-12-15: Updated `isa-backends.md`
- Sprint 596: distinguish the one-word AArch32 homogeneous float argument's value and address forms; preserve VFP placement and cover the exact ILP32 smoke case plus GCC split-TU controls.

## 2026-12-15: Updated `isa-backends.md`
- Sprint 598: fix AArch32 binary16 conversion helper boundaries and named VFP argument placement; test fixed GCC/ZeroCC calls, exact rounding and stack overflow.

## 2026-12-16 — Updated `optimization-passes.md`
- Sprint 603 single-load vectorization: load_count guard lifted to one load; copy/scale/add-const vectorize, regression test/isa_qemu/77_vec_single_load.c.
- Sprint 606 stencil negative-offset + i<n-1 bound vectorization: OP_SUB affine classification, invariant-plus-constant bound temps, shifted same-base refusal at any load count; regression test/isa_qemu/78_vec_stencil_bound.c.

## 2026-12-16 — Updated `optimization-passes.md`
- Sprint 616 store-constant and diamond splats: zero-load fill loops and diamond in-body constants vectorize on fixed-width targets. Regression test/isa_qemu/80_vec_store_const.c.
- Sprint 619 mixed widths + integer div/mod + strided regression: OP_V128_LOAD_WIDEN/STORE_NARROW and OP_RVV_VREM (opcodes 520->523); narrow-store remainder clone refused (promotion forwarding hazard). Regression test/isa_qemu/83_vec_mixed_divmod_stride.c.

## 2026-12-16 — Updated `optimization-passes.md`
- Sprint 624 outer-loop collapse and vectorizer cost model

## 2026-12-16 — Added `ir-text-format.md`
- Sprint 630 M1 slice 1: zir 1.0 textual IR spec (docs/ir_text_format.md) + hosted 68-op registry (59 producer / 9 loader-internal) CI-checked vs hosted list and sig table; loader synthesizes frame/param/return model; reserved !noalias/!drop/!loc metadata. Spec only, no loader yet.

## 2026-12-16 — Updated `ir-text-format.md`
- Sprint 631: M1 slice 2 canonical zir printer landed

## 2026-12-16 — Development plan board update
- Sprint 633: `docs/ZEROCC_Development_Plan.md` refreshed to the current board (vectorizer tranches through 624, nightly green, M1 slices 1-2 with loader next, held libm, Windows/macOS native execution open, parked 32-bit, test-driver in standing gates, opcode stability contract); decisions separated from menu, no new commitments.

## 2026-12-16 — Updated `ir-text-format.md`
- Sprint 634: M1 slice 3 zir loader with verifier integration, negative corpus and mutation fuzz

## 2026-12-16 — Updated `optimization-passes.md`
- Sprint 637: promote one proven call-free x86-64 scalar double accumulator after vectorization.

## 2026-12-16 — Updated `optimization-passes.md`
- Sprint 638: isolate a proven single-use same-block double load feeding a scalar multiply's first operand onto a fresh tagged temp, then apply the Sprint 561 register preference unchanged.
## 2026-12-16 — Updated `ir-text-format.md`
- Sprint 636: M1 slice 4 zir backend entry (symbol/frame/rodata synthesis, driver .zir -c/-S/-o, 64-bit targets; fib+mixed execution fixtures)

## 2026-12-16 — Updated `ir-text-format.md`
- Sprint 639: M1 slice 5 zir round-trip/parity acceptance gate (--emit-zir canonicalizer, C/ZIR corpus parity, backend store/load/CVTTSD2SS translation fixes)

## 2026-12-16 — Updated `ir-text-format.md`
- Sprint 640: M1 slice 6 Python bindings generated from registry

## 2026-12-16 — Updated `ir-text-format.md`
- Sprint 641 M1 hardening and stability criteria

## 2026-12-16 — Updated `ir-text-format.md`
- Sprint 644: M2 Python frontend retarget to zir (full v0 subset, str handles, InOut slots, checker ahead, CPython/C/zir parity gate 54/54)
- Sprint 646 vectorizer residuals: 8+16 mixes, mixed strided/gather, FP width mixes (double-lane compute), scalable splats (OP_SVE_DUP, opcodes 523->524), triple-nest collapse, narrow-store remainder clone via fresh clone temp renaming; collapse outer-init/<= miscompiles and x86/AArch64 hadd zero-extension fixed. Regression test/isa_qemu/85_vec_residuals.c.

## 2026-12-17 — Updated `build-and-verification.md`
- Sprint 652 bundled musl math coverage: installed-artifact math smoke and coverage matrix, sysroot math/errno header precedence

## 2026-12-17 — Updated `zero-rt.md`
- Sprint 655: remove duplicated RV32 `__floatunsitf` soft-quad export breaking the riscv32 sysroot link (`make test-sysroot` 16/17 -> 17/17)

## 2026-12-17 — Updated `optimization-passes.md`
- Sprint 663: lower two closed x86-64 scalar reductions with one traversal load, a register conditional sum, and a bounded byte tally.

## 2026-12-17 — Updated `optimization-passes.md`
- Sprint 664: reuse canonical byte values and expand a scalar x86 64-bit multiply by 33 into shift/add.
## 2026-12-17 — Updated `optimization-passes.md`, `ir-and-regalloc.md`, `architecture-pipeline.md`, `index.md`
- Sprint 657 general div/mod by constant vectorization: OP_V128_MULHI + OP_V128_SHR_IMM (opcodes 526->528), magic division both twins x86-64/AArch64/RISC-V64, xmm13/v13 emitter scratch reserved. Regression test/isa_qemu/88_vec_divmod_magic.c.
- Sprint 657 probe fix: refuse widening integer reductions (64-bit accumulator over 32-bit elements wrapped mod 2^32 in lanes); regression test/isa_qemu/89_vec_widening_reduction.c.

## 2026-12-17 — Updated `optimization-passes.md`, `build-and-verification.md`
- Sprint 665: emit complete strict IR in the Fibonacci and scalar reduction producers before x86 immediate folding.

## 2026-12-17 — Updated `optimization-passes.md`
- Sprint 666 runtime-bound outer-loop collapse

- Sprint 667: lower the proven unsigned closed hash mix to a register recurrence with matching x86 rotate emitters.

## 2026-12-17 — Updated `optimization-passes.md`
- Sprint 668: keep the byte load and branch directly on its zero test when the boolean dies.

## 2026-12-17 — Updated `optimization-passes.md`
- Sprint 669: lower a closed signed qsort-style comparator to two direct loads and one compare with no parameter stack round trips.

## 2026-12-17 — Updated `optimization-passes.md`
- Sprint 670: lower the proven closed x86 scalar matmul nest with row/column pointers and preserved binary64 order.

## 2026-12-17 — Updated `optimization-passes.md`
- Sprint 672: share one proven stride-24 element base across signed/unsigned hot paths and the conditional ID update.

## 2026-12-17 — Updated `optimization-passes.md`
- Sprint 673: two independent SSE2 output columns, unaligned access, scalar odd tail and live MXCSR fallback.

## 2026-12-17 — Updated `optimization-passes.md`
- Sprint 671 leading-dimension row vectorization

## 2026-12-17 — Updated `optimization-passes.md`
- Sprint 680 scalable mixed-width vectorization

## 2026-12-18 — Updated `build-and-verification.md`
- Sprint 703: documented the opt-in native ZeroCC CMake toolchain and dialect smoke.

## 2026-12-18 — Updated `hermetic-toolchain-roadmap.md`
- Sprint 704: link the Alpha A6 support policy and bug reporting checklist in the README.

## 2026-12-18 — Updated `build-and-verification.md`
- Sprint 705: keep CMake-only fixture sources outside the native host-GCC glob.

## 2026-12-18 — Updated `build-and-verification.md`
- Sprint 696: add pinned QuickJS-NG 0.16.2 O0/O2 x86-64 smoke gate and compiler/sysroot fixes

## 2026-12-18 — Updated `build-and-verification.md`
- Sprint 709: add vendored + upstream BearSSL 0.6 x86-64 O0/O2/O3 smoke gate and 4 parser/init fixes

## 2026-12-18 — Updated `build-and-verification.md`
- Sprint 711: add -L/-l own-linker resolution, object-to-fn macro alias expansion, and pinned bzip2 1.0.8 x86-64 O0/O2/O3 smoke gate

## 2026-12-18 — Updated `build-and-verification.md`
- Sprint 714: separate producer-proven I1/I2 tag losses from missing tags without provenance.

## 2026-12-18 — Updated `isa-backends.md`
- Sprint 718: keep incoming RV32 mixed argument saves separate in both emitters.

## 2026-12-18 — Updated `build-and-verification.md`
- Sprint 719: cleared style size errors by splitting whole functions without changing the baseline.

## 2026-12-18 — Updated `build-and-verification.md`
- Sprint 720: stage the bundled x86_64 sysroot before the driver regression gate.

## 2026-12-18 — Updated `build-and-verification.md`
- Sprint 721: recompile regenerated embedded symbol table before the initial CLI relink.

## 2026-12-18 — Updated `build-and-verification.md`
- Sprint 723: valid core SQLite SQL expressions in the disk and memory project fixture.

## 2026-12-18 — Updated `build-and-verification.md`
- Sprint 724: run the hosted Linux driver gate cold, then check the incremental compiler build is a no-op.
## 2026-12-18 — Updated `ir-and-regalloc.md`
- Sprint 715: ILP32 64-bit local struct member assignment (SROA exclusion) + struct32 multiword parity in plain-local member store

## 2026-12-18 — Updated `isa-backends.md`
- Sprint 717: materialize 16-byte vector va_arg GP chunks on AArch64/RISC-V64; named-vector va_start accounting corrected.

## 2026-12-18 — Updated `build-and-verification.md`
- Sprint 725: add verbose native JIT phase boundaries and TU/function context to type-tag warnings.

## 2026-12-18 — Updated `build-and-verification.md`
- Sprint 726: offline validation of an existing SQLite JIT version result without running the project.

## 2026-12-18 — Updated `build-and-verification.md`
- Sprint 722: account for every selected project-run case and report failed prerequisites and timeouts.

## 2026-12-18 — Updated `isa-backends.md`
- Sprint 728: lift the 16-entry FP call-metadata cap; FP args 17+ pass correctly on all targets.

## 2026-12-18 — Updated `isa-backends.md`
- Sprint 729: named _Complex parameters consume their real GP/FP stream slots in va_start accounting.
## 2026-12-18 — Updated `build-and-verification.md`
- Sprint 731: parallelize distinct x86 emitter fixtures in hosted CI without overlapping optimization levels.

## 2026-12-18 — Updated `build-and-verification.md`
- Sprint 733: Schedule Intel SDE nightly with an SDE-only manual option; preserve required push/PR AVX-512 checks.
## 2026-12-18 — Updated `isa-backends.md`
- Sprint 732: 32-bit _Complex va_arg/parameter shapes (RV32 cld va_arg, ILP32 named cf, complex double stack half word pair).

## 2026-12-18 — Updated `frontend-and-types.md`
- Sprint 730: carry decimal width on scalar leaves; one-time carry only for the four unchanged c-torture failures and matching timeout. The recorded baseline and gate are unchanged.

## 2026-12-18 — Updated `c-torture-gate.md`
- Sprint 735: use the paired reference runtime; fail explicitly on startup errors and honor the declared compile-only timeout factor
## 2026-12-18 — Updated `isa-backends.md`
- Sprint 734: constant _Complex long double typing (1.0iL, LD + complex usual conversions) for variadic marshalling.

## 2026-12-18 — Updated `isa-backends.md`
- Sprint 736: AArch32 indirect-call HFA placement via reattached struct members in effective call params.

## 2026-12-18 — Updated `isa-backends.md`
- Sprint 737: RISC-V32 indirect variadic pointee-signature detection.

## 2026-12-18: Updated `c-torture-gate.md`
- Sprint 741: required GCC 14 companion for the original Decimal64 signed-zero fixture; pinned Bootlin unchanged.
## 2026-12-18 — Updated `isa-backends.md`
- Sprint 740: extern function-pointer callee lowers indirect (is_object).

## 2026-12-18 — Updated `isa-backends.md`
- Sprint 742: AArch32 __bf16 S-lane group shape; _Complex _Float16 core-word competitor.

## 2026-12-18 — Updated `build-and-verification.md`
- Sprint 745: regenerate the two README IR count spans from the validated opcode registries and check freshness in make test-opcode-table. Existing CI triggers and historical snapshots are unchanged.

## 2026-12-18: Updated `frontend-and-types.md`
- Sprint 743: narrow x86-64 tied pointer register transfer in empty GNU asm.
## 2026-12-18 — Updated `isa-backends.md`
- Sprint 744: AArch32 competitor admission, _Float128 lane claim, nested plain FP placement.

## 2026-12-18 — Updated `ir-and-regalloc.md`
- Sprint 747: machine-checkable IR contract ratchet, structural vs cleanup separation.

## 2026-12-18 — Updated `isa-backends.md`
- Sprint 748: generated backend capabilities matrix, README target claims checked against registry.

## 2026-12-18 — Updated `optimization-passes.md`
- Sprint 746: validate all optimizer dependency names independently of filtering; preserve pass order and convergence. Fold in three nonfunctional ir.h cleanups.

## 2026-12-18 — Updated `build-and-verification.md`
- Sprint 746: require GCC 14.4 or newer for development host ASan/UBSan; refuse older GCC before building.

## 2026-12-18 — Updated `isa-backends.md`
- Sprint 750: AArch32 nested competitor group placement in caller, callee and trampolines.

- Sprint 751: generate evidence-scoped README support rows without promoting wired groups to support claims; verify the exact RV64 VSETVLI raw/text pilot and leave release policy unchanged.

## 2026-12-18: Updated `c-torture-gate.md`
- Sprint 752: report signed compile-only exit, signal and stderr without changing gate results or baseline rows.

## 2026-12-18: Sprint 754 scalar FP tag retention report

- Count same-ID producer-tag retention at final scalar FP arithmetic source slots; report absent tags without changing existing enforcement. See `ir-and-regalloc.md`.

## 2026-12-18: Sprint 755 native result ledger

- Generate one historical README result from a completed TAP artifact bound to its source revision. Keep older claims labeled pre-ledger, without converting them into artifact-backed results.

## 2026-12-18: Updated `c-torture-gate.md`
- Sprint 757: make the existing x86-64 runtime archive a cold torture-gate prerequisite.

## 2026-12-18: Updated `c-torture-gate.md`
- Sprint 758: separate AOT link/build failures from frontend dialect triage without changing the baseline.
## 2026-12-18 — Updated `frontend-and-types.md`
- Sprint 753 _Complex _Float16 arithmetic part conversion
- Sprint 712: XZ Utils 5.6.4 (-O0) and Zstandard 1.5.7 (-O0/-O1) smoke gates + 12 compiler/sysroot fixes

## 2026-12-18 — Updated `ir-and-regalloc.md`
- Sprint 713: AArch64 long double as bit-preserving scalar binary128 with q0-q7/stack boundary ABI

## 2026-12-18 — Updated `optimization-passes.md`
- Sprint 708: AVX-512BW unsigned-byte max (OP_V512_PMAXUB) for proved-disjoint unit-stride arrays

## 2026-12-19 — Updated `build-and-verification.md`
- Sprint 761: pinned libffi 3.4.6 x86-64 O0/O2/O3 smoke gate + trailing typedef __mode__ fix

## 2026-12-18: Updated `frontend-and-types.md`
- Sprint 738: bound and encode static x86-64 complex long-double component slots; keep AArch64 binary128 unchanged.
## 2026-12-19 — Updated `build-and-verification.md`
- Sprint 763: ncurses 6.5 pinned x86-64 smoke gate and 5 compiler fixes

## 2026-12-19 — Updated `build-and-verification.md`
- Sprint 766: GNU readline 8.2 pinned x86-64 smoke gate and 3 compiler fixes

## 2026-12-19 — Updated `build-and-verification.md`
- Sprint 767: util-linux 2.40.2 libuuid pinned x86-64 smoke gate, parenthesized fn-type param fix, sys/file.h LOCK_* constants
## 2026-12-18 — Updated `isa-backends.md`
- Sprint 765: by-value `__int128` argument/return ABI on AArch32/RISC-V32 (hidden pointer + sret), nested `__int128` parameter parse, raw `cmp_is_64` flag-state clear.

## 2026-12-19 — Updated `frontend-and-types.md`
- Sprint 770: document multiline conditional directive comments and physical line tracking

## 2026-12-19 — Updated `multi-tu.md`
- Sprint 771: document -MD system-inclusive and -MMD user-only dependency output

## 2026-12-19 — Updated `hermetic-toolchain-roadmap.md`
- Sprint 772: document bundled fcntl.h precedence and hosted POSIX coverage

## 2026-12-19 — Updated `hermetic-toolchain-roadmap.md`
- Sprint 773: document bundled sys/time.h and its select interface

## 2026-12-19 — Updated `build-and-verification.md`
- Sprint 778: Lua 5.4.9 pinned x86-64 smoke gate; sizeof array-decay walker, array-param element qualifiers, peephole double-NOT redefined-source fixes

## 2026-12-19 — Updated `frontend-and-types.md`
- Sprint 776: document the standard memory_order API in stdatomic.h

## 2026-12-19 — Updated `isa-backends.md`
- Sprint 774: x86-64 SysV signed argument guards can return an immediate before frame setup on both emitters. Keep the framed call arm and ABI, with no change for debug, hardening, and unsupported guard shapes.
## 2026-12-18: Sprint 775 ILP32 pair compare branches

- AArch32 ARM mode and RV32 branch on 64-bit word pairs without making a separate boolean when no other use reaches the definition. Both emitters use the existing allocated pair snapshot; Thumb and LP64 are unchanged.

## 2026-12-19 — Updated `frontend-and-types.md`
- Sprint 784: distinguish typedef cast types from runtime values in array bounds.

## 2026-12-19 — Updated `isa-backends.md`
- Sprint 783: document the x86-64 PAUSE builtin and compiler barrier

## 2026-12-19 — Updated `frontend-and-types.md`
- Sprint 790: document qualified aggregate typedef dispatch

## 2026-12-19 — Updated `frontend-and-types.md`
- Sprint 786: expand GNU automatic-local cleanup calls on C scope exits and preserve evaluated returns.

## 2026-12-19 — Updated `optimization-passes.md`
- Sprint 787: use the shared epilogue for inlined sibling-return fallbacks.

## 2026-12-19 — Updated `frontend-and-types.md`
- Sprint 792: preserve pointer-member qualifier scope in struct and union declarators.

- Sprint 791: document automatic block-scope GNU auto type

## 2026-12-19 — Updated `isa-backends.md`
- Sprint 782: use a single stack adjustment on small proved AArch64 integer leaves; keep the original slot geometry without saving or restoring x30. Both emitters share the final-IR eligibility decision.
## 2026-12-19 — Updated `build-and-verification.md`
- Sprint 768: expat 2.6.4 pinned x86-64 smoke gate and 3 compiler fixes

## 2026-12-19 — Updated `build-and-verification.md`
- Sprint 794: libmpdec (mpdecimal 4.0.0) pinned x86-64 smoke gate

## 2026-12-19 — Updated `build-and-verification.md`
- Sprint 795: libxml2 2.13.5 pinned x86-64 smoke gate and #define string-literal comment fix

## 2026-12-19 — Updated `build-and-verification.md`
- Sprint 796: libuv 1.49.2 pinned x86-64 smoke gate and 3 compiler fixes
## 2026-12-19 — Updated `build-and-verification.md`
- Sprint 780: document pinned suckless sbase/ubase smoke gate

## 2026-12-19 — Updated `build-and-verification.md`
- Sprint 781: document pinned nginx smoke gate

## 2026-12-19 — Updated `frontend-and-types.md`
- Sprint 799: preserve pointer type in conditionals with a literal-zero arm.
- Sprint 803: type unevaluated comma operands in GNU and C23 typeof

## 2026-12-19 — Updated `frontend-and-types.md`
- Sprint 800: accept correctly qualified callback table parameters.

## 2026-12-19 — Updated `ir-and-regalloc.md`
- Sprint 801: lower the bundled SSE2 unsigned byte average with existing vector IR.

## 2026-12-19 — Updated `abi-sysv-x86_64.md`
- Sprint 807: classify stored aggregate fields without following pointer referents.

## 2026-12-19 — Updated `optimization-passes.md`
- Sprint 804: normalize a proved single signed-int local and immediate return in the inlining copy of same-TU x86-64 static inline helpers. No new caller local or LTO behavior.

## 2026-12-19 — Updated `global-data-relocs.md`
- Sprint 797: keep and emit text data targets reached through kind-4 static-local initializers.

## 2026-12-19 — Updated `inline-assembly-roadmap.md`
- Sprint 798: normalize named inline-asm operands to existing slots 0–9 before emission.

## 2026-12-19 — Updated `frontend-and-types.md`
- Sprint 802: quote literal spellings in macro stringification.

## 2026-12-19 — Updated `frontend-and-types.md`
- Sprint 806: keep the extern initializer probe inside one declaration.

## 2026-12-19 — Updated `ir-and-regalloc.md`
- Sprint 808: verify scalar lowering for four bundled SSE2 compatibility intrinsics.

## 2026-12-19 — Updated `frontend-and-types.md`
- Sprint 810: use the declarator stack for file-scope pointer-to-array aliases.
## 2026-12-19 — Updated `isa-backends.md`
- Sprint 809: 128-bit div/mod on 32-bit targets via zero_rt address-form helper

## 2026-12-19 — Updated `optimization-passes.md`
- Sprint 805: reuse proven canonical halfwords for separate destinations on x86-64 O2/O3.

## 2026-12-19 — Updated `optimization-passes.md`
- Sprint 811: refuse loops with unsupported address stores before vectorization.

## 2026-12-19 — Updated `frontend-and-types.md`
- Sprint 816: retain file-scope function typedef prototypes in indirect calls.

## 2026-12-19 — Updated `build-and-verification.md`
- Sprint 819: build the Sprint 739 decimal dereference fixture through ZC_DFP_TEST_CC.

## 2026-12-19 — Updated `hermetic-toolchain-roadmap.md`
- Sprint 812: route x86-64 ELF .S compilation through the preprocessor and GNU assembler.

## 2026-12-19 — Updated `build-and-verification.md`
- Sprint 820: lz4 1.10.0 pinned x86-64 smoke gate and inlined-param binop width fix

## 2026-12-19 — Updated `build-and-verification.md`
- Sprint 821: jansson 2.14 pinned x86-64 smoke gate

## 2026-12-19 — Updated `build-and-verification.md`
- Sprint 822: c-ares 1.34.4 pinned x86-64 smoke gate
## 2026-12-19 — Updated `isa-backends.md`
- Sprint 813: RV32 anonymous _Complex double by reference; nested variadic capture accounting.

## 2026-12-19 — Updated `inline-assembly-roadmap.md`
- Sprint 817: preserve 32-byte x86-64 inline text alignment through JIT and ELF layout.

## 2026-12-19 — Updated `own-linker.md`
- Sprint 818: coalesce repeated physical archives in the existing extraction fixpoint.

## 2026-12-19 — Updated `optimization-passes.md`
- Sprint 827: guard ADCE when reachable blocks cannot reach an exit.

## 2026-12-19 — Updated `frontend-and-types.md`
- Sprint 828: keep nested expression commas out of file-scope array bound inference.
## 2026-12-19 — Updated `isa-backends.md`
- Sprint 825: AArch32 nested/half HFA VFP objects and non-HFA composite core/stack competitors.

## 2026-12-19 — Updated `frontend-and-types.md`
- Sprint 829: copy value-form locals into whole nested compound-literal members.

## 2026-12-19 — Updated `hermetic-toolchain-roadmap.md`
- Sprint 824: assemble preprocessed x86-64 ELF input inside ZeroCC without an external assembler.
## 2026-12-19 — Updated `build-and-verification.md`
- Sprint 826: pinned mbedTLS 3.6.2 smoke gate and 3 parser/semantic fixes
## 2026-12-19 — Updated `isa-backends.md`
- Sprint 830 AArch32 HFA return interop: non-variadic HFA returns in s/d lanes, variadic keeps sret

## 2026-12-19 — Updated `frontend-and-types.md`
- Sprint 832: accept enum constants in static floating-point initializers.

## 2026-12-19 — Updated `build-and-verification.md`
- Sprint 833: accept `-P` for GCC-style configure probes without changing plain `-E`.

## 2026-12-19 — Updated `isa-backends.md`
- Sprint 835: use native word stride for register-returned aggregate member access.

## 2026-12-19 — Updated `frontend-and-types.md`
- Sprint 836: accept base qualifiers written after a tagged member type.

## 2026-12-19 — Updated `frontend-and-types.md`
- Sprint 837: preserve atomic typedef bases in local declarations and atomic array element types in members.

## 2026-12-19 — Updated `frontend-and-types.md`
- Sprint 838: accept `_Alignas` interleaved with file-scope storage and type qualifiers.

## 2026-12-19 — Updated `frontend-and-types.md`
- Sprint 839: finish tracked brace-address groups after the scaled constant offset.

## 2026-12-20 — Updated `frontend-and-types.md`
- Sprint 841: carry an eligible terminal macro name across a replacement-rescan boundary.

## 2026-12-20 — Updated `inline-assembly-roadmap.md`
- Sprint 842: delimit symbolic inline-asm slots through slot 15.

## 2026-12-20 — Updated `own-linker.md`
- Sprint 843: add bounded x86-64 ELF64 relocatable partial linking.

## 2026-12-20 — Updated `frontend-and-types.md`
- Sprint 844: honor phase-2 splices in line comments during replacement rescans and argument scans.

## 2026-12-20 — Updated `frontend-and-types.md`
- Sprint 845: preserve each star qualifier in a single parenthesized record-member function-pointer group.

## 2026-12-20 — Updated `frontend-and-types.md`
- Sprint 846: preserve signed integer constant-expression semantics when initializing static floating objects.

## 2026-12-20 — Updated `own-linker.md`
- Sprint 847: publish each extracted ELF archive member to the symbol table before testing the next member.

## 2026-12-20 — Updated `frontend-and-types.md`
- Sprint 848: retain and size the final flexible-array initializer before trailing commas.

## 2026-12-20 — Updated `frontend-and-types.md`
- Sprint 849: omit untargetable dead if arms without leaving references from disabled dispatch.

## 2026-12-20 — Updated `ir-and-regalloc.md`
- Sprint 851: packed x86 SSE2 compare, low-byte interleave, signed minimum and unsigned saturating pack.

## 2026-12-20 — Updated `own-linker.md`
- Sprint 850: preserve .bss in the writable load segment after strip

## 2026-12-20 — Updated `own-linker.md`
- Sprint 852: report own-linker tests skipped for missing tools and make strict coverage enforceable.

## 2026-12-20 — Updated `build-and-verification.md`
- Sprint 855: document musl archive suffix handling and linker gate runtime prerequisites.

## 2026-12-20 — Updated `own-linker.md`
- Sprint 855: document the zero_rt prerequisite for stack-protector linker cases.
## 2026-12-20 — Updated `frontend-and-types.md`
- Sprint 854: static-local pointer chain liveness, mirror, and scalar initializer forms

## 2026-12-20 — Updated `frontend-and-types.md`
- Sprint 856: share ILP32 wide-bitfield pair and packed-byte RMW between compound assignment and pre/post increment/decrement.

## 2026-12-20 — Updated `isa-backends.md`
- Sprint 859: use typed scalar-to-complex return objects and separate AArch64/RV64 float return registers; keep argument ABI unchanged.

## 2026-12-20 — Updated `frontend-and-types.md`
- Sprint 861: perform wide-bitfield compound division and remainder in the common integer domain, including packed byte-window access.

## 2026-12-20 — Updated `abi-sysv-x86_64.md`
- Sprint 865: prototype the static x86-64 SysV W^X nested callback entry pool

## 2026-12-20 — Updated `isa-backends.md`
- Sprint 876: preserve the fixed float ABI of direct AArch64 compiler builtins

## 2026-12-20 — Updated `abi-sysv-x86_64.md`
- Sprint 868: record the SysV extended-precision argument and return ABI.

## 2026-12-20 — Updated `scalar-float-x86.md`
- Sprint 868: document x87 storage and single-rounding narrowing.

## 2026-12-20 — Updated `c-torture-gate.md`
- Sprint 882: stage the companion runtime before nightly c-torture

## 2026-12-20 — Updated `isa-backends.md`
- Sprint 877: record sign-preserving RISC-V scalar binary32 widening.

## 2026-12-20 — Updated `build-and-verification.md`
- Sprint 880: document strict x86-64 QEMU F16C support and the tested emulator versions.

## 2026-12-20 — Updated `scalar-float-x86.md`
- Sprint 883: classify ext80 values at plain isnan and isinf aliases

## 2026-12-20 — Updated `frontend-and-types.md`
- Sprint 878: keep the declared binary128 initializer target distinct from overlapping union words.

## 2026-12-20 — Updated `isa-backends.md`
- Sprint 879: use the scalar address-form div/mod helper for each ILP32 128-bit vector lane.

## 2026-12-20 — Updated `isa-backends.md`
- Sprint 884: retain full precision in x86-64 checked-overflow builtins involving 128-bit integers.

## 2026-12-20 — Updated `isa-backends.md`
- Sprint 885: match the fixed-signature AArch64 two-float record calling convention.

## 2026-12-20 — Updated `isa-backends.md`
- Sprint 886: match the fixed-signature RV64 LP64D two-float record calling convention.

## 2026-12-20 — Updated `isa-backends.md`
- Sprint 898: preserve the local context object named by emitted trampoline assembly.

## 2026-12-20 — Updated `isa-backends.md`
- Sprint 887: return fixed AArch32 16-byte vectors in two VFP lanes.

## 2026-12-20 — Updated `isa-backends.md`
- Sprint 888: match fixed AArch64 eight-byte GNU vector ABI and preserve the text narrowing scratch.

## 2026-12-20 — Updated `frontend-and-types.md`
- Sprint 893: UTF-16 literal code-unit width and initializer storage

## 2026-12-20 — Updated `build-and-verification.md`
- Sprint 915: emit representable signed 128-bit nightly fuzz checkpoints

## 2026-12-20 — Updated `isa-backends.md`
- Sprint 894: provider-independent signed-zero fold for explicit double fmin builtin

## 2026-12-20 — Updated `ir-and-regalloc.md`
- Sprint 895: preserve call-live register pairs when stealing under pressure.

## 2026-12-20 — Updated `frontend-and-types.md`
- Sprint 896: evaluate size-determining explicit VLA bounds in `sizeof(type-name)`.

## 2026-12-20 — Updated `frontend-and-types.md`
- Sprint 897: write the full address-form ILP32 four-word initializer for wide aggregate leaves.

## 2026-12-20 — Updated `own-linker.md`
- Sprint 900: machine-grounded Win64 SEH with true RBP chains and probed body allocation

## 2026-12-20 — Updated `isa-backends.md`
- Sprint 908: reject unsupported wide generic atomics and report them not lock-free

## 2026-12-20 — Updated `frontend-and-types.md`
- Sprint 916: allocate the builtin va_list record from the target pointer width

## 2026-12-20 — Updated `frontend-and-types.md`
- Sprint 901: preserve scalar-base function-pointer typedef prototypes for fixed RV32 indirect call placement

## 2026-12-20 — Updated `isa-backends.md`
- Sprint 902: advance each named RV32 long long trampoline entry word

## 2026-12-20 — Updated `isa-backends.md`
- Sprint 903: preserve AArch32 scalar capturing callback stack tails with the existing word planner

## 2026-12-20 — Updated `zero-rt.md`
- Sprint 910: bound freestanding heap request, alignment and arena arithmetic

## 2026-12-20 — Updated `zero-rt.md`
- Sprint 911: ship existing x86-64 binary128 and decimal helpers in the slim bundle

## 2026-12-20 — Updated `isa-backends.md`
- Sprint 924: save incoming RISC-V s0 before installing the large-frame text prologue base

## 2026-12-20 — Updated `isa-backends.md` and `zero-rt.md`
- Sprint 909: shared zero_rt locked whole-object 32/64-byte atomics and raw AArch64 fence parity

## 2026-12-21 — Updated `isa-backends.md`
- Sprint 923 shares only fixed AArch32 64-bit integer pair placement between parameter save and the trampoline word planner; outgoing calls remain an independent control.

## 2026-12-20 — Updated `zero-rt.md`
- Sprint 912: ship libc-backed stack/global ASan in the native x86-64 musl bundle

## 2026-12-21 — Updated `zero-rt.md`
- Sprint 925 routes native package-neon CI staging through sysroot-x86_64 so its ASan support object is built first.

## 2026-12-21 — Updated `isa-backends.md`
- Sprint 926 gives ARM-mode GNU-text definitions the ELF function type needed for Thumb callers to interwork.

## 2026-12-20 — Updated `zero-rt.md`
- Sprint 913: enable live musl heap redzones and whole-access shadow checks in native bundled ASan

## 2026-12-21 — Updated `zero-rt.md`
- Sprint 914 detects instrumented use-after-free while tracked native bundled heap blocks remain quarantined.

## 2026-12-21 — Updated `isa-backends.md`
- Sprint 922 preserves live operands and result aliases in the ARM-mode word compare-exchange sequence in both twins.

## 2026-12-21 — Updated `own-linker.md`
- Sprint 920: ARM synthesized GOT reserved before VMA/LMA allocation with zero-extended .data content; fixes Cortex-M no-.data linker SIGSEGV and _sbss below _edata. See Own Linker.

## 2026-12-21 — Updated `optimization-passes.md`
- Sprint 927 keeps LICM store promotion from crossing atomic RMW operations and fences.
## 2026-12-21 — Updated `own-linker.md`
- Sprint 928: external SHN_COMMON symbols link and allocate before VMA/LMA layout; fixes undefined-symbol failure for gcc -fcommon objects and _sbss below _edata overlap. See Own Linker.

## 2026-12-21 — Updated `frontend-and-types.md`
- Sprint 931: complex part-extractor compound assignment and ++/-- lowering
## 2026-12-21 — Updated `frontend-and-types.md`
- Sprint 932: union designated-initializer member switch reinitializes the union (C11 6.7.9p19) in both brace-init walkers

## 2026-12-21 — Updated `global-data-relocs.md`
- Sprint 929: keep grouped static aggregate array decay symbolic and retain cast-dependent relocation addends.

## 2026-12-21 — Updated `own-linker.md`
- Sprint 930 stages the installed-package NEON fixtures from the gate inventory, including native numeric helpers, wide atomics, and bundled ASan.
## 2026-12-21 — Updated `frontend-and-types.md`
- Sprint 933: precision-aware bit-field result reduction (plain-operand precision, unary -/~, __int128 fields)
## 2026-12-21 — Updated `own-linker.md`
- Sprint 934: .bss memsz includes alignment gaps; content gaps zero-filled

## 2026-12-21 — Updated `build-and-verification.md`
- Sprint 919: Release the compiler-owned wide-literal interner at teardown, with native and LeakSanitizer regression coverage.

## 2026-12-21 — Updated `build-and-verification.md`
- Sprint 919: Make both FP16 fixtures, the signed-zero builtin regression, and the C11 thread fixture portable under host ASan without changing sanitizer flags or exclusions.

## 2026-12-21 — Updated `build-and-verification.md`
- Sprint 921: Run the unchanged ext80 nested-callback fixture in the ASan-instrumented ZeroCC JIT, not in a host GCC stack trampoline.

## 2026-12-21 — Updated `own-linker.md`
- Sprint 935: unknown script memory region is a link error, not silent VMA 0

## 2026-12-21 — Updated `own-linker.md`
- Sprint 936: explicit script section VMA parsed/honored, region cursor advances

## 2026-12-21 — Updated `own-linker.md`
- Sprint 937: NOLOAD canonical section extent accounted as memsz

## 2026-12-21 — Updated `own-linker.md`
- Sprint 938: layout-freeze invariant, size/memsz derived once before VMA

## 2026-12-21 — Updated `isa-backends.md`
- Sprint 939 extends word compare-exchange saved-register staging to Thumb GNU text and adds a Thumb CI check.

## 2026-12-21 — Updated `own-linker.md`
- Sprint 940: derive the static PIE relocation reservation from the final ELF layout and check frozen output extents before emission.

## 2026-12-21 — Updated `joint_hardening_plan.md`
- Sprint 941: plan synced to `832a14af`; own-linker layout added as Joint 8, closed with contract (layout-freeze guard, 938).

## 2026-12-21 — Updated `own-linker.md`
- Sprint 943: README current-state audit (linker layout-freeze/commons/script diagnostics, .zir/Python builder, bundled ASan scope, nested-context opt-in limits, smoke/LTO/PGO/target-ASan gates, refreshed result snapshots); docs only.

## 2026-12-21 — Updated `README.md` prerequisites
- Sprint 945: GCC 14.4+ host ASan/UBSan prerequisite row added to the README prerequisites table (`make asan`, `HOST_GCC` override); docs only.

## 2026-12-21 — Updated `frontend-and-types.md`
- Sprint 905: Preserve widths 1 through 64 in the automatic bit-field initializer stamp.

## 2026-12-21 — Updated `frontend-and-types.md`
- Sprint 906: Widen low-word __int128 bit-field reads after scalar extraction.

## 2026-12-21 — Updated `joint_hardening_plan.md`
- Sprint 947: reconcile the 905 landing, 907 closure and separate 906 work with the existing ABI-first handoff; no priority or queue change.

## 2026-12-21 — Updated `index.md`
- Sprint 949: OKF bundle refresh — index summaries/opcode counts (545), C23, DWARF 4/5, sanitizer shipped, c-torture PASS 3,813, host-runtime Windows/macOS structural-only, own-linker 940 item, timestamps bumped. Docs only.

## 2026-12-21 — Updated `own-linker.md`
- Sprint 948: OVERLAY linker-script diagnostic, parser hang fixed

## 2026-12-21 — Updated `host-runtime-and-portability.md`
- Sprint 951 adds the generated virtual and bundled header coverage CI gate.

## 2026-12-21 — Updated `c-torture-gate.md`
- Sprint 953: compress c-torture gate page, preserving baseline/mechanics/ratchet/skips; burn-down chronology collapsed to milestone table. Docs only.
## 2026-12-21 — Updated `own-linker.md`
- Sprint 950: unsupported linker-script constructs diagnosed
