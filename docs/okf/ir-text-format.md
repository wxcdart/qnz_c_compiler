---
type: Concept
title: Textual IR Format (zir) & Hosted Registry
description: M1 producer-facing textual IR spec, hosted 68-op registry, loader frame-synthesis contract, and reserved ownership metadata.
resource: middleend/ir-text-format
tags: [ir, textual-ir, hosted, m1, python-frontend]
timestamp: 2026-12-16T20:58:59Z
generated: develop-agent
verified: engineering-lead
status: active
---

# Textual IR Format (`zir`) & Hosted Registry

M1 (Python frontend lowers to IR text; loader + verifier are the trust
boundary) slices 1–5 landed Sprints 630–631, 634, 636, and 639: specification,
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
64-bit targets only; JIT/`-E`/LTO/PE/Mach-O/sanitizers reject `.zir`
with a diagnostic. Rodata blobs are `is_rodata` globals whose symbol
lands in `.rodata`. Fixtures `test/driver/fib.zir`/`mixed.zir` execute
under `make test-driver`. Normative spec: `docs/ir_text_format.md`.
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
  ownership drop points — syntax fixed now, M3 consumes noalias/drop.
- **Exactness beyond the sig table**: registry operands are all required
  (sig `OPT` slots record lowering shapes); `ADD_IMM`/`SUB_IMM` in-place
  same-temp rule; `CMP`+`COND_SET` adjacency; call/return class checks
  against declared signatures are loader duties (slice 3/7).

## Remaining M1 slices

Python bindings generated from the registry → hardening
(operand-class/call checks, version-compat fixture). See
`docs/ir_text_format.md` §11.
