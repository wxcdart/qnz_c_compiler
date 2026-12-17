# ZeroCC Architecture Map

A short map into the code. The OKF bundle (`docs/okf/index.md`) holds the
detail; this file is hand-kept and must be updated in the same patch as any
pass-order, directory or gate change. Items marked (planned) do not exist yet.

## 1. Pipeline

```
source -> lexer -> preprocessor -> parser (AST arena) -> semantic (types, scopes)
       -> AST lowering (IR, linear Instr stream) -> optimizer passes (-O1..-O3)
       -> register allocation / spill -> emit: JIT machine code (--run),
          AOT raw machine code (-c, -o), or text assembly (-S)
       -> own ELF/PE/Mach-O writer and linker
```

Machine-code emission and text-asm emission are two separate emitters per
ISA, selected by the output mode. They implement the same IR operations.

## 2. Directory map (src/zero_cc)

| Directory | Role |
| :--- | :--- |
| `lexer/`, `core/` | tokens, preprocessor, pragma state, compiler state |
| `parser/`, `semantic/`, `types/` | AST, declarations and initializers, type checking, type info |
| `ir/` | `ir.h` opcodes and `Instr`, AST lowering (`lowering/**/*.c`), machine-code driver (`lowering/mc/mc.c`), asm driver (`asm_emitter.c`) |
| `opt/` | one file per optimizer pass, plus `cfg.c`, `opt_pass.c` (driver) |
| `isa/` | per-ISA backends: `x86_64*.c`, `aarch64*.c`, `aarch32*.c`, `riscv64.c`, `riscv32.c`, `riscv_asm.c`, vtable in `isa_backend.h`, registry in `backend_registry.c`; `*_asm.c` are the text emitters |
| `jit/` | JIT driver, compile units, ELF object writer, PGO runtime |
| `linker/` | own linker, ELF/PE/COFF/Mach-O readers and writers |
| `dwarf/`, `driver/`, `common/` | debug info, CLI driver, arena and hash table helpers |

Outside src: `zero_rt/` (runtime library), `test/` (tests by category),
`tools/` (gates and analysis), `docs/okf/` (knowledge bundle).

## 3. Optimizer pass order

The closed matrix-multiply producer uses ordinary pointer and branch IR for the proven nest. The x86 two-column path uses SSE2 packed multiply/add with a live exception-mask check, unaligned accesses, and a shared scalar dot for odd tails or an unmasked exception environment.

The last branch-shape pass runs after register allocation. `late_branch_tests.h` preserves the ordinary compare/branch fusion and lets x86 branch directly on an already loaded byte when the intermediate boolean has no other use.

An instruction-selection fast path in `src/zero_cc/ir/lowering/x86_fib_loop.h` matches the exact signed Fibonacci body and emits an accumulator/backedge before the existing passes. It does not add a pass or change their order. The same lowering stage matches two closed scalar reductions in `x86_scalar_reduce.h`; the signed sum uses an internal x86 register select shared by the raw/JIT and text emitters. The scalar `x86_mul33.h` helper expands a typed 64-bit constant product into shift/add before the same passes. A closed unsigned hash recurrence lowers in `x86_hash_mix.h`, using explicit scalar IR and an internal x86 rotate in both emitters.

`opt_run_passes` (`src/zero_cc/opt/opt_pass.c`) walks the table
`g_opt_passes` in order and repeats the whole walk until no pass changes the
instruction count, at most 10 iterations. A pass that depends on another
pass's output therefore sees it on the next iteration, not necessarily in
the same one (for example loop collapse can run after vectorization in a
later iteration, which is why it must only merge unit-step loops). The CFG
cache is invalidated after every pass.

| Order | Pass | Level |
| :--- | :--- | :--- |
| 10 | constant_fold | O1 |
| 15 | peephole | O1 |
| 20 | flag_dce | O1 |
| 30 | dce | O1 |
| 35 | copy_prop | O1 |
| 40 | mem2reg | O1 |
| 42 | dse | O1 |
| 43 | escape | O2 |
| 45 | cse | O2 |
| 48 | sccp | O2 |
| 50 | gvn | O2 |
| 52 | adce | O2 |
| 55 | licm | O2 |
| 56 | loop_unswitch | O3 |
| 57 | loop_idiom | O2 |
| 58 | branchless | O3 |
| 59 | loop_delete | O3 |
| 60 | strength_reduction | O3 |
| 65 | branch_simplify | O3 |
| 66 | loop_peel | O3 |
| 67 | loop_fusion, loop_collapse | O3 |
| 68 | auto_vectorize | O2 |
| 69 | slp_vectorize, promote_locals_late | O2 |
| 70 | loop_unroll | O3 |

