---
type: Concept
title: Hermetic Toolchain and Release Roadmap
description: Stream 7 status, release tiers, and default-readiness criteria.
resource: roadmap/hermetic-toolchain
tags: [toolchain, release, scorecard, sysroot, bootstrap]
timestamp: 2026-12-21T18:40:41Z
status: active
---

# Hermetic Toolchain and Release Roadmap (Stream 7)

Goal: users can build and run supported static programs without system GCC or binutils; contributors can fetch pinned reference tools without root. This page preserves the numbered tasks and decision criteria. The [development plan](../development_plan.md) and [live claims](../../IN-FLIGHT.md) say what is actually being worked on.

## Task map

| Task | Present state and open edge |
| --- | --- |
| **7.1, no host libgcc during self-host** | `zero_rt` covers the required helpers. The own-linker fixed-point gate is `make test-self-host-ownlink`; see [own linker](./own-linker.md) and [zero_rt](./zero-rt.md). |
| **7.2, ELF32 relocation audit** | AArch32 and RV32 own-linker static relocations are covered by the landed audit. Broader TLS and dynamic coverage are separate. |
| **7.3, bundled sysroot** | x86-64 native package and separate version-matched AArch64 sysroot verified. Wider target distribution is not implied. Both bundled artifacts have math-only empty-PATH coverage (652); musl math is in `libc.a`, with empty compatibility `libm.a`. AArch64 `long double` is IEEE double (8 bytes), matching musl's `long double` model; external `long double` libm calls work correctly at the ABI boundary. |
| **7.4, driver fallback** | Installed sysroot and own linker can be selected when the system toolchain is absent. Leave GCC/ld available for requests the own linker cannot satisfy; do not promote ZeroCC above a present GCC on incomplete evidence. |
| **7.5, no-toolchain gate** | [`no_toolchain_gate.py`](../../tools/verify/no_toolchain_gate.py) covers five target names, with sysroot/QEMU prerequisites and 64-bit-only cases. Track complete 32-bit packaged proof separately; a recognized target or a skip is not proof. |
| **7.6, reproducible release packages** | [Release workflow](../../.github/workflows/release.yml), checksums and rootless installer exist. x86-64 release smoke and the AArch64 companion sysroot are separate paths. |
| **7.7, contributor tooling** | `make doctor`, [pinned dependency fetch](../../tools/toolchain/fetch_deps.py) and devcontainer exist. Missing optional references are skips locally; use strict CI settings when making gate claims. |
| **7.8, ELF dynamic output** | Deferred until picked: `.so` output, ELF loader tables and dynamic relocation/symbol versioning. Existing ELF runtime loading and PE/Mach-O output are different capabilities. |
| **7.9, default-readiness scorecard** | Tool is available; the default flip is not approved by a partial score. See criteria below. |
| **7.10, opt-in release tiers** | Alpha and Beta have separate gates below; support policy and full project-test evidence are not implied by a tarball. |
| **7.11, hermetic driver edges** | Response files and toolchain queries are present. Track missing flag compatibility, TLS relocations and clean no-toolchain diagnostics from concrete build repros. The `-S` path deliberately needs an assembler to turn text into objects; the raw path does not. |
| **7.12, pinned bootstrap** | [`bootstrap.sh`](../../tools/toolchain/bootstrap.sh) and its [seed manifest](../../tools/toolchain/bootstrap_seed.json) exist. A new seed needs hash verification plus self-host fixed-point proof. |

Bundled headers prefer configured physical headers over freestanding shims
for explicitly covered hosted headers: `fcntl.h` (772, musl prototype +
`F_GETFL/F_SETFL` compile+run empty-PATH via own linker) and `sys/time.h`
(773, musl `sys/select.h` supplies `fd_set`/`FD_*`/`select`). Virtual headers
remain outside bundled mode.

### Preprocessed assembly inputs (Sprints 812 and 824)

