# ZeroCC Architecture Map

This is the short map. The [OKF bundle](./okf/index.md) holds the details. Update this page when the pipeline, source layout or gate map changes; use the generated [in-flight index](../IN-FLIGHT.md) (per-sprint claims in `in-flight/`) for what is in progress.

## 1. Pipeline

```text
C source -> lexer/preprocessor -> parser -> semantic checks -> AST lowering -> IR
Python v0 -> generated builder -> ZIR text -> verifier/ABI synthesis -------> IR

Shared IR -> optimization -> register allocation and late lowering
    |-> JIT machine code (--run)
    |-> AOT machine code -> object writer (-c) -> linker (-o)
    `-> target assembly text (-S)
```

C lowering and ZIR loading are separate inputs to the shared backend. The [ZIR format](./ir_text_format.md) is versioned; the [generated Python builder](../python/zerocc_zir.py) uses the producer registry. `--emit-zir` canonicalizes ZIR input; it does not translate C to ZIR. Raw and assembly emitters are separate implementations of the same target operations (their shared-decision gap is Joint 13). ABI placement reads one canonical type view (`ir/lowering/abi_view.h`, Sprint 1299) adapting both `ZeroCCType` and `TypeInfo`; boundaries consume shared placement queries instead of re-deriving them (Joint 11; per-target adoption state is in the [joint-hardening plan](./joint_hardening_plan.md), not restated here). Whether a record rvalue is address-form or a packed word is decided in one place, `ir/lowering/record_repr.h` (`zc_record_expr_is_addr()`, Joint 12); producers and consumers ask it instead of restating thresholds. The driver resolves each invocation through one mode table (`driver/driver_mode_table.h`, Joint 5): unknown `-f`/`-m` flags warn and `-m32` is an error naming `--target`, rather than being silently ignored. Address materialization for PIC is classified once (`ZcAddrMatClass`, Joint 10) and consumed by the optimizer and both emitters: defined symbols bind locally, undefined symbols go through the GOT, calls through the PLT, with Initial-Exec and Global-Dynamic TLS, a hidden-by-default PIC `zero_rt` shared library, and own-linker `ET_DYN` output. Object writing and linking are different stages; the AOT driver chooses the own or system linker as appropriate. See [own linker](./okf/own-linker.md) and [runtime paths](./okf/zero-rt.md).

## 2. Directory map (src/zero_cc)

| Directory | Role |
| --- | --- |
| `lexer/`, `core/` | Tokens, preprocessing, pragma and compiler state. |
| `parser/`, `semantic/`, `types/` | AST, declarations and initializers, scopes and type checking. |
| `ir/` | `Instr`, verifier, ZIR loader and ABI synthesis; `lowering/` handles the C AST and machine-code dispatch; `asm_emitter.c` drives text emission. |
| `opt/`, `simd/` | Pass catalog and CFG, scalar passes, loop vectorizer/SLP and SIMD lowering. |
| `isa/` | `x86/`, `aarch64/`, `aarch32/`, `riscv/`; backend registry, target traits, core and optional ISA vtables, raw and text implementations. |
| `jit/`, `linker/` | JIT and ELF object writing in `jit/`; own ELF linker and PE/Mach-O paths in `linker/`. |
| `dwarf/`, `driver/`, `common/` | Debug info, command-line parsing/link pipeline and shared data structures. |

Outside `src`: `zero_rt/` is the freestanding runtime, `python/` holds the generated ZIR builder, `test/` holds fixtures and baselines, and `tools/` holds gates and analyses.

### Neighborhoods and joints

The neighborhoods are the cohesive subsystems: frontend/types
(`parser/`, `semantic/`, `types/`), AST lowering and IR (`ir/`), the
optimizer (`opt/`, `simd/`), ISA backends (`isa/`), object writing and
linking (`jit/`, `linker/`), the freestanding runtime (`zero_rt/`), and
the driver (`driver/`). Target platforms are neighborhoods too, not
joints: Windows is the MinGW-w64 + UCRT target neighborhood
([windows.md](./windows.md), executable-first; native unwind execution
proven in CI for the Sprint 917 harness shapes, wider execution
unproven), and its internal seams — PE layout,
`ms_abi` classification, DLL import/export classification, Windows
headers, SEH/unwind — are rows in the joint-hardening plan
(Joints 4/8/10/11), not a Windows joint. AArch32 hosted `-mthumb` code generation works (Sprint 1407). The Joint 9 declaration/type
identity queue landed 2026-12-27/28 (Sprints 1066–1073, 1075); Joint 10
PIC classification is complete through own-linker `ET_DYN`, Joint 12's
record-representation slices have landed, and Joint 13 (emitter parity),
Joint 14 (optimizer contracts) and Joint 15 (one float model per target)
are recorded in the plan. The joints themselves are the
decisions re-derived across neighborhood boundaries; see the
[joint-hardening plan](./joint_hardening_plan.md).

## 3. Optimizer pass order

[`g_opt_passes`](../src/zero_cc/opt/opt_pass.c) is the source of truth. `opt_pipeline_build` filters the catalog by level and target. Every dependency must name a catalog pass, even when its declaring pass is filtered out; ordering and run-once constraints are checked only where both passes are selected. The selected array retains catalog order; it is not sorted by priority number. The runner repeats only when instruction counts changed, up to ten rounds, and invalidates cached CFG data after each pass. `run_once` passes execute in the first round only.

- `-O1` has early `promote_locals`, followed by the regular cleanup and promotion passes. `extend_elide` is available from `-O1` upward.
- `-O2` and `-O3` use the late promotion path. `loop_collapse` runs from `-O2`; auto-vectorization and SLP run before `promote_locals_late` so they see the original slot-backed counters. The two vectorizers and late promotion are first-round-only.
- `-O3` adds passes such as loop peeling/fusion and unrolling. Fusion precedes collapse when both are selected, and unrolling follows the vectorizers and late promotion.

Exact-pattern lowering is not a new pass. The landed scalar and matrix kernels use narrow recognizers with ordinary fallback. The x86-64 reused scalar struct address pass runs after the catalog and before register allocation; late branch shaping happens after register allocation. See the [pass details](./okf/optimization-passes.md) and [benchmark records](./okf/perf-measurements.md#recent-generated-code-benchmarks) rather than treating one fast path as the general optimizer.

## 4. IR invariants that have caused bugs

- `Instr` is a flat non-SSA stream. Temps are reused, so a dataflow analysis needs the definition at the position where a temp is used. ZIR requires definite assignment on every path.
- Producer text names typed values and symbols, not physical registers or stack offsets. The loader synthesizes frame, parameter, call and return layout for the target ABI. Stable opcode names and declared operand shapes are the compatibility surface, not ordinal numbers.
- `ir_emit_je(cond)` jumps when `cond` is zero. Pinned return temps such as `VREG_0` and `VREG_2` must be written last at the return boundary.
- Preserve width and signedness at arithmetic and call boundaries. For example, hosted ZIR canonicalizes `i8`/`i16`/`i32` signature values by sign extension; this is not a rule that every integer intermediate or every C conversion sign-extends.
- x86-64's scratch registers include `r10`/`r11`; a spilled operand may already be loaded into `r10`. Treat `OP_LONGJMP` conservatively in control-flow cleanup (ADCE skips such functions).
- Optional backend groups (`simd128`, `simd256`, `avx512`, `sve`, `rvv`, `int128`) are nullable. Guard both the group and the operation.
- Symbol binding and visibility are carried in IR (Joint 6), including the visibility attribute, `#pragma GCC visibility` and `-fvisibility`; emitters read them from IR instead of re-deriving them from declarations. The packed per-temp type tag is the named `ZcTypeRef` boundary type, and the temp-tag table grows past the old 65535 cap.
- Each opcode row declares which packed `Instr` payload fields it may carry (`ZcOpSig` payload mask: call, alias, width, cond, imm64); the verifier rejects a set payload field on an opcode that does not declare it, so payload `0` forbids every packed field. `tools/verify/ir_contract_check.py` ratchets these contracts; counts only move down.

