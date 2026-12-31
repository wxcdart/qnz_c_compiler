---
type: Concept
title: Textual IR Format (zir) & Hosted Registry
description: M1 producer-facing textual IR spec, hosted 68-op registry, loader frame-synthesis contract, and reserved ownership metadata.
resource: middleend/ir-text-format
tags: [ir, textual-ir, hosted, m1, python-frontend]
timestamp: 2026-12-31T14:15:36Z
generated: develop-agent
verified: engineering-lead
status: active
---

# Textual IR Format (`zir`) & Hosted Registry

M1 (Python frontend lowers to IR text; loader + verifier are the trust
boundary) slices 1–7 landed Sprints 630–631, 634, 636, 639–641: specification,
registry, canonical printer (`zc_zir_print_module` over the hosted
module model in `src/zero_cc/ir/zir_print.h`, golden corpus
`test/unit/zir_print_test.c` covering all 59 producer ops), and loader
(`zc_zir_load_text` in `src/zero_cc/ir/zir_load.c`, opcode shapes in
`zir_ops.h`): parses producer text into the hosted model with owned
storage, enforces exactness and call/return class checks, rejects
loader-internal opcodes/unknown metadata, and verifies each function
with `zc_ir_verify` HOSTED_V1 on a synthesized stream. Golden corpus
round-trips byte-identically; negative corpus + mutation fuzz in
`test/unit/zir_load_test.c`. Backend entry (`zc_zir_compile_module`,
`src/zero_cc/ir/zir_backend.c`): registers globals/rodata/externs/
functions, synthesizes parameter saves, call streams (int-stream
first, caller-stack positions in signature order, RISC-V64 named-FP
overflow into the integer stream), and return staging, then emits
through the shared backend tail extracted from C lowering
(`zero_cc_backend_emit_ir`). Driver: `zerocc file.zir -c|-S|-o exe`,
64-bit targets only; `-E`/LTO/PE/Mach-O/sanitizers reject `.zir`; Sprint 702: single-input host x86-64 `--run` executes `.zir` in the JIT (multi-input/LTO/cross-target JIT refused)
with a diagnostic. Rodata blobs are `is_rodata` globals whose symbol
lands in `.rodata`. Fixtures `test/driver/fib.zir`/`mixed.zir` execute
under `make test-driver`. Normative spec: `docs/ir_text_format.md`. Joint 6.1 symbol binding & visibility (Sprint 1505; unblocks Joint 10 Stage 1): `ZcZirDecl` carries `ZcZirBinding` (`DEFAULT`/`PRIVATE`/`WEAK`, preserving `is_private`) and `ZcZirVisibility` (`DEFAULT`/`HIDDEN`/`PROTECTED`); printer/loader/backend enforce valid qualifier combinations (`private` conflicts with `weak`, `extern`, and non-default visibility) and propagate `STB_WEAK`/`STV_HIDDEN`/`STV_PROTECTED` to both `elf_writer` (`-c`) and text asm (`-S`). Inventory: `docs/joint-6-10-ir-pic-inventory.md`.
Round-trip/parity acceptance (Sprint 639): `zerocc --emit-zir`
canonicalizes producer text through loader+printer (C input rejected);
`make test-zir-parity` (`tools/verify/zir_parity.py`) checks canonical
byte identity, all-59 producer-op coverage over the fib/mixed/int_ops/
fp_ops C-ZIR equivalent corpus, and C/ZIR/canonical execution parity at
-O0/-O2/-O3 on x86-64/AArch64/RISC-V64 (cross under qemu-user). The
gate found three backend translation bugs, fixed in-sprint: producer
integer stores are address-first while the internal STORE_* stream is
value-first (swap on translation); registry LOAD_32 zero-extends while
the internal signed-int load sign-extends on RISC-V (ZEXT32 after);
producer CVTTSD2SS is a binary32-rounded double-model value while the
internal form leaves an ABI float in the low 32 bits (round+widen,
like CVTSD2SS).
Machine-readable table: `tools/verify/hosted_ir_registry.tsv`, checked by
`tools/verify/hosted_ir_registry_check.py` against
`tools/verify/hosted_v1_ops.txt` and `ir_opcode_sig.h` in
`make test-opcode-table` and CI.

## Decisions

- **Loader synthesizes the frame model** (Walter, 2026-12-16): parameter
  saves/loads, frame slots, call-argument stream, and return convention
  are loader-emitted from declared signatures. Producer text never names
  a frame offset or parameter slot.
