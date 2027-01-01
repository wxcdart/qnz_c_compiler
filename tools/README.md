# ZeroCC Verification & Tooling Suite

This directory contains the active verification suites, test runners, and knowledge-graph tools for ZeroCC. Historical one-off debugging scripts and migration helpers are preserved in [`tools/archive/`](./archive/). The [legacy dependency graph snapshot](./archive/deps_graph.json) is archived there alongside its old query scripts. It predates the current `src/zero_cc/` layout and is not used by a build or gate.

All tools are **stdlib-only** (see [`tools/requirements.txt`](./requirements.txt)) — run them with `python3 tools/<subdir>/<script>.py` from the repository root. No virtualenv or third-party packages are required.

## Layout

| Subpackage | Purpose |
| :--- | :--- |
| [`tools/verify/`](./verify/) | Regression gates: optimizer sweep, zero_san, c-torture, diagnostics battery, test runner, driver/linker tests, style check, type-tag verifier, sret verifier, ISA QEMU diffs, `__int128` diff, and more |
| [`tools/analysis/`](./analysis/) | Codegen inspection: ELF verification, RISC-V encoding/relocation checks, vtable auditing, struct ABI/return analysis, SIMD regression, literal verifier, QEMU test runner |
| [`tools/okf/`](./okf/) | Open Knowledge Format (OKF v0.2) linter, search, index, and updater |
| [`tools/toolchain/`](./toolchain/) | Toolchain setup: static-musl cross builds, embed_symtab generator, dev environment setup |
| [`tools/suites/`](./suites/) | Test suite generators (e.g. struct test generator) |
| [`tools/c11/`](./c11/) | C11 feature & concurrency verification suite |
| [`tools/c23/`](./c23/) | C23 differential conformance gate |
| [`tools/vla/`](./vla/) | C99 Variable-Length Array verification suite |

## Active Tools & Verifiers

### `tools/verify/` — Regression Gates