(The table in `opt_pass.c` is the source of truth. A generated version of
this table with each pass's requires/preserves/refuses fields is planned,
stage B.)

After the table-driven passes, x86-64 `-O2`/`-O3` can reuse a proven
same-element scalar struct address (`opt_struct_addr.c`) before scalar FP
use isolation and register allocation. No memory operations move.

## 4. IR invariants that have caused bugs

- `ir_emit_je(cond)` jumps when `cond` is 0.
- Pinned return registers (`VREG_0`, `VREG_2`) must be written last.
- Integer values are kept sign-extended to 64 bits in temps.
- Temps are heavily reused, so an analysis must be position-aware: a temp
  number does not identify one value.
- The scalar FP model holds float and double as doubles; float-typed results
  are rounded to single precision where produced (section 7).
- x86-64 emitters use r10 and r11 as scratch; a spilled operand may already
  be in r10 (see `docs/coding_style.md` 4.5).
- A pass that deletes branches must treat `OP_LONGJMP` functions
  conservatively (ADCE skips them).
- Backend optional groups (`simd128`, `simd256`, `avx512`, `sve`, `rvv`,
  `int128`) are nullable pointers; guard with
  `BE(c)->group && BE(c)->group->field`.

## 5. Vectorizer (`simd/vectorize/opt_vectorize.c`, `simd/slp/opt_slp.c`)

Auto-vectorization handles, on x86-64: unit-stride loops with constant or
runtime trip count, loop-invariant constant operands at 128/256/512 bits,
integer sum reductions, some strided shapes, and gather loads (runtime trip
count included). NEON, SVE (fixed 128-bit fallback) and RVV have their own op
tables. Not vectorized: scatter and indexed stores in runtime-bound loops,
dot and float reductions, int8/int16 constants. Anything not recognized is
left scalar without a message (a reason-code facility is planned, stage B).

## 6. Backends

Each ISA fills a `ZeroCCISABackend` vtable (`isa/isa_backend.h`): a core
group plus optional groups. Every ISA has both machine-code emitters and
text-asm emitters. Capability differences are expressed by NULL groups.

## 7. Numeric model

Scalar float arithmetic is evaluated in the double-width model and rounded to
single precision for float-typed results and literals
(`lower_round_float_result`, `ir/lowering/internal.h`). Open sites are
listed in the refactor plan; centralizing them is stage B2.

## 8. Gate map

See `AGENTS.md` section 6 (change class to gate). SIMD-specific gates today:
`tools/verify/vec_corpus.py`, `vec_corpus_int.py`, `make test-avx512`,
`make test-neon-qemu`, `make test-sve-qemu`, `make test-rvv-qemu`; a single
`make test-simd` target is planned (stage B). Textual-IR M1 acceptance:
`make test-zir-parity` (canonical round-trip + C/ZIR execution parity).

## 9. Debugging

- `tools/analysis/pytrace.py` for crashes (no gdb).
- `zerocc -dump-ir` dumps the IR after the optimization passes (with `ZC_OPT_SKIP` listing every pass it is the lowering output); `--profile-opts` times passes.
- `ZC_VEC_DEBUG=1` prints one `vec-refuse: function:line reason` line per loop the vectorizer refuses (analysis, reduction and transform stages). Use it before reading src/zero_cc/simd/vectorize/opt_vectorize.c to find why a loop stayed scalar.
- Run the failing test at each `-O` level in JIT and AOT; compare with gcc.
- Pass bisect: `ZC_OPT_SKIP=name[,name...]` disables the named passes (names from `g_opt_passes`). `-fverify-ir` is planned, stage B.

## 10. Patch workflow

See `AGENTS.md` section 7.