- **Exposure split**: 59 of the 68 HOSTED_V1 ops are producer ops;
  `PARAM_SAVE_INT/FP`, `PARAM_LOAD`, `MOV`, `MOV_MEM`, `LEA`, `FLOAD`,
  `FSTORE`, `CALL_ARG` are loader-internal and rejected in producer text.
  The checker enforces this split so it cannot drift silently.
- **Versioning**: `zir MAJOR.MINOR` header; loader rejects unknown major,
  minor is additive-only, unknown constructs/metadata rejected
  individually. Opcode names are the frozen append-only baseline names.
- **Module model**: scalar types only (`i8..i64`, `f32`, `f64`, `ptr`,
  `void`), globals/rodata/externs/functions, symbols by name, explicit
  return value, no addressable locals in v1 (values in temps, storage in
  globals/rodata, rich objects as runtime `ptr` handles).
- **Reserved metadata**: `!loc(file,line,col)` provenance,
  `!noalias(group)` (maps to internal `alias_group`), `!drop(%temp)`
  ownership drop points — Sprint 707 consumes noalias (param groups seed
  backend alias tagging, fill-only instruction groups, FP load/store
  tagging); drop remains reserved.
- **Exactness beyond the sig table**: registry operands are all required
  (sig `OPT` slots record lowering shapes); `ADD_IMM`/`SUB_IMM` in-place
  same-temp rule; `CMP`+`COND_SET` adjacency; call/return class checks
  against declared signatures are loader duties (slice 3/7).

Python bindings (Sprint 640): `python/zerocc_zir.py` is generated by
`tools/verify/gen_zir_python_bindings.py` from the registry — one
`Function` method per producer opcode (`and_`/`or_`/`not_`), none for
loader-internal ops, dest-override, exact FP immediates, `!loc`.
`make test-zir-python` gates freshness, coverage, and builder fib
execution parity. Never hand-edit the generated module.

M2 frontend retarget (Sprint 644): `pyc.py --emit-zir` lowers the
full v0 Python subset through the builder, borrow checker ahead of
lowering. `int`/`bool` are i64 (bool canonical 0/1), `float` is f64,
`str` is an opaque `ptr` handle to a heap `PyStr` box in the
frontend runtime (`py_zir_*` ABI; zir 1.0 is scalar-only), globals
are scalar zir globals (str handles in an i64 word), and a variable
ever passed InOut lives in a runtime slot the callee writes through.
Every handle is uniquely owned: fresh values are statement temps
dropped at statement end unless moved, `str(x)` and conditional
strings clone, and checker drop points (exit/return/reassign) emit
runtime drops. Gate: frontend `test_frontend.sh` 54/54 — CPython =
C path = zir path on every example, annotated outputs on both
paths, checker/refusal corpora rejected on both paths, ASan/UBSan
clean on both paths. Typed `list[int]` landed as Sprint 710 as
another opaque `ptr` handle (PyList box), same pattern as `str`.

## Hardening (Sprint 641) and stability

Loader rejects metadata misplacement/duplicates (`!noalias` only on
`ptr` parameters and load/store instructions — on `CALL` the internal
byte encodes call flags), invalid `!drop` (undefined/FP/duplicate),
`MOV_GLOBAL` on narrow globals, `private extern`, nonzero `ptr`
initializers, sub-size global alignment, and FP-literal overflow;
resource limits match backend capacities (256 params, 16,384
functions, 1M instructions/module, temp ids 2^20, 65,534 labels,
127-char identifiers). Backend canonicalizes narrow integers
(sign-extend) at parameter/call/RET boundaries, mirroring f32
rounding, and contains `alias_group` to memory ops. Verifier
HOSTED_V1 checks cond/width placement, call-stream encoding,
`CALL_ARG` sequence, and symbol immediates; class/signature/RET
checks stay in the loader (they need declared signatures). Gates:
18-parameter mixed stack-argument parity pair, backend mutation fuzz
(loader-accepted ⇒ compiles) in `make test-zir-parity`, and
`test/driver/compat_v1.zir` as the version-compat canary. Stability
criteria are normative in `docs/ir_text_format.md` §12: major-1
grammar/semantics/limits stable, additions minor-only, tightening
only for previously-undefined/miscompiled text. M1 and M2 are
complete; M3 ownership/noalias consumption landed as Sprint 707.
Sprint 727 refreshed the spec against the implementation: no
post-M1 slice (644/702/707/710) changed the `zir 1.0` grammar,
registry, or metadata syntax; the hosted registry is unchanged
since Sprint 630 (68 ops) while the internal enum grew 523→538
since Sprint 641, none of it producer surface. `!drop` remains
reserved/unconsumed: loader-validated and counted, not retained
by the printer, so `--emit-zir` canonicalization drops the lines.