| Tool | Purpose | Example Usage |
| :--- | :--- | :--- |
| [`test_runner.py`](./verify/test_runner.py) | Main test suite runner invoked by `make test` | `python3 tools/verify/test_runner.py` |
| [`test_wrapper.py`](./verify/test_wrapper.py) | Single-test execution wrapper used by `make test-single` | `python3 tools/verify/test_wrapper.py jit/basic` |
| [`opt_sweep.py`](./verify/opt_sweep.py) | Optimizer regression sweep: `-O0..-O3` x JIT + AOT via zerocc itself | `python3 tools/verify/opt_sweep.py` |
| [`opt_contracts_diff.py`](./verify/opt_contracts_diff.py) | Joint 14 optimizer memory/trap, alias & strict-FP differential gate vs `gcc -O2` (`-O0..-O3` AOT + JIT) | `make test-opt-contracts` |
| [`perf_budget.py`](./verify/perf_budget.py) | Compile-performance budget gate (Sprint 178): ratcheted compile-time budgets over an increasing-size corpus (bench, churn, cJSON, deflate.c, sqlite3.c, c-torture sample) — wall per `-O` level + per-pass via `--profile-opts` | `python3 tools/verify/perf_budget.py` / `make test-perf` |
| [`quickjs_smoke.py`](./verify/quickjs_smoke.py) | Pinned QuickJS-NG 0.16.2 x86-64 `-O0`/`-O2` bundled-sysroot smoke gate (Sprint 696) | `python3 tools/verify/quickjs_smoke.py` / `make test-quickjs-smoke` |
| [`bearssl_smoke.py`](./verify/bearssl_smoke.py) | Vendored + pinned upstream BearSSL 0.6 x86-64 `-O0`/`-O2`/`-O3` smoke gate (Sprint 709) | `python3 tools/verify/bearssl_smoke.py` / `make test-bearssl-smoke` |
| [`bzip2_smoke.py`](./verify/bzip2_smoke.py) | Pinned bzip2 1.0.8 x86-64 `-O0`/`-O2`/`-O3` bundled-sysroot smoke gate (Sprint 711) | `python3 tools/verify/bzip2_smoke.py` / `make test-bzip2-smoke` |
| [`xz_smoke.py`](./verify/xz_smoke.py) | Pinned XZ Utils 5.6.4 x86-64 `-O0`/`-O2`/`-O3` bundled-sysroot smoke gate (Sprint 712) | `python3 tools/verify/xz_smoke.py` / `make test-xz-smoke` |
| [`zstd_smoke.py`](./verify/zstd_smoke.py) | Pinned Zstandard 1.5.7 x86-64 `-O0`/`-O3` bundled-sysroot smoke gate (Sprint 712; `-O2` skipped due to pre-existing -O2 codegen bug) | `python3 tools/verify/zstd_smoke.py` / `make test-zstd-smoke` |
| [`libffi_smoke.py`](./verify/libffi_smoke.py) | Pinned libffi 3.4.6 x86-64 `-O0`/`-O2`/`-O3` call/variadic/struct/closure smoke gate (Sprint 761) | `python3 tools/verify/libffi_smoke.py` / `make test-libffi-smoke` |
| [`ncurses_smoke.py`](./verify/ncurses_smoke.py) | Pinned ncurses 6.5 x86-64 `-O0`/`-O2`/`-O3` bundled-sysroot build + `newterm`/`pad`/`copywin` smoke gate (Sprint 763) | `python3 tools/verify/ncurses_smoke.py` / `make test-ncurses-smoke` |
| [`readline_smoke.py`](./verify/readline_smoke.py) | Pinned GNU readline 8.2 x86-64 `-O0`/`-O2`/`-O3` bundled-sysroot build + history/expand/bind smoke gate (Sprint 766) | `python3 tools/verify/readline_smoke.py` / `make test-readline-smoke` |
| [`libuuid_smoke.py`](./verify/libuuid_smoke.py) | Pinned util-linux 2.40.2 libuuid x86-64 `-O0`/`-O2`/`-O3` bundled-sysroot build + generate/unparse/parse/compare smoke gate (Sprint 767) | `python3 tools/verify/libuuid_smoke.py` / `make test-libuuid-smoke` |
| [`expat_smoke.py`](./verify/expat_smoke.py) | Pinned expat 2.6.4 x86-64 `-O0`/`-O2`/`-O3` bundled-sysroot build + XML_Parse/element/CDATA smoke gate (Sprint 768) | `python3 tools/verify/expat_smoke.py` / `make test-expat-smoke` |
| [`libmpdec_smoke.py`](./verify/libmpdec_smoke.py) | Pinned mpdecimal (libmpdec) 4.0.0 x86-64 `-O0`/`-O2`/`-O3` bundled-sysroot (`MACHINE=ansi64`) build + add/sqrt/fma smoke gate (Sprint 794) | `python3 tools/verify/libmpdec_smoke.py` / `make test-libmpdec-smoke` |
| [`libxml2_smoke.py`](./verify/libxml2_smoke.py) | Pinned libxml2 2.13.5 x86-64 `-O0`/`-O2`/`-O3` bundled-sysroot build + DOM/prop/content smoke gate (Sprint 795) | `python3 tools/verify/libxml2_smoke.py` / `make test-libxml2-smoke` |
| [`libuv_smoke.py`](./verify/libuv_smoke.py) | Pinned libuv 1.49.2 x86-64 `-O0`/`-O2`/`-O3` bundled-sysroot build + loop/timer/idle smoke gate (Sprint 796) | `python3 tools/verify/libuv_smoke.py` / `make test-libuv-smoke` |
| [`lz4_smoke.py`](./verify/lz4_smoke.py) | Pinned lz4 1.10.0 x86-64 `-O0`/`-O2`/`-O3` bundled-sysroot build + compress/decompress/HC smoke gate (Sprint 820) | `python3 tools/verify/lz4_smoke.py` / `make test-lz4-smoke` |
| [`jansson_smoke.py`](./verify/jansson_smoke.py) | Pinned jansson 2.14 x86-64 `-O0`/`-O2`/`-O3` bundled-sysroot build + json_loads/auto/dumps smoke gate (Sprint 821) | `python3 tools/verify/jansson_smoke.py` / `make test-jansson-smoke` |
| [`cares_smoke.py`](./verify/cares_smoke.py) | Pinned c-ares 1.34.4 x86-64 `-O0`/`-O2`/`-O3` bundled-sysroot build + DNS write/parse smoke gate (Sprint 822) | `python3 tools/verify/cares_smoke.py` / `make test-cares-smoke` |
| [`libpng_smoke.py`](./verify/libpng_smoke.py) | Pinned libpng 1.6.44 (+ zlib 1.3.1) x86-64 `-O0`/`-O2`/`-O3` bundled-sysroot build + PNG encode/decode pixel-parity smoke gate (Sprint 823) | `python3 tools/verify/libpng_smoke.py` / `make test-libpng-smoke` |
| [`mbedtls_smoke.py`](./verify/mbedtls_smoke.py) | Pinned mbedTLS 3.6.2 x86-64 `-O0`/`-O2`/`-O3` bundled-sysroot build + SHA-256/AES-128-GCM NIST vector smoke gate (Sprint 826) | `python3 tools/verify/mbedtls_smoke.py` / `make test-mbedtls-smoke` |
| [`lua_smoke.py`](./verify/lua_smoke.py) | Pinned Lua 5.4.9 x86-64 `-O0`/`-O2`/`-O3` bundled-sysroot build + interpreter/`luac` bytecode smoke gate (Sprint 778) | `python3 tools/verify/lua_smoke.py` / `make test-lua-smoke` |
| [`suckless_smoke.py`](./verify/suckless_smoke.py) | Pinned suckless sbase/ubase 0.1 x86-64 `-O0`/`-O2`/`-O3` bundled-sysroot build (96+37 tools) + utility smoke gate (Sprint 780) | `python3 tools/verify/suckless_smoke.py` / `make test-suckless-smoke` |
| [`nginx_smoke.py`](./verify/nginx_smoke.py) | Pinned nginx 1.28.3 x86-64 `-O0`/`-O2`/`-O3` bundled-sysroot configure+build (no PCRE/OpenSSL/zlib) + config/HTTP smoke gate (Sprint 781) | `python3 tools/verify/nginx_smoke.py` / `make test-nginx-smoke` |
| [`openssl_smoke.py`](./verify/openssl_smoke.py) | Pinned OpenSSL 3.5.10 LTS x86-64 `-O0`/`-O2`/`-O3` bundled-sysroot Configure+build (no-shared/no-asm) + version/digest/HMAC/AES smoke gate (Sprint 1043) | `python3 tools/verify/openssl_smoke.py` / `make test-openssl-smoke` |
| [`san_sweep.py`](./verify/san_sweep.py) | `zero_san` (-fsanitize=undefined) flag-ON soundness sweep | `python3 tools/verify/san_sweep.py` |
| [`torture_run.py`](./verify/torture_run.py) | GCC `gcc.c-torture` differential conformance gate | `python3 tools/verify/torture_run.py --quick` |
| [`diag_battery.py`](./verify/diag_battery.py) | Differential diagnostics vs gcc on `test/diag/*.c` | `python3 tools/verify/diag_battery.py` |
| [`driver_tests.py`](./verify/driver_tests.py) | Multi-file driver tests (JIT, AOT, duplicate-def, missing-main) | `python3 tools/verify/driver_tests.py` |
| [`backend_matrix.py`](./verify/backend_matrix.py) | Check/regenerate wiring and manifest-backed support docs | `python3 tools/verify/backend_matrix.py --write` / `make test-backend-capability` for the RV64 pilot |
| [`readme_ir_counts.py`](./verify/readme_ir_counts.py) | Generate README IR opcode counts from the validated opcode registries | `python3 tools/verify/readme_ir_counts.py --write` / `make test-opcode-table` |
| [`ir_contract_check.py`](./verify/ir_contract_check.py) | Ratchet structural IR contracts (opcode count, Instr layout, pseudo ops, `ZcTypeRef` temp-tag table, `REG_FLAGS`/`FLAGS_NONE` with the legacy `0xFE` sentinel retired, and the 5-bit `ZcOpSig` payload mask enforced in AOT_FULL; 25 contracts) and stale-claim cleanup items | `python3 tools/verify/ir_contract_check.py` / `make test-opcode-table` |
| [`backend_matrix.py`](./verify/backend_matrix.py) | Generate/check the declarative backend capabilities matrix and README target claims from the backend registry | `python3 tools/verify/backend_matrix.py --write` / `make test-opcode-table` |
| [`zir_parity.py`](./verify/zir_parity.py) | M1 zir canonical round-trip, producer-op coverage, C/ZIR execution parity | `python3 tools/verify/zir_parity.py` / `make test-zir-parity` |
| [`gen_zir_python_bindings.py`](./verify/gen_zir_python_bindings.py) | Generate `python/zerocc_zir.py` builder from the hosted-op registry | `python3 tools/verify/gen_zir_python_bindings.py [--check]` |
| [`zir_python_gate.py`](./verify/zir_python_gate.py) | M1 Python builder freshness, method coverage, fib execution parity | `python3 tools/verify/zir_python_gate.py` / `make test-zir-python` |
| [`linker_tests.py`](./verify/linker_tests.py) | Own-linker (T2) differential battery | `make test-linker` / `make test-linker LINKER_TEST_FLAGS=--strict` |
| [`lto_tests.py`](./verify/lto_tests.py) | Cross-TU Link-Time Optimization (-flto) battery | `python3 tools/verify/lto_tests.py` / `make test-lto` |
| [`pgo_tests.py`](./verify/pgo_tests.py) | Profile-Guided Optimization (-fprofile-generate/-use) battery | `python3 tools/verify/pgo_tests.py` / `make test-pgo` |
| [`pe_tests.py`](./verify/pe_tests.py) | Windows PE/COFF native output (PE32+ .exe / .dll with .edata export table / COFF .obj) battery | `python3 tools/verify/pe_tests.py` / `make test-pe` |
| [`macho_tests.py`](./verify/macho_tests.py) | macOS Mach-O 64-bit native output (MH_EXECUTE, MH_DYLIB, MH_OBJECT, universal fat binaries) battery | `python3 tools/verify/macho_tests.py` / `make test-macho` |
| [`project_runs.py`](./verify/project_runs.py) | Real-world project run & behavior-diff gate (cJSON, zlib, SQLite3 amalgamation in RAM) | `python3 tools/verify/project_runs.py --jit` / `make test-project-runs` |
| [`baremetal_test.py`](./verify/baremetal_test.py) | Embedded baremetal CPU verification gate (linker scripts, LMA/VMA, boundary symbols) | `python3 tools/verify/baremetal_test.py` / `make test-baremetal` |
| [`abi_interop.py`](./verify/abi_interop.py) | External ABI interop: zerocc.o <-> gcc.o linking | `python3 tools/verify/abi_interop.py` |
| [`asm_diff.py`](./verify/asm_diff.py) | Inline-assembly Phase 1 differential gate (`-S` text path) | `python3 tools/verify/asm_diff.py` |
| [`cfg_verifier.py`](./verify/cfg_verifier.py) | CFG layer verification vs independent Python recomputation | `python3 tools/verify/cfg_verifier.py --verify-all` |
| [`loop_unroll_verifier.py`](./verify/loop_unroll_verifier.py) | `-O3` loop unrolling verifier | `python3 tools/verify/loop_unroll_verifier.py` |
| [`mem2reg_verifier.py`](./verify/mem2reg_verifier.py) | mem2reg pass verifier | `python3 tools/verify/mem2reg_verifier.py` |
| [`extension_verifier.py`](./verify/extension_verifier.py) | GNU extensions verifier (statement expressions, case ranges, ...) | `python3 tools/verify/extension_verifier.py` |
| [`regress_exec_diff.py`](./verify/regress_exec_diff.py) | Execution regression differential | `python3 tools/verify/regress_exec_diff.py <listfile>` |
| [`self_host_audit.py`](./verify/self_host_audit.py) | Self-hosting compilation audit: compiles the stage-1 source TUs with `zerocc -c` | `python3 tools/verify/self_host_audit.py` |
| [`self_host_cycle.py`](./verify/self_host_cycle.py) | Self-hosting bootstrap fixed-point verification gate (Stage 1 == Stage 2 identity) | `python3 tools/verify/self_host_cycle.py` / `make test-self-host` |
| [`style_check.py`](./verify/style_check.py) | C style/convention checker | `python3 tools/verify/style_check.py` |
| [`check_claims.py`](./verify/check_claims.py) | In-flight claim checker: `in-flight/NNN.md` schema, 7-day expiry, touch-overlap ordering, generated `IN-FLIGHT.md` index, landing-range claim-deletion + `okf_impact` enforcement (Sprint 970) | `make check-claims` / `python3 tools/verify/check_claims.py [--write-index] [--range A..B]` |
| [`test_check_claims.py`](./verify/test_check_claims.py) | Fixture tests for the claim checker (pass/overlap/expired/okf-none/index-drift/landing-range) | `python3 tools/verify/test_check_claims.py` |
| [`sret_verifier.py`](./verify/sret_verifier.py) | System V AMD64 `>16B` struct return (`sret`) verifier | `python3 tools/verify/sret_verifier.py --verify-all` |
| [`type_tag_verifier.py`](./verify/type_tag_verifier.py) | Frontend type-tag vs backend IR width-mark cross-check | `python3 tools/verify/type_tag_verifier.py --verify-all` |
| [`isa_qemu_diff.py`](./verify/isa_qemu_diff.py) | **Raw binary emitter** differential under QEMU (all 4 ISAs) | `python3 tools/verify/isa_qemu_diff.py --isa aarch64` |
| [`isa128_diff.py`](./verify/isa128_diff.py) | Cross-ISA `__int128` differential gate (raw + `-S` paths) | `python3 tools/verify/isa128_diff.py --isa aarch64` |
| [`avx512_diff.py`](./verify/avx512_diff.py) | AVX-512 EVEX encoding differential gate (raw vs `-S`+GNU as via objdump; hw exec diff when available) | `python3 tools/verify/avx512_diff.py` |
| [`dlfcn_isa_diff.py`](./verify/dlfcn_isa_diff.py) | Cross-ISA dynamic loader differential gate across all 4 ISAs | `python3 tools/verify/dlfcn_isa_diff.py` / `make test-dlfcn-isa` |
| [`pic_stage1_diff.py`](./verify/pic_stage1_diff.py) | Joint 10 Stage 1 x86-64 ELF PIC-lite (`-fPIC`/`-fPIE`/`-shared`/`-pie`) reloc, differential `.so`, and `dlopen` gate | `python3 tools/verify/pic_stage1_diff.py` / `make test-pic` |
| [`licm_test_suite.py`](./verify/licm_test_suite.py) / [`licm_verifier.py`](./verify/licm_verifier.py) | LICM hoisting & safety verification | `python3 tools/verify/licm_test_suite.py` |