x86-64 ELF `-c file.S`: preprocess with `__ASSEMBLER__`, include/define and
dependency rules; in-process assembler (824, replacing 812's GNU-as launch),
no external assembler, no fallback; `-E` only preprocesses. Supported subset
is pinned LuaJIT `lj_vm.S`: direct `call/jmp` incl. `@PLT`, `movl` imm→legacy
reg, `nop/ret`, basic ELF section/symbol directives, integer lists, simple
additive expressions, alignment, strings, numeric LEB128 → x86-64 ET_REL
(text/symbols/relocations/unwind). Unknown syntax errors, never skipped;
oracle is byte-for-byte vs pinned LuaJIT object, empty `PATH`. Not general
GNU assembly, inline-asm, other formats/targets.

## Release readiness tiers (task 7.10)

**Alpha is opt-in and x86-64-first.** Before calling an Alpha release ready:

1. **A1:** Install the shipped artifact with no `gcc`, `ld` or `as`, then compile and run hello-world and stdio/malloc/math smoke programs.
2. **A2:** Produce reproducible, checksummed release artifacts and verify rootless installation.
3. **A3:** Keep the support matrix explicit about which platforms have native, cross-execution, or structural evidence.
4. **A4:** Three to five additional smoke projects, upstream tests at `-O0`/`-O2` (compile-only cJSON/zlib/SQLite does not establish this). **Smoke landings since exceed the count** — pinned x86-64 gates incl. QuickJS-NG (696, O0/O2, no test262), bzip2 (711), libffi/ncurses/readline/libuuid/expat/Lua/suckless/nginx (761–781), libmpdec/libxml2/libuv (794–796), lz4/jansson/c-ares/libpng/mbedTLS (820–826), mostly O0/O2/O3 — **but pinned smoke gates are not automatically full upstream test suites**, so A4 is met only where a gate actually runs upstream tests; that audit, not project count, is the open edge. Original menu zstd/jq have no pinned smoke landing recorded here.
5. **A5:** State linker, ABI, musl-header and other current limitations in the README and release notes.
6. **A6:** The README records [pre-1.0 support and stability](../../README.md#pre-10-support-and-stability) and [bug report requirements](../../README.md#reporting-a-compiler-bug), including exact commands, version/target and a GCC comparison (Sprint 704). This meets the documentation criterion, not the Alpha release decision.

**Beta** additionally needs non-x86 c-torture evidence for AArch64 and RV64, the full project-test set (at least eight), audited diagnostics and debug gaps, and extended GCC ABI interop. **Default** means replacing installed GCC: all required x86-64 scorecard rows and AArch64/RV64 R1/R2 coverage must be green. This is not the same decision as an opt-in release. Dynamic ELF output, exhaustive non-x86 C conformance, and runtime ratio cutoffs are not Alpha blockers by themselves.

## Default-readiness scorecard (task 7.9)

| Row | Required evidence |
| --- | --- |
| R1 | x86-64 GCC c-torture: no `REJECT` or `MISCOMPILE`; no pass-count regression. |
| R2 | Non-x86 c-torture execution under QEMU with the same bucket rules; the five-ISA raw-emitter differential is a different corpus. |
| R3 | At least eight projects pass their own tests with ZeroCC at `-O0` and `-O2`. |
| R4 | Generated-code runtime against GCC `-O2` within a maintainer-agreed bound. Earlier proposal: geometric mean up to 1.5× and no single case beyond 3×. Current CI text ceilings do not gate time. |
| R5 | Compiler ASan/UBSan plus fuzz/project coverage with no crashes or hangs. |
| R6 | GCC-aligned diagnostic categories and audited core warning coverage. |
| R7 | Verified DWARF for functions, locals, lines and types, including own-linker/sysroot use. |
| R8 | Correct static and dynamic/shared output via the intended driver paths. |
| R9 | Cross-toolchain GCC ABI interop on all required targets (aggregates, varargs, extended integers, TLS, weak/common symbols). |
| R10 | Downloadable, hash-pinned reference tools sufficient to reproduce the agreed gates. |

Run [`make scorecard`](../../tools/verify/scorecard.py) for the summary, then verify against the actual gates. R1 now reads the stored c-torture `totals` histogram. `BASELINE OK` means the saved baseline has passes and no `REJECT` or `MISCOMPILE`; it deliberately is not counted as a current Green gate. The helper does not run c-torture, and some other rows still use fixed descriptions. Treat this as an evidence summary, not release approval. [Verification guide](./build-and-verification.md).