See [IR and register allocation](./okf/ir-and-regalloc.md) and the [ZIR frame contract](./ir_text_format.md#4-function-model-and-frame-synthesis).

## 5. Vectorizer (`simd/vectorize/opt_vectorize.c`, `simd/slp/opt_slp.c`)

Eligibility is target- and shape-specific. The compiler has fixed-width paths (x86 SIMD, NEON and RVV shapes) and scalable SVE/RVV paths; SVE is not merely a fixed 128-bit fallback. Use the [vectorizer notes](./okf/optimization-passes.md) and `ZC_VEC_DEBUG=1` for particular loops instead of a flat supported/unsupported list.

Sprint 680 shipped unit-stride scalable integer mixed-width loads/stores: 8/16-bit inputs widen into 32-bit lanes and results narrow on store, in both raw and text paths. Runtime scalar splats — integer and float, including mixed widths — and rotated runtime-bound loops are admitted, as are runtime-bound reductions and dot products on the scalable paths. Scalable FP mixes beyond the landed shapes, and mixed div/mod, remain outside. The 693 RISC-V FP mix landed behind the Zvfhmin opt-in. Closed four-column x86 SSE2 (681) and alignment-safe NEON (682) matmul are dedicated lowering paths, not blanket vectorizer support.

## 6. Backends

The [backend registry](../src/zero_cc/isa/backend_registry.c) binds a target to `ZeroCCISABackend`, with a core vtable and optional groups. Target capability, calling convention, object format, and availability of a particular raw/text operation are distinct. Check both emitters when changing a shared IR operation. Placement classification is converging on one query per target over the canonical type view (Joint 11); a wired backend group does not mean its boundaries consume the shared classifier yet. The generated wiring inventory is separate from the evidence-scoped support manifest (`tools/verify/backend_support.json`). A wired group is not feature support.

## 7. Numeric model

The common scalar float path represents `float` computations in double-width temps and rounds at float-typed boundaries. Wider and narrower formats have separate lowering, helper and ABI paths; the generic float rule is not proof of `long double`, binary16 or decimal ABI support. Each target has one float model, hard or soft (Joint 15): RV32 soft float compiles inside functions, across calls, and links against a soft musl named by `ZC_RV32_MUSL`; live slice status is in the plan and claim files, not restated here. `__builtin_complex` lowers for `float`, `double` and `long double`. See [front end and types](./okf/frontend-and-types.md) and [runtime helpers](./okf/zero-rt.md).

## 8. Gate map

Use the [change-to-gate table](../AGENTS.md#6-change-class-to-gate) and [verification guide](./okf/build-and-verification.md). `make test-simd` exists: it runs the float and integer vectorizer corpora plus the AVX-512, NEON, SVE and RVV gates when their prerequisites are available. `make test-zir-parity` covers canonical round trips and execution parity; `make test-zir-python` checks the generated builder; `make test-opcode-table` checks stable opcode names, the hosted registry and the generated README IR counts. Use the appropriate raw/text differential and actual target execution for emitter changes. Do not count a skipped target as a pass. The per-push/PR AVX-512 codegen gate is required; the separate Intel SDE execution check runs nightly or by manual dispatch.

The ILP32 CI job keeps the self-contained RISC-V binary128 ABI case in the strict raw QEMU corpus. A separate [configured-musl check](./okf/build-and-verification.md#cross-isa-raw-emitter-gate-make-test-isa-qemu) tests the `strtold` declaration and the real provider on both RISC-V widths. The same configured roots are reused for the [musl `setkey` interoperability check](../test/abi_interop/musl_setkey_provider/run.sh); the raw gate checks the declaration without needing the provider.

The ILP32 job also runs [native `va_list` split-TU interop](../test/abi_interop/ilp32_native_cursor/run.sh) with both emitter routes, GCC on both sides of the boundary, and a real musl `vasprintf` call.

The [opt-in shared ticket pilot](./okf/build-and-verification.md#shared-pass-tickets-opt-in) reuses eight audited structural opcode-table sub-gates across trees when their inputs match. It does not skip compiler execution gates or change landing policy.

The [landing lease](./okf/build-and-verification.md#opt-in-landing-queue) couples the lease CAS and the actual main fast-forward in one Git transaction. Since the 2026-12-22 cutover it is the landing path for all lanes: the FIFO serializes only the final rebase, regate, and push window, and there is no direct-push fallback.

Gate selection fails closed without tested-base evidence after a rebase (Sprint 1403); the gate cache key binds build flags and compiler bytes (1404); `check_claims.py` also lints plan prose for restated claim status/expiry (1390). On an inert rebase, `make check-land` can carry the tested compiler gates only with the prior green base, head and compiler SHA-256. The selector checks both Git deltas against its audited bookkeeping inventory. Disjoint product changes still run the reduced regate; overlap or shared inputs require the full regate.

The installed-package `package-neon` gate tests both shipped musl artifacts in an offline consumer. Its Python runner also stages the required fixtures; do not maintain a second fixture list in the container wrapper. See [offline installed-package CI](./okf/own-linker.md#offline-installed-package-ci-consumer).

`make test-abi-matrix` runs the Joint 11 type-by-boundary matrix against its known-wrong ratchet (Sprint 1298). `make test-header-coverage` checks native bundled declarations and default virtual declarations in GNU11/GNU23. The default unresolved ledger is a ratchet, not an exclusion list. See [the Joint 4 inventory](./joint-4-header-inventory.md) for the strict check.

`make test-pic` is the Joint 10 PIC differential gate; `tools/verify/driver_mode_matrix.py` runs the Joint 5 mode-by-feature matrix and fails on a new silent cell; `tools/verify/joint12_repr_diff.py` diffs the Joint 12 record-representation corpus against GCC; `make test-opt-contracts` is the Joint 14 optimizer memory/trap, alias and strict-FP differential gate; `make test-soft-float` and `make test-soft-float-helpers` cover the Joint 15 soft-float paths. Darwin native evidence is the `darwin-native` CI job (Sprint 1608): Linux-built `test/abi_interop/darwin_native/` Mach-O fixtures executed on `macos-15-intel`; `make test-macho` stays the structural/foreign-loader battery.

## 9. Debugging

- `-dump-ir` and `--profile-opts` expose IR and pass timing. Confirm a disputed lowering or emission with assembly and executable tests, not the dump alone.
- `ZC_OPT_SKIP=name[,name...]` bisects selected catalog passes; it does not skip all non-catalog lowering. `ZC_VEC_DEBUG=1` prints refusal reasons for loops that stay scalar.
- `-fverify-ir` exists. The default is internal mode; set `ZC_VERIFY_IR_MODE=aot` for the stricter AOT instruction checks or `hosted` for the hosted subset, not as interchangeable proof. Use the [verifier gates](../Makefile) to get the matching corpus.
- Recheck affected optimization levels, JIT and AOT paths and independent GCC comparison as appropriate. [`pytrace.py`](../tools/analysis/pytrace.py) is available for crash triage.

## 10. Patch workflow

See [AGENTS.md](../AGENTS.md#7-patch-conventions-and-run-limits).