### `tools/analysis/` — Codegen Inspection

| Tool | Purpose | Example Usage |
| :--- | :--- | :--- |
| [`elf_verify.py`](./analysis/elf_verify.py) | ELF64 relocatable object (`.o`) section, symbol, and relocation verifier | `python3 tools/analysis/elf_verify.py` |
| [`elf_min.py`](./analysis/elf_min.py) | Minimal read-only ELF32/ELF64 reader shared by raw-emitter tools | `python3 -c "import elf_min; e = elf_min.load('file.o')"` |
| [`riscv_enc_check.py`](./analysis/riscv_enc_check.py) | RISC-V raw-emitter instruction encoding oracle | `python3 tools/analysis/riscv_enc_check.py --zerocc` |
| [`reloc_pair_check.py`](./analysis/reloc_pair_check.py) | RISC-V ELF relocation pairing verifier | `python3 tools/analysis/reloc_pair_check.py --zerocc --test test/isa_qemu/01_arith.c` |
| [`vtable_check.py`](./analysis/vtable_check.py) | Multi-ISA backend vtable slot conformance auditor | `python3 tools/analysis/vtable_check.py --diff riscv64 riscv32` |
| [`cross_isa_comparator.py`](./analysis/cross_isa_comparator.py) | Multi-ISA assembly comparison tool | `python3 tools/analysis/cross_isa_comparator.py test/aot/hello_world.c` |
| [`qemu_test_runner.py`](./analysis/qemu_test_runner.py) | Cross-ISA execution runner using QEMU user-mode emulation | `python3 tools/analysis/qemu_test_runner.py --isa aarch64 test/aot/` |
| [`simd_regression_suite.py`](./analysis/simd_regression_suite.py) | Auto-vectorization (SSE2/SSE4.1, NEON, RVV) regression suite | `python3 tools/analysis/simd_regression_suite.py` |
| [`literal_verifier.py`](./analysis/literal_verifier.py) | Literal verifier | `python3 tools/analysis/literal_verifier.py` |
| [`prologue_epilogue_verifier.py`](./analysis/prologue_epilogue_verifier.py) | Prologue/epilogue emission verifier | `python3 tools/analysis/prologue_epilogue_verifier.py` |
| [`struct_abi_verifier.py`](./analysis/struct_abi_verifier.py) | System V AMD64 struct parameter & return classification verifier | `python3 tools/analysis/struct_abi_verifier.py --test test/abi/struct_return_20byte.c` |
| [`struct_return_verifier.py`](./analysis/struct_return_verifier.py) | Struct return register (`RAX`, `RAX:RDX`, `sret`) codegen checker | `python3 tools/analysis/struct_return_verifier.py` |
| [`struct_asm_analyzer.py`](./analysis/struct_asm_analyzer.py) | Disassembly analyzer for struct copies and stack frame offsets | `python3 tools/analysis/struct_asm_analyzer.py` |
| [`pytrace.py`](./analysis/pytrace.py) | Zero-dependency ptrace debugger, JIT crash inspector, and syscall tracer | `python3 tools/analysis/pytrace.py ./build/bin/zerocc --run test.c` |
| [`pymemcheck.py`](./analysis/pymemcheck.py) | Zero-dependency memory leak & heap corruption checker (Valgrind alternative) | `python3 tools/analysis/pymemcheck.py ./build/bin/zerocc --run test.c` |

