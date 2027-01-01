# zero_cc — Standalone Embeddable C99/C11/C23 Compiler

ZeroCC is a lightweight, embeddable C99/C11/C23 compiler (with GNU extensions) using a two-pass architecture: source lowers to a flat, <!-- zc-ir-count:intro:start -->545-opcode<!-- zc-ir-count:intro:end --> IR, which is optimized, register-allocated, and emitted to any of five target configurations (`x86-64`, `aarch64`, `aarch32`, `riscv64`, `riscv32`). It compiles to machine code for a JIT (`--run`, the default) or to assembly, ELF objects, and — via ZeroCC's own linker — directly-executable freestanding or baremetal binaries linked against its own `zero_rt` runtime, with no host libc involved.

**Developing ZeroCC?** Start with [CONTRIBUTING.md](CONTRIBUTING.md).

## Features (summary)

- **C99/C11/C23** freestanding compiler with GNU extensions; optional `zero_rt` standard library
- **Multi-ISA**: x86-64, AArch64, AArch32, RISC-V 64, RISC-V 32; assembly (`-S`) and raw binary (`-c`) emitters, differential-tested under QEMU
- **JIT** (`--run`, W^X, self-hosting dynamic loader) and **AOT** (`-o`, `-S`, `-c`) backends
- **Own ELF64/ELF32 linker & `ar` archiver** (`--zerocc-link`, `--ar`) producing static ELF executables without host libc, with an x86-64 static PIE option; section size/memsz derive once from the layout cursor and freeze at VMA assignment (later growth is an error, Sprint 938), external `SHN_COMMON` symbols link, and linker scripts honor explicit section VMAs, `(NOLOAD)` extents, and unknown-region diagnostics (935–937)
- **Textual IR (`.zir`)**: versioned opcode-name text format with loader/verifier (`--emit-zir`, single-input host `--run` of `.zir`; cross/LTO/multi-input refused), plus a Python builder generated from the hosted opcode registry (`python/zerocc_zir.py`); see `docs/ir_text_format.md`
- **zero_rt**: freestanding runtime (heap, strings, stdio, C11/POSIX threads, int128, complex division) compiled by zerocc itself
- **Inline assembly** (GNU extended asm, Phases 1–3), **AddressSanitizer / UBSan** target-side traps (bundled native x86-64 musl ASan covers stack/global, live heap bounds, and quarantined use-after-free, Sprints 912–914), **stack protector**
- **Optimization levels** `-O0`…`-O3` (constant folding, DCE, copy propagation, mem2reg, CSE, GVN, LICM, branchless, strength reduction, loop unroll, auto-vectorization, small-function inlining); `-flto` cross-TU LTO/IPCP
- **__int128**, `__float128`, `_Float16` (including x86-64 and AArch32), `_Complex`, `_Thread_local`, `_Atomic`, `_Generic`, `_Alignas`, VLAs, designated initializers, statement expressions, nested functions (activation-bound contexts are opt-in on Linux x86-64 SysV AOT via `ZC_X86_TRAMP_POOL=1`, Sprint 865; see Known Limitations), computed goto, GNU vectors (`__m128`/`__m256`/`__m512`, SysV ABI & `va_arg`, AVX-512 F/BW/DQ/VL/VNNI/VPOPCNTDQ/VBMI/VBMI2/BF16/FP16)
- C23 features include `true`/`false`, `nullptr`, `constexpr`, `typeof`/`typeof_unqual`, `#embed`, `#warning`, `#error`, empty `{}` initializers, `[[attr]]` attributes
- **Hermetic static-musl host** binary; **in-process ELF dynamic loader** (`dynlink.c`) so statically-linked JIT code can `dlopen()` real `.so` libraries

