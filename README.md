# zero_cc — Standalone Embeddable C99/C11/C23 Compiler

ZeroCC is a lightweight, embeddable C99/C11/C23 compiler (with GNU extensions) using a two-pass architecture: a flat IR is lowered, optimized, register-allocated, and emitted to any of five target configurations (`x86-64`, `aarch64`, `aarch32`, `riscv64`, `riscv32`). It compiles to machine code for a JIT (`--run`, the default) or to assembly, ELF objects, and — via ZeroCC's own linker — directly-executable freestanding or baremetal binaries linked against its own `zero_rt` runtime, with no host libc involved.

**Developing ZeroCC?** Start with [Contributing](#contributing).

## Features (summary)

- **C99/C11/C23** freestanding compiler with GNU extensions; optional `zero_rt` standard library
- **Multi-ISA**: x86-64, AArch64, AArch32, RISC-V 64, RISC-V 32; assembly (`-S`) and raw binary (`-c`) emitters, differential-tested under QEMU
- **JIT** (`--run`, W^X, self-hosting dynamic loader) and **AOT** (`-o`, `-S`, `-c`) backends
- **Own ELF64/ELF32 linker & `ar` archiver** (`--zerocc-link`, `--ar`) producing static `ET_EXEC` binaries with no host libc
- **zero_rt**: freestanding runtime (heap, strings, stdio, C11/POSIX threads, int128, complex division) compiled by zerocc itself
- **Inline assembly** (GNU extended asm, Phases 1–3), **AddressSanitizer / UBSan** target-side traps, **stack protector**
- **Optimization levels** `-O0`…`-O3` (constant folding, DCE, copy propagation, mem2reg, CSE, GVN, LICM, branchless, strength reduction, loop unroll, auto-vectorization, small-function inlining); `-flto` cross-TU LTO/IPCP
- **__int128**, `__float128`, `_Float16` (x86-64), `_Complex`, `_Thread_local`, `_Atomic`, `_Generic`, `_Alignas`, VLAs, designated initializers, statement expressions, nested functions, computed goto, GNU vectors (`__m128`/`__m256`/`__m512`, SysV ABI & `va_arg`, AVX-512 F/BW/DQ/VL/VNNI/VPOPCNTDQ/VBMI/VBMI2/BF16/FP16)
- Full C23: `true`/`false`, `nullptr`, `constexpr`, `typeof`/`typeof_unqual`, `#embed`, `#warning`, `#error`, empty `{}` initializers, `[[attr]]` attributes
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
  --ar <cmd> <lib.a> [objs...]  Built-in GNU ar archiver
  -MMD / -MF <file> / -MT <target>   Dependency-file generation
  -dump-ir / -dump-cfg   Dump IR / control-flow graph
  --profile-opts    Print per-pass optimization timings
  -v, --verbose     Verbose output
  --version / -h, --help
```

Common gcc flags such as `-g`, `-Wall`, `-fPIC`, `-pthread`, and `-static` are accepted for build-system compatibility (noted with `-v`).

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
├─ zero_rt/                # Freestanding runtime compiled by zerocc for all ISAs (+ host dlfcn/)
├─ third_party/vendor/     # Vendored deps (musl-1.2.6, Ryū, gcc.c-torture corpus)
├─ test/                   # Regression suites
├─ tools/                  # Verification & tooling (see tools/README.md)
├─ docs/                   # OKF knowledge graph (docs/okf/), CHANGELOG, plan, coding style, archive
├─ .agents/skills/         # Agent skills
├─ AGENTS.md               # Contributor / agent workflow & verification rules
├─ LICENSE                 # MIT license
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
make test-asm           # Inline-asm gate: test/asm/*.c across -S text, JIT, raw AOT
make test-abi-interop   # Bidirectional zerocc.o <-> gcc.o external ABI interop
make test-project-diff  # cJSON / zlib / sqlite3.c compile gate at -O0/-O2
make test-driver        # Multi-TU driver, JIT/AOT + per-input -c/-S
make test-linker        # Own linker & archiver across all ISAs
make test-pe             # Windows PE/COFF native output battery
make test-macho          # macOS Mach-O 64-bit native output battery
make test-isa-qemu      # Raw-emitter QEMU gate (all ISAs; needs cross toolchains + QEMU)
make test-isa128        # Cross-ISA __int128 gate
make test-avx512        # AVX-512 EVEX encoding differential gate
make sysroot-aarch64    # Build the pinned AArch64 musl sysroot (cross GCC, producer only)
make test-neon-qemu     # NEON on QEMU with bundled musl and the built-in linker
make test-neon-qemu-gnu # Separate GNU cross-link NEON interop check
make test-release-neon  # Package, install and test NEON with an empty compiler PATH
make test-sve-qemu      # SVE execution gate (hardware predicate path, VL 128/256/512 under qemu-user)
make test-rvv-qemu      # RVV execution gate under qemu-riscv64 (VLEN 128/256/512)
make test-dlfcn-isa     # Cross-ISA dynamic loading gate (all ISAs under QEMU)
make audit-self-host    # Self-hosting compilation audit of stage-1 source TUs with zerocc -c
make test-self-host     # 3-stage self-hosting fixed-point bootstrap gate
make test-self-host-ownlink # Own-linker 3-stage self-hosting fixed-point bootstrap gate
make asan               # ASan+UBSan build of the compiler itself (run after core-pipeline changes)
```

For AArch64 hosted cross-compilation from the x86-64 Linux release, extract the separately checksummed, version-matched AArch64 sysroot and run `zerocc --target aarch64 --sysroot=/path/to/extracted/sysroot input.c -o output`. The native tarball does not carry the target sysroot. The companion uses musl `libc.a` for math and includes no `libgcc.a`.

**Rules of thumb:** `make test` builds its test binaries with host `gcc`, so it does *not* exercise zerocc's optimizer or codegen — verify parser/IR/ABI changes directly with `./build/bin/zerocc` in both AOT and JIT modes, and run `make test-opt` after any optimizer change. Never rebuild `build/bin/zerocc` while a long gate is running. See [`AGENTS.md`](AGENTS.md) and [`docs/okf/build-and-verification.md`](docs/okf/build-and-verification.md).

## Test Results

| Suite | Status |
|-------|--------|
| Main regression suite (`make test`) | ✅ Pass |
| Optimizer sweep (`make test-opt`) | ✅ Pass |
| Preprocessor differential (`make test-preproc`) | ✅ Pass |
| C23 differential (`make test-c23`) | ✅ Pass |
| Differential fuzzing (`make test-fuzz`) | ✅ Pass |
| Compile-performance budget (`make test-perf`) | ✅ Pass |
| Inline-asm gate (`make test-asm`) | ✅ Pass |
| Project-differential (`make test-project-diff`) | ✅ Pass |
| Baremetal CPU gate (`make test-baremetal`) | ✅ Pass |
| Self-hosting bootstrap (`make test-self-host*`) | ✅ Pass |
| Own linker & archiver (`make test-linker`) | ✅ Pass |
| Cross-ISA raw-emitter QEMU (`make test-isa-qemu`) | ✅ Pass |
| Cross-ISA `__int128` (`make test-isa128`) | ✅ Pass |
| AVX-512 EVEX encoding differential (`make test-avx512`) | ✅ Pass |
| Cross-ISA dynamic loading (`make test-dlfcn-isa`) | ✅ Pass |
| GCC c-torture conformance (`make test-torture`) | ✅ Pass |
| Type-tag / loop-unroll / sret verifiers | ✅ Pass |
| C11 / VLA / diagnostics / style checks | ✅ Pass |
| ASan/UBSan rebuild (`make asan`) | ✅ Pass |

Per-sprint counts live in [`docs/CHANGELOG.md`](docs/CHANGELOG.md).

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

## Documentation & Knowledge Graph (`docs/okf/`)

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
| `docs/okf/perf-measurements.md` | Measured optimizer costs & JIT-vs-GCC data |
| `docs/okf/sanitizer-roadmap.md` | Target-side sanitizer roadmap |
| `docs/CHANGELOG.md` | Full release notes |
| `docs/ZEROCC_Development_Plan.md` | Project development roadmap |
| `docs/coding_style.md` | C style & convention rules |
| `tools/README.md` | Verification & tooling suite documentation |

## Developer Tooling & Prerequisites

| Tool | Role | Tier |
|------|------|------|
| GNU Make 4.0+, GCC ≥ 13 / Clang ≥ 14 | Build `zerocc` + host test binaries | **Core** |
| Python 3.8+ | Test runners, ABI verifiers, OKF graph | **Core** |
| Git | Source control | **Core** |
| GCC 15 | Mandatory c-torture + C23 differential reference | **Differential (required)** |
| GCC 14 / 13 | Multi-version baseline probes | **Differential** |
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
tools/toolchain/setup_musl_cross.sh --arch riscv32 --ccbin riscv64-linux-gnu-gcc --extra "-march=rv32gc -mabi=ilp32" --host riscv32-linux-musl
```

All `tools/` scripts are stdlib-only, located via `find_repo_root()` (`tools/__init__.py`), and run as `python3 tools/<subdir>/<script>.py`.

## Building

ZeroCC is a single static binary linked against in-tree vendored musl (`third_party/vendor/musl/musl-1.2.6`) with zero host-libc runtime dependencies (`ldd build/bin/zerocc` → `"not a dynamic executable"`).

```bash
# One-command dev environment setup
./tools/setup_dev_env.sh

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

- Before editing, check the [in-flight snapshot](IN-FLIGHT.md) and follow the [parallel-work rules](AGENTS.md#9-working-in-parallel) and [commit conventions](AGENTS.md#7-patch-conventions-and-run-limits).
- Read [`AGENTS.md`](AGENTS.md) (build/verification rules) and [`docs/coding_style.md`](docs/coding_style.md) (layout, include order, naming `zero_cc_*` / `ZeroCC*` / `ZERO_CC_*`); run `python3 tools/verify/style_check.py`.
- Project headers are included relative to the include roots (`-Isrc -Iinclude`), e.g. `#include "zero_cc/core/core.h"` — no `../` or bare-sibling project includes.
- Consult the OKF graph (`docs/okf/index.md`) before scanning `docs/`. After a feature or fix, update the relevant OKF page and run:
  ```bash
  python3 tools/okf/okf.py update <page.md> --log "..."
  python3 tools/okf/okf.py lint && python3 tools/okf/okf.py index
  ```
- Work lands in numbered sprints with a `docs/CHANGELOG.md` entry each.

## Support Matrix

| Target ISA | Status | How Verified | Notes |
|------------|--------|--------------|-------|
| **x86-64 (Linux)** | **Verified (Alpha)** | GCC `c-torture` (`make test-torture`, 3,811 PASS of 3,940; `EXPECTED-REJECT: 4`, no `MISCOMPILE`/`REJECT` category), `make test-opt`, `make test-abi-interop` (16/16), `make test-self-host`, `make test-sysroot`, `make test-no-toolchain` | Static ELF (`ET_EXEC` / static-PIE) via own linker + bundled musl sysroot; system linker fallback for `-shared` / dynamic glibc |
| **AArch64 (Linux)** | **Experimental** | `make test-isa-qemu` (16/16), `make test-isa128`, `make test-dlfcn-isa`, `make test-linker`, `make test-no-toolchain` (3/3 under QEMU) | Cross-ISA `c-torture` not yet run |
| **RISC-V 64 (Linux)** | **Experimental** | `make test-isa-qemu` (16/16), `make test-isa128`, `make test-dlfcn-isa`, `make test-linker`, `make test-no-toolchain` (3/3 under QEMU) | Cross-ISA `c-torture` not yet run |
| **AArch32 (Linux)** | **Experimental** | `make test-isa-qemu` (16/16), `make test-dlfcn-isa`, `make test-linker` | `no-toolchain` musl link blocked on `R_ARM_TLS_GOTDESC` (task 7.11) |
| **RISC-V 32 (Linux)** | **Experimental** | `make test-isa-qemu` (16/16), `make test-dlfcn-isa`, `make test-linker` | `no-toolchain` `multi_tu` passes; `hello_stdio` (`%.2f` binary128) hits `SIGILL` in `soft_quad.o` |
| **Windows PE/COFF & macOS Mach-O** | **Experimental** | `make test-pe`, `make test-macho` | Dedicated writers; not in ZeroCC's generic linker |

## Known Limitations (summary)

- **Shared-library output (ELF)**: ZeroCC's own ELF linker produces static `ET_EXEC` only; no ELF `ET_DYN` / shared-library linking at link time (PE `.dll` and Mach-O `.dylib` writers exist, and runtime `dlopen` works via `dynlink.c`).
- **Linker script grammar subset**: `MEMORY` regions (`ORIGIN`/`LENGTH`), `ENTRY`, recursive arithmetic expressions, `PROVIDE`/`PROVIDE_HIDDEN`, `SECTIONS` placement with `>`/`AT>`/`(NOLOAD)`/`ALIGN`/`SUBALIGN`, and boundary symbols; no GNU `ld` `PHDRS`, overlays, input-section sorting, or wildcards.
- **zero_rt surface**: freestanding runtime only; heavyweight POSIX APIs (signals, locale, BSD sockets, robust thread attributes) require host musl libc.
- **Non-SSA linear IR**: flat `Instr` array with a lazy, versioned CFG/dominator tree — not a global SSA form. SCCP (Sprint 237) and PRE (Sprint 226) are implemented, but full SSA-dependent global transformations are not. Conservative inlining/unrolling filters apply.

## Future Roadmap

Tracked in [`docs/ZEROCC_Development_Plan.md`](docs/ZEROCC_Development_Plan.md): tail-call refinements, SROA, extended `zmm16–zmm31` register allocation, `<arm_neon.h>`/RVV intrinsic parity and the remaining SVE builtins, and the standalone GPU compiler repository (`zero_gpu`, PTX & SPIR-V).

## Self-Hosting

ZeroCC is fully self-hosting and reproducible:
- `zero_rt` is compiled **by zerocc itself** across target ISAs, archived with `zerocc --ar`, and `--zerocc-link` produces static executables with no host libc.
- ZeroCC audits the stage-1 translation units in `src/` (`make audit-self-host`), builds `zerocc-stage1`, and compiles `zerocc-stage2` with Stage 1 == Stage 2 **100% bit-for-bit identical** (`make test-self-host`).
- ZeroCC's own static linker links all compiler objects + libc into a standalone static binary, **100% bit-for-bit identical fixed point** (`make test-self-host-ownlink`).

## License

ZeroCC is released under the MIT License. See the `LICENSE` file for details.

## Acknowledgements

The `gcc.c-torture` conformance corpus is vendored from `gcc-mirror`, the host static toolchain vendors `musl-1.2.6`, and float formatting in `zero_rt` uses the vendored Ryū algorithm.