### `tools/okf/` — Knowledge Graph

| Tool | Purpose | Example Usage |
| :--- | :--- | :--- |
| [`okf.py`](./okf/okf.py) | OKF v0.2 linter, search, index, and updater | `python3 tools/okf/okf.py lint && python3 tools/okf/okf.py index` |
| [`test_okf.py`](./okf/test_okf.py) | Fixture tests: duplicate frontmatter keys fail lint; `update` collapses duplicate `timestamp:` lines and prepends log entries (newest first) | `python3 tools/okf/test_okf.py` |

### `tools/toolchain/` — Toolchain Setup

| Tool | Purpose | Example Usage |
| :--- | :--- | :--- |
| [`setup_musl_cross.sh`](./toolchain/setup_musl_cross.sh) | Build per-ISA static-musl cross toolchain (`musl-gcc-<arch>`) | `tools/toolchain/setup_musl_cross.sh --arch aarch64 --ccbin aarch64-linux-gnu-gcc` |
| [`update_musl.sh`](./toolchain/update_musl.sh) | Update vendored musl source (checksum-verified, header-diff report, riscv32 prefix rebuild) | `tools/toolchain/update_musl.sh --version <x.y.z> --sha256 <hex> --dry-run` |
| [`update_bearssl.sh`](./toolchain/update_bearssl.sh) | Deliberately update vendored BearSSL smoke corpus (checksum-verified, diff report, smoke-pin rewrite; own sprint + smoke re-verification) | `tools/toolchain/update_bearssl.sh --version <x.y> --sha256 <hex> --dry-run` |
| [`update_quickjs.sh`](./toolchain/update_quickjs.sh) | Deliberately update vendored QuickJS-NG smoke corpus (checksum-verified, vendored-subset staging, smoke-pin rewrite; own sprint + smoke re-verification) | `tools/toolchain/update_quickjs.sh --version <x.y.z> --sha256 <hex> --dry-run` |
| [`update_ryu.sh`](./toolchain/update_ryu.sh) | Update vendored Ryu runtime sources (checksum-verified, diff report) | `tools/toolchain/update_ryu.sh --version <x.y.z> --sha256 <hex> --tarball <path> --dry-run` |
| [`update_c_torture.sh`](./toolchain/update_c_torture.sh) | Deliberately update vendored c-torture corpus (checksum-verified, diff report, corpus-commit rewrite; own sprint + baseline re-ratchet) | `tools/toolchain/update_c_torture.sh --version <commit> --sha256 <hex> --tarball <path> --dry-run` |
| [`update_gcc_dg.sh`](./toolchain/update_gcc_dg.sh) | Deliberately update vendored gcc.dg cases (checksum-verified, diff report) | `tools/toolchain/update_gcc_dg.sh --version <commit> --sha256 <hex> --tarball <path> --dry-run` |
| [`musl_host_toolchain.sh`](./toolchain/musl_host_toolchain.sh) | Build static-musl host toolchain (used by Makefile) | invoked by `make` |
| [`embed_symtab.py`](./toolchain/embed_symtab.py) | Pre-baked `.symtab` generator for zero_rt dlfcn | invoked by `make build/bin/zerocc` |
| [`build_stage1.py`](./toolchain/build_stage1.py) | Self-hosting Stage 1 compiler builder: compiles and links `zerocc-stage1` | `python3 tools/toolchain/build_stage1.py` / `make stage1` |
| [`zerocc.cmake`](./toolchain/zerocc.cmake) | Native CMake toolchain for ZeroCC C99/C11/C23 | `cmake -DCMAKE_TOOLCHAIN_FILE=/path/to/zero_cc/tools/toolchain/zerocc.cmake -S . -B build-zerocc` |
| [`setup_dev_env.sh`](./toolchain/setup_dev_env.sh) | Development environment setup (Ubuntu/Debian/Fedora/Arch/macOS) | `tools/toolchain/setup_dev_env.sh` |