Full design detail lives in the OKF knowledge graph (`docs/okf/`); see the [documentation map](#documentation--knowledge-graph) below.

## Quick Start

```bash
make -j$(nproc)                      # build build/bin/zerocc + test binaries + zero_rt.a (all ISAs)
make test                            # run the full regression suite

# JIT run (default) or AOT compile
./build/bin/zerocc prog.c            # JIT-run prog.c
./build/bin/zerocc prog.c -o prog    # AOT executable (system linker)
./build/bin/zerocc prog.c -S         # emit assembly
./build/bin/zerocc prog.c -c -o prog.o   # emit an ELF object
./build/bin/zerocc prog.c --zerocc-link -o prog  # own linker + zero_rt, no libc

# Self-hosting bootstrap verification
make stage1-ownlink                  # build self-hosted stage 1 with ZeroCC's own linker
make test-self-host-ownlink          # verify 100% bit-for-bit identity across bootstrap cycle
```

### Using ZeroCC with CMake

For a native Linux C project, use CMake 3.22 or later and a fresh build directory:

```sh
cmake -S /path/to/project -B build-zerocc \
  -DCMAKE_TOOLCHAIN_FILE=/path/to/zero_cc/tools/toolchain/zerocc.cmake \
  -DZEROCC_EXECUTABLE=/path/to/zerocc
cmake --build build-zerocc
```

Omit `ZEROCC_EXECUTABLE` if `zerocc` is on `PATH`. The opt-in toolchain maps
`C_STANDARD` and `c_std_*` to ZeroCC's C99, C11 and C23 modes. CMake
reports ZeroCC as GNU 4.7.0, from ZeroCC's compatibility macros, and the
toolchain does not change that identity or those macros.
`C_EXTENSIONS` picks the `c` or `gnu` spelling; it does not add stricter
language checks. C17 is a C11 alias in the driver and is not advertised as a
separate mode. This toolchain is for native hosted C, not C++ or cross builds.

### CLI

```
zerocc [options] <source.c> [more.c ...]

  -o <file>        Output file (executable or object with -c)
  -c               Compile to object file (.o) only
  -S               Emit assembly
  -E               Preprocess only, to stdout (or -o file)
  -O0..-O3         Optimization level (-O1 is default; -O / -Os / -Oz / -Ofast alias to 1 / 2 / 3 / 3)
  -flto            Enable cross-TU link-time optimization
  -std=<dialect>   c99, gnu99, c11, gnu11 (default), c17, gnu17, c23, gnu23
  -I<dir>  -isystem <dir>   Add include / system include directory
  -D<macro>  -U<macro>      Define / undefine a macro
  -include <file>           Force-include a file before the main source
  --target <arch>   Target architecture (x86-64, aarch64, aarch32, riscv64, riscv32)
  --baremetal       Baremetal / embedded CPU target mode
  -ffreestanding    Freestanding environment (__STDC_HOSTED__=0, __BAREMETAL__=1)
  -nostdlib         Do not link standard libraries or startup objects
  -T <file>         Linker script defining MEMORY regions (FLASH/RAM) and LMA/VMA mapping
  --pe, -mpe        Emit Windows PE32+ executable (.exe) or DLL (.dll with -shared)
  -shared           Produce a shared library / Windows DLL
  -mwindows         Windows GUI subsystem (resolves WinMain entry point)
  -mconsole         Windows console subsystem (default)
  -fsanitize=undefined  Target-side UB traps (signed overflow, div/rem by zero, shift bounds)
  --zerocc-link     Link with ZeroCC's own linker (+ zero_rt); opt out: --no-zerocc-rt
  --zerocc-link-pie Link a self-relocating static PIE (x86-64)
  -r                Combine direct x86-64 ELF64 .o files into another .o, with no runtime
  --bundled-sysroot Use the target sysroot bundled next to the binary
  --sysroot=<dir>   Use a specific target sysroot
  --ar <cmd> <lib.a> [objs...]  Built-in GNU ar archiver
  -MMD / -MF <file> / -MT <target>   Dependency-file generation
  -dump-ir / -dump-cfg   Dump IR / control-flow graph
  --emit-zir        Emit textual IR (.zir) for the input module
  --profile-opts    Print per-pass optimization timings
  -v, --verbose     Verbose output
  --version / -h, --help
```

Use `-g` to emit debug information and `-gdwarf-5` to select DWARF 5. Some other GCC-compatible flags are accepted for build-system compatibility; `-v` reports passthrough or ignored options.

## Directory Structure

```
zero_cc/
├─ include/                # Public embeddable headers (zero_cc.h, zero_cc_fwd.h, C11 reference headers)
├─ src/
│   ├─ main.c              # Driver entry: CLI, mode dispatch, multi-TU and LTO phases
│   └─ zero_cc/
│       ├─ common/         # Arena allocator, hash tables, POSIX shims
│       ├─ core/           # Compiler state, preprocessor, pragma state, LTO engine, multi-TU merge
│       ├─ driver/         # Driver helpers (CLI option parsing, AOT asm emission, link_pipeline.c: compile-and-link stages)
│       ├─ lexer/          # Tokenizer
│       ├─ parser/         # Arena-based AST parser
│       ├─ semantic/       # Semantic analysis: types, scopes, diagnostics
│       ├─ ir/             # IR, AST→IR lowering, linear-scan regalloc, ABI classify, asm/machine emitters
│       ├─ opt/            # IR passes + CFG/dominators
│       ├─ isa/            # TargetTraits + Backend vtable; x86/ (x86-64, split into core, AVX-512, ext, inline-asm files), aarch64/ (AArch64 raw and text emitters), aarch32, riscv/ (RV64 and RV32 emitters, shared encoders)
│       ├─ simd/           # Vector support: builtins/ (intrinsic lowering), vectorize/ (loop auto-vectorizer), slp/
│       ├─ jit/            # JIT image build/merge, ELF emission, TLS backend
│       ├─ linker/         # Own ELF64/ELF32 static linker, linker scripts (LMA/VMA), ar writer
│       └─ types/          # Type system, symbols, virtual registers
├─ python/                 # Python .zir builder generated from the hosted opcode registry
├─ zero_rt/                # Freestanding runtime compiled by zerocc for all ISAs (+ host dlfcn/)
├─ third_party/vendor/     # Vendored deps (musl-1.2.6, Ryū, gcc.c-torture corpus)
├─ test/                   # Regression suites
├─ tools/                  # Verification & tooling (see tools/README.md)
├─ docs/                   # OKF knowledge graph (docs/okf/), CHANGELOG, plan, coding style, archive
├─ .agents/skills/         # Agent skills
├─ AGENTS.md               # Contributor / agent workflow & verification rules
├─ CONTRIBUTING.md         # Outside-PR process: Apache-2.0 OR MIT confirmation, gates, IR/ABI signoff
├─ LICENSE                 # Dual-license notice (Apache-2.0 OR MIT)
├─ LICENSE-APACHE          # Apache License, Version 2.0
├─ LICENSE-MIT             # MIT License
└─ Makefile                # Build system
```

## Test Gates

Gate counts live in [Test Results](#test-results) and the changelog, not here. Run cheap gates foreground; background long ones (`make test-torture`).

```bash
make test               # Full regression suite (unit, semantic, ABI, JIT, AOT)
make test-opt           # Optimizer sweep -O0..-O3 via zerocc itself (REQUIRED after any optimizer/regalloc change)
make test-san           # zero_san flag-ON soundness sweep (+ cross-ISA qemu smoke)
make test-baremetal     # Embedded baremetal CPU gate (linker scripts -T, Flash/RAM LMA/VMA)
make test-torture       # GCC c-torture conformance gate (needs gcc-15; long — background it)
make test-c23           # C23 differential gate vs gcc-15
make test-preproc       # Preprocessor (-E) differential gate vs gcc-15
make test-fuzz          # Differential fuzzing gate vs gcc-15
make test-perf          # Compile-performance budget gate
make test-asm           # Assemble and run the -S output; compare with host GCC
make test-abi-interop   # Bidirectional zerocc.o <-> gcc.o external ABI interop
make test-project-diff  # cJSON / zlib / sqlite3.c compile gate at -O0/-O2
make test-driver        # Multi-TU driver, JIT/AOT + per-input -c/-S
make test-zir-parity    # M1 zir round-trip + C/ZIR execution parity gate
make test-zir-python    # M1 Python zir builder freshness + execution parity gate
make test-linker        # Own linker & archiver across all ISAs
make test-lto           # Cross-TU LTO verification battery
make test-pgo           # Profile-guided optimization battery
make test-target-asan   # Target-side AddressSanitizer gate
make test-lua-smoke     # Lua 5.4.9 build+smoke at -O0/-O2/-O3 (Sprint 778)
make test-suckless-smoke # suckless sbase/ubase build+smoke at -O0/-O2/-O3 (Sprint 780)
make test-nginx-smoke   # nginx build+smoke at -O0/-O2/-O3 (Sprint 781)
make test-openssl-smoke # OpenSSL 3.5.10 build+smoke at -O0/-O2/-O3 (Sprint 1043)
make test-pe             # Windows PE/COFF native output battery
make test-macho          # macOS Mach-O 64-bit native output battery
make test-isa-qemu      # Raw-emitter QEMU gate (all ISAs; needs cross toolchains + QEMU)
make test-isa128        # Cross-ISA __int128 gate
make test-simd          # Vector corpora, AVX-512, and NEON/SVE/RVV QEMU gates
make test-avx512        # AVX-512 encoding and hardware checks (GCC 15)
make sysroot-aarch64    # Build the pinned AArch64 musl sysroot (cross GCC, producer only)
make test-neon-qemu     # NEON on QEMU with bundled musl and the built-in linker
make test-neon-qemu-gnu # Separate GNU cross-link NEON interop check
make test-release-neon  # Package, install and test NEON with an empty compiler PATH
make test-release-math  # Same installed artifacts: bundled musl math smoke + coverage matrix
make test-sve-qemu      # SVE execution gate (hardware predicate path, VL 128/256/512 under qemu-user)
make test-backend-capability # RV64 VSETVLI raw/text checks and execution
make test-rvv-qemu      # RVV execution gate under qemu-riscv64 (VLEN 128/256/512)
make test-dlfcn-isa     # Cross-ISA dynamic loading gate (all ISAs under QEMU)
make test-opcode-table  # Check IR registries and generated README counts
make audit-self-host    # Self-hosting compilation audit of stage-1 source TUs with zerocc -c
make test-self-host     # 3-stage self-hosting fixed-point bootstrap gate
make test-self-host-ownlink # Own-linker 3-stage self-hosting fixed-point bootstrap gate
make asan               # ASan+UBSan build of the compiler itself (host GCC 14.4+; core-pipeline changes)
```

For AArch64 hosted cross-compilation from the x86-64 Linux release, extract the separately checksummed, version-matched AArch64 sysroot and run `zerocc --target aarch64 --sysroot=/path/to/extracted/sysroot input.c -o output`. The native tarball does not carry the target sysroot. The companion uses musl `libc.a` for math (`libm.a` is an empty compatibility archive) and includes no `libgcc.a`. Sprint 652 gates bundled musl math coverage on both shipped artifacts: a math-only smoke through the own linker with an empty PATH, plus a declared-vs-defined matrix for `math.h`/`complex.h`/`fenv.h` (183/183, 66/66, 11/11 on x86-64 and AArch64). AArch64 long-double libm calls are excluded (double-width internal model vs musl binary128 ABI); the GNU cross-link check remains separate.

**Rules of thumb:** `make test` builds its test binaries with host `gcc`, so it does *not* exercise zerocc's optimizer or codegen — verify parser/IR/ABI changes directly with `./build/bin/zerocc` in both AOT and JIT modes, and run `make test-opt` after any optimizer change. Never rebuild `build/bin/zerocc` while a long gate is running. See [`AGENTS.md`](AGENTS.md) and [`docs/okf/build-and-verification.md`](docs/okf/build-and-verification.md).

## Test Results

The [changelog](docs/CHANGELOG.md) records per-sprint results. These are
snapshots, not a claim that every suite passed on the current revision. The
Older rows are dated snapshots; the native ledger row is generated from its
pinned TAP transcript and lags the board-recorded counts below it:

| Verification | Verified result |
| --- | --- |
| Native regression (result ledger) | <!-- zc-native-result:start -->472/472 passed; local native run at `dc7ece19e396` ([evidence](docs/results/native/dc7ece19e39613befceed65cce27d538b593348e/run.json))<!-- zc-native-result:end --> |
| Own linker and archiver (`make test-linker`) | strict own-linker 90/90 on Sprint 940; baremetal gate PASS (935–938) |
| Native regression and driver | 583/583 native and 566/566 driver on Sprint 940 (board-recorded) |
| Five-ISA raw differential | strict five-ISA 725/725 on Sprint 939 (board-recorded) |
| IR opcode registry (`make test-opcode-table`) | <!-- zc-ir-count:registry:start -->545 frozen opcode names and operand signatures; 68 hosted (59 producer, 9 loader-internal)<!-- zc-ir-count:registry:end --> |

See [the workflow definitions](.github/workflows/) for the hosted gates.
Main push CI skips `.md`-only changes; PR CI, nightly and release triggers
keep their existing behavior.

## Recent kernel benchmarks

These are native x86-64 `-O3` runtime medians for the named kernels, not compiler speed or a general GCC comparison. Each change is compared to its own previous landed compiler.

| Kernel | ZeroCC raw, before → after | GCC 15.3 reference |
| --- | ---: | ---: |
| `copy_loop` (685) | 276.0 → 137.4 ms | 121.6 ms default; 136.5 ms scalar |
| `fib_calls` (686) | 303.4 → 226.3 ms | 216.6 ms |
| `str_scan` (687) | 171.7 → 105.5 ms | 103.8 ms default; 103.9 ms with `-fwrapv` |

Both ZeroCC emitters improved, with the same observed checksums. The scan timing uses the existing benchmark, whose signed hash can overflow; correctness was tested separately on defined inputs. [Measurement details and AArch64 results](docs/okf/perf-measurements.md#recent-generated-code-benchmarks) distinguish native timings from guest instruction counts.

## C23 Support

| Feature | Status |
|---------|--------|
| `nullptr` / `nullptr_t` | ✅ Complete |
| `true` / `false` | ✅ Complete |
| `constexpr` data declarations | ✅ Complete |
| `typeof` / `typeof_unqual` (+ dependent params) | ✅ Complete |
| `#warning` / `#error` directives | ✅ Complete |
| Unsized-array designator sizing | ✅ Complete |
| Empty `{}` initializers | ✅ Complete |
| `[[attr]]` standard attributes | ✅ Complete |
| Differential C23 gate vs gcc-15 | ✅ Verified |

## C11 Support

| Feature | Status |
|---------|--------|
| `_Thread_local` (static TLS) | ✅ Complete |
| `_Atomic` / `<stdatomic.h>` | ✅ Implemented |
| `_Alignas` / `_Alignof` | ✅ Implemented |
| `_Noreturn` / `<stdnoreturn.h>` | ✅ Implemented |
| `_Static_assert` | ✅ Implemented |
| `_Generic` | ✅ Complete |
| `inline` semantics | ✅ Implemented |
| `<threads.h>` / `pthread_*` | ✅ Complete |
| `_Complex` (C99 + GNU integer complex) | ✅ Implemented |

## Documentation & Knowledge Graph

ZeroCC maintains an **Open Knowledge Format (OKF v0.2)** knowledge graph in [`docs/okf/`](docs/okf/index.md); historical design notes are preserved in [`docs/archive/`](docs/archive/).

| Document | Description |
|----------|-------------|
| `docs/okf/index.md` | Root knowledge-graph navigator |
| `docs/okf/architecture-pipeline.md` | Compilation pipeline & source file map |
| `docs/okf/frontend-and-types.md` | Type system, structs, VLAs, C11/C23 features, virtual headers |
| `docs/okf/multi-tu.md` | Multi-translation-unit driver & JIT image merge (T1) |
| `docs/okf/own-linker.md` | Own ELF64/ELF32 linker, GNU `ar` archiver & relocation set (T2) |
| `docs/okf/zero-rt.md` | `zero_rt` freestanding runtime |
| `docs/okf/host-runtime-and-portability.md` | Static-musl host toolchain, self-hosting `dlfcn`, dynamic loader |
| `docs/okf/ir-and-regalloc.md` | IR & linear-scan register allocation |
| `docs/okf/optimization-passes.md` | Active IR optimization passes & safety invariants |
| `docs/okf/build-and-verification.md` | Build targets, direct compiler testing & ABI verifiers |
| `docs/okf/abi-sysv-x86_64.md` | System V AMD64 ABI struct classification |
| `docs/okf/isa-backends.md` | Multi-ISA backend vtable, JIT vs AOT emission, relocations |
| `docs/okf/global-data-relocs.md` | Data section, global initializers & pointer relocations |
| `docs/okf/tls-static.md` | Static TLS (`_Thread_local`) support |
| `docs/okf/scalar-float-x86.md` | Scalar float pipeline (x86-64) |
| `docs/okf/c-torture-gate.md` | GCC `c-torture` differential conformance gate |
| `docs/okf/target-abstraction-roadmap.md` | Multi-ISA target modularity refactoring roadmap |
| `docs/okf/inline-assembly-roadmap.md` | Integrated inline assembly roadmap |
| `docs/okf/perf-measurements.md` | Measured compiler costs and named generated-code benchmarks |
| `docs/okf/sanitizer-roadmap.md` | Target-side sanitizer roadmap |
| `docs/ir_text_format.md` | Textual IR (.zir) format, loader and verifier contract |
| `docs/nested_function_contexts.md` | Nested-function context design; opt-in W^X pool status |
| `docs/ms_abi_nested_functions.md` | `ms_abi` nested functions with captures: parked design notes |
| `docs/joint_hardening_plan.md` | Joint-hardening plan: subsystem-boundary contracts and sequencing |
| `docs/CHANGELOG.md` | Full release notes |
| `docs/development_plan.md` | Project development roadmap |
| `docs/coding_style.md` | C style & convention rules |
| `tools/README.md` | Verification & tooling suite documentation |
| `CONTRIBUTING.md` | Outside-PR process: Apache-2.0 OR MIT confirmation, sprint-at-merge, gates, IR/ABI signoff |

## Developer Tooling & Prerequisites

| Tool | Role | Tier |
|------|------|------|
| GNU Make 4.0+, GCC ≥ 13 / Clang ≥ 14 | Build `zerocc` + host test binaries | **Core** |
| Python 3.8+ | Test runners, ABI verifiers, OKF graph | **Core** |
| Git | Source control | **Core** |
| GCC 15 | Reference for c-torture, C23 and AVX-512 gates | **Differential (required)** |
| GCC 14 / 13 | Multi-version baseline probes | **Differential** |
| GCC 14.4+ | Host ASan/UBSan builds (`make asan`; set `HOST_GCC=/path/to/gcc`) — GCC 14.3 failed some AVX-512 FP16 fixtures under ASan | **Sanitizer** |
| QEMU user static + cross gcc (aarch64/riscv64) | Cross-ISA execution & reference | **Cross-ISA** |
| Static musl cross-wrappers (`tools/toolchain/setup_musl_cross.sh`) | Raw-emitter differential gate | **Cross-ISA** |
| tmux | Supervises long gates (`make test-torture`) | **Recommended** |

```bash
# Core build & Python tooling
sudo apt install -y build-essential python3 python3-pip git tmux gdb valgrind

# Reference GCC 15 for C23 + c-torture differential gates
sudo apt install -y gcc-15

# Cross toolchains + QEMU for ISA gates
sudo apt install -y qemu-user-static gcc-aarch64-linux-gnu gcc-riscv64-linux-gnu gcc-riscv64-unknown-elf

# Static musl cross-wrappers for raw-emitter differential verification
tools/toolchain/setup_musl_cross.sh --arch aarch64 --ccbin aarch64-linux-gnu-gcc
tools/toolchain/setup_musl_cross.sh --arch riscv64 --ccbin riscv64-linux-gnu-gcc
tools/toolchain/setup_musl_cross.sh --arch riscv32 --ccbin riscv64-linux-gnu-gcc --extra "-march=rv32gc -mabi=ilp32d" --host riscv32-linux-musl
```

For the strict x86-64 QEMU gate, use a build of `qemu-x86_64-static` that emulates F16C. QEMU 8.2.2 (Ubuntu 24.04) and 10.0.13 are verified; 6.2 can report `SIGILL` on valid half-float instructions. Check `qemu-x86_64-static --version` if your distro ships an older binary.

All `tools/` scripts are stdlib-only, located via `find_repo_root()` (`tools/__init__.py`), and run as `python3 tools/<subdir>/<script>.py`.

## Building

ZeroCC is a single static binary linked against in-tree vendored musl (`third_party/vendor/musl/musl-1.2.6`) with zero host-libc runtime dependencies (`ldd build/bin/zerocc` → `"not a dynamic executable"`).

```bash
# One-command dev environment setup
./tools/toolchain/setup_dev_env.sh

# Or manually build:
make -j$(nproc) build/bin/zerocc

# Quick sanity check:
./build/bin/zerocc --run -O0 test/jit/basic.c
```

## Embedding

Embed the library in your own program (compile the `src/zero_cc/` sources with your own `main`; there is no prebuilt compiler archive):

```bash
gcc -Wall -Isrc -Iinclude -fcommon your_main.c $(find src/zero_cc -name '*.c') -o your_app
musl-gcc -Wall -Isrc -Iinclude -fcommon your_main.c $(find src/zero_cc -name '*.c') -static  # glibc-free host
```

## Contributing

Outside contributions come in as pull requests; see
[CONTRIBUTING.md](CONTRIBUTING.md) for the full process. The short version:

- **Apache-2.0 OR MIT confirmation required**: every PR states in its
  description that the contribution is the author's to submit and is
  dual-licensed under Apache-2.0 OR MIT (inbound equals outbound; no CLA).
  Third-party code must be disclosed with its source and license.
- **Sprint numbers are assigned at merge** by the maintainer, who records
  the number in the landing commit, changelog, and OKF log. Outside PRs do
  not claim sprint numbers or add `in-flight/NNN.md` claim files — that
  sequence belongs to the maintainer's own streams (see the
  [in-flight claims](IN-FLIGHT.md) and the
  [parallel-work rules](AGENTS.md#9-working-in-parallel)); check it before
  starting so your change does not collide with claimed work.
- **Gates by change class**: CI green plus the local gates matching what
  you touched, listed with their counts in the PR description. The map is
  in [CONTRIBUTING.md](CONTRIBUTING.md#gates) and
  [`AGENTS.md`](AGENTS.md) §6.
- **IR/ABI changes need maintainer signoff** before merge — opcode
  registry, `.zir` format/verifier, ABI classification and calling
  conventions are trust boundaries; agree the design in an issue first.
- Read [`AGENTS.md`](AGENTS.md) (build/verification rules) and
  [`docs/coding_style.md`](docs/coding_style.md) (layout, include order,
  naming `zero_cc_*` / `ZeroCC*` / `ZERO_CC_*`); consult the OKF graph
  (`docs/okf/index.md`) before scanning `docs/`, and update the relevant
  OKF page after a feature or fix.

## Support Matrix

<!-- zc-backend-support:start -->
The checks below describe coverage, not pass results for this revision. A skipped check is not a pass. Cross execution under QEMU is not execution on a native OS or device.

| Target | ABI | Tier | Checks | Notes |
| :--- | :--- | :--- | :--- | :--- |
| **x86-64 (Linux)** | SysV AMD64 | **Verified (Alpha)** | Execution: `make test-torture`; Execution: `make test-opt`; Execution: `make test-abi-interop`; Execution: `make test-self-host`; Execution: `make test-sysroot`; Execution: `make test-no-toolchain` | Bundled musl and static ELF (`ET_EXEC` / static PIE) via own linker. System linker fallback for `-shared` / dynamic glibc. |
| **AArch64 (Linux)** | AAPCS64 | **Experimental** | Execution: `make test-isa-qemu`; Execution: `make test-isa128`; Execution: `make test-no-toolchain` | Static ELF64 via own linker. |
| **RISC-V 64 (Linux)** | LP64D | **Experimental** | Execution: `make test-isa-qemu`; Execution: `make test-isa128`; Execution: `make test-no-toolchain`; Execution: `make test-backend-capability` | Static ELF64 via own linker. The RVV pilot covers VSETVLI only. |
| **AArch32 (Linux)** | AAPCS-VFP | **Experimental** | Execution: `make test-isa-qemu` | Static ELF32; the AArch32 [GCC ABI interop fixtures](test/abi_interop/aarch32/README.md) describe core-register and VFP coverage. |
| **RISC-V 32 (Linux)** | ILP32 | **Experimental** | Execution: `make test-isa-qemu` | Static ELF32; see [cross-target verification](docs/okf/build-and-verification.md). |
| **Windows PE/COFF (x86-64)** | Microsoft x64 | **Experimental** | Structural: `make test-pe` | Dedicated writer. Output-format checks do not establish native Windows execution. |
| **macOS Mach-O (x86-64)** | Darwin x86-64 | **Experimental** | Structural: `make test-macho` | Dedicated writer. Output-format checks do not establish native macOS execution. |
| **macOS Mach-O (arm64)** | Darwin arm64 | **Experimental** | Structural: `make test-macho` | Dedicated writer. Output-format checks do not establish native macOS execution. |
<!-- zc-backend-support:end -->

## Pre-1.0 support and stability

ZeroCC is opt-in before 1.0. The first Alpha target is native x86-64 Linux
with the bundled musl sysroot and static linking. The [support matrix](#support-matrix)
distinguishes native execution, cross-target tests, and output-format checks.
A listed target or passing smoke test is not a promise that every program
works, and ZeroCC is not yet a drop-in replacement for GCC.

Pin a release or commit and its matching sysroot for reproducible builds. The
CLI, library API, IR formats, and implementation-specific behavior can change
before 1.0. Rebuild and rerun your tests when upgrading, especially if you
mix ZeroCC and GCC objects. Reports are welcome, but there is no guaranteed
response time, support window, or backport schedule.

### Reporting a compiler bug

Include enough for someone else to run the same test:

1. **Version and target:** `zerocc --version` and the commit or package version,
   the host OS/architecture, and the target architecture/ABI. Note the sysroot,
   libc, linker, or emulator if it affects the result.
2. **Exact commands and inputs:** Paste the build and run commands, including
   the language mode, optimization level, target flags, and whether you used
   JIT, assembly, or object output. Include the smallest shareable source and
   input that still shows the problem. Remove secrets and private paths.
3. **Expected and actual results:** Include the relevant output or diagnostics
   and the exit status. Say which step gives the wrong result.
4. **GCC comparison:** Give the GCC version, equivalent command with the same
   dialect, target and optimization level, and its result on the same input.
   If a comparable GCC run is not possible, say why.

## Known Limitations (summary)

- **Shared-library output (ELF)**: ZeroCC's own ELF linker produces static `ET_EXEC` and x86-64 static PIE (`ET_DYN`), but not ELF shared libraries (PE `.dll` and Mach-O `.dylib` writers exist, and runtime `dlopen` works via `dynlink.c`).
- **Linker script grammar subset**: `MEMORY` regions (`ORIGIN`/`LENGTH`), `ENTRY`, recursive arithmetic expressions, `PROVIDE`/`PROVIDE_HIDDEN`, `SECTIONS` placement with explicit section VMA, `>`/`AT>`/`(NOLOAD)`/`ALIGN`/`SUBALIGN`, canonical input patterns (`*(.text*)`-style), `/DISCARD/` of note sections, and boundary symbols. `PHDRS`, `OVERLAY`, input-section sorting (`SORT_BY_NAME` etc.), non-canonical wildcards, `ASSERT`, `INPUT`/`GROUP`, data commands (`LONG`/`QUAD`/`BYTE`/...), and fill expressions are not honored — they are diagnosed as unsupported instead of silently ignored.
- **zero_rt surface**: freestanding runtime only; heavyweight POSIX APIs (signals, locale, BSD sockets, robust thread attributes) require host musl libc.
- **Nested-function contexts**: by default, two live activations taking the address of the same capturing nested function share one context. The activation-bound W^X precompiled-entry pool is opt-in (`ZC_X86_TRAMP_POOL=1`), Linux x86-64 SysV AOT only, 8 entries per body with a capacity trap; JIT, LTO, PIE/shared, nonlocal exits, and other ISAs are not covered yet.
- **AVX-512 FP16 execution** is host-dependent: encoding is diffed against GNU-as, but execution checks skip where the host lacks AVX512-FP16, and QEMU TCG cannot execute AVX-512 at all.
- **Non-SSA linear IR**: flat `Instr` array with a lazy, versioned CFG/dominator tree — not a global SSA form. SCCP (Sprint 237) and PRE (Sprint 226) are implemented, but full SSA-dependent global transformations are not. Conservative inlining/unrolling filters apply.

## Future Roadmap

See the [development plan](docs/development_plan.md) for active claims and unpicked roadmap options, and the [toolchain roadmap](docs/okf/hermetic-toolchain-roadmap.md) for release criteria.

## Self-Hosting

ZeroCC is fully self-hosting and reproducible:
- `zero_rt` is compiled **by zerocc itself** across target ISAs, archived with `zerocc --ar`, and `--zerocc-link` produces static executables with no host libc.
- ZeroCC audits the stage-1 translation units in `src/` (`make audit-self-host`), builds `zerocc-stage1`, and compiles `zerocc-stage2` with Stage 1 == Stage 2 **100% bit-for-bit identical** (`make test-self-host`).
- ZeroCC's own static linker links all compiler objects + libc into a standalone static binary, **100% bit-for-bit identical fixed point** (`make test-self-host-ownlink`).

## License

ZeroCC is dual-licensed under either the [Apache License, Version 2.0](LICENSE-APACHE) or the [MIT License](LICENSE-MIT) (`Apache-2.0 OR MIT`), at your option. See [LICENSE](LICENSE) for details.

## Acknowledgements

The `gcc.c-torture` conformance corpus is vendored from `gcc-mirror`, the host static toolchain vendors `musl-1.2.6`, and float formatting in `zero_rt` uses the vendored Ryū algorithm.