### `tools/suites/` — Test Suite Generators

| Tool | Purpose | Example Usage |
| :--- | :--- | :--- |
| [`struct_test_generator.py`](./suites/struct_test_generator.py) | Automated test generator for struct by-value and return ABI edge cases | `python3 tools/suites/struct_test_generator.py` |

### Standalone Test Suites

| Tool | Purpose | Example Usage |
| :--- | :--- | :--- |
| [`c11/test_c11.py`](./c11/test_c11.py) | C11 feature & concurrency verification suite | `python3 tools/c11/test_c11.py --verbose` |
| [`c23/test_c23.py`](./c23/test_c23.py) | C23 differential conformance gate | `python3 tools/c23/test_c23.py --all` |
| [`verify/preproc_diff.py`](./verify/preproc_diff.py) | Preprocessor (`-E`) differential conformance gate (Sprint 176): `zerocc -E` vs `gcc -E` over `test/preproc/*.c` with normalized output + ratcheted baseline | `python3 tools/verify/preproc_diff.py` / `make test-preproc` |
| [`fuzz/fuzz_diff.py`](./fuzz/fuzz_diff.py) | Differential fuzzing gate (Sprint 177): seeded random-C generator (self-checking programs, Python model of the same AST) vs reference gcc, ratcheted seed corpus under `test/fuzz/` | `python3 tools/fuzz/fuzz_diff.py` / `make test-fuzz` |
| [`vla/test_vla.py`](./vla/test_vla.py) | C99 Variable-Length Array verification suite | `python3 tools/vla/test_vla.py` |

## Path Resolution (`find_repo_root`)

Every tool locates the repository root via [`find_repo_root()`](./__init__.py) instead of hardcoded `os.path.dirname` chains. It walks up from the tool's directory until it finds a repository marker (`AGENTS.md`, `Makefile`, `docs/okf/index.md`). This means tools keep working regardless of how deeply they're nested or whether the `tools/` folder is moved.

## Quick Verification Commands

```bash
# 1. Run full compiler regression suite (227 tests)
make test

# 2. Run C11 feature & concurrency verification suite (11 tests)
python3 tools/c11/test_c11.py --verbose

# 3. Verify System V AMD64 >16B struct return (sret) ABI
python3 tools/verify/sret_verifier.py --verify-all

# 4. Validate OKF v0.2 Knowledge Graph
python3 tools/okf/okf.py lint && python3 tools/okf/okf.py index

# 5. Run zero_san flag-ON soundness sweep (raw + asm paths, all 4 ISAs)
python3 tools/verify/san_sweep.py

# 6. Run optimizer sweep (-O0..-O3 x JIT + AOT via zerocc)
python3 tools/verify/opt_sweep.py
```

## Adding a New Tool

1. Place the script in the appropriate subpackage (`verify/`, `analysis/`, `okf/`, `toolchain/`, or `suites/`).
2. Use `find_repo_root()` for repo-root path resolution (see `tools/__init__.py`).
3. Keep it stdlib-only — add to `tools/requirements.txt` only if a third-party dependency is truly necessary.
4. Add a row to the table above and update all references in `Makefile`, `AGENTS.md`, and `docs/okf/build-and-verification.md`.
