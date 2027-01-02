# ZeroCC

ZeroCC is an embeddable C99/C11/C23 compiler with GNU extensions. C source
lowers to a flat, <!-- zc-ir-count:intro:start -->546-opcode<!-- zc-ir-count:intro:end -->
IR, which is optimized, register-allocated, and emitted as JIT machine code,
assembly, or an object file. Its own linker and `zero_rt` runtime can also
produce static and bare-metal executables without a host libc.

The five Linux target configurations are `x86-64`, `aarch64`, `aarch32`,
`riscv64`, and `riscv32`, plus bare-metal Cortex-M profiles. Windows
PE/COFF and macOS Mach-O writers are experimental; see the
[support matrix](#support-matrix) for what evidence backs each target.

> **Pre-1.0:** ZeroCC is not yet a drop-in GCC replacement. The first Alpha
> target is native x86-64 Linux with the bundled musl sysroot and static
> linking. Pin a commit or release and its matching sysroot, and rerun your
> tests when upgrading: the CLI, library API, and IR formats can still change.

## What it does

- **Compile and run:** JIT execution (`--run`, the default), assembly (`-S`),
  objects (`-c`), executables (`-o`), preprocessing (`-E`), and multi-TU
  builds with optional cross-TU LTO (`-flto`).
- **Optimize:** `-O0` through `-O3`, including mem2reg, LICM, CSE/GVN, loop
  transforms, inlining, auto-vectorization, and SLP where the target and
  program shape admit them.
- **Link without a host toolchain:** the built-in ELF linker and archiver
  produce static executables, static PIEs, shared libraries, and bare-metal
  images against `zero_rt`, ZeroCC's freestanding runtime. ELF PIC/PIE and
  `-shared` use one address-materialization classification across the
  optimizer and both emitters.
- **Cover the awkward corners:** `__int128`, `__float128`, `_Float16`,
  `_Complex`, atomics, thread-local storage, VLAs, GNU vectors and inline
  assembly, nested functions, sanitizer traps, and soft-float paths for
  targets without an FPU, including Cortex-M profiles. Coverage is
  target-specific; the detailed docs below say where each path stops.
- **Accept textual IR:** the versioned [`.zir` format](docs/ir_text_format.md)
  has a loader, verifier, and a Python builder generated from the hosted
  opcode registry.
- **Self-host:** ZeroCC compiles itself to a bit-identical fixed point,
  including a bootstrap linked by its own linker.

## Quick start

```bash
make -j$(nproc)                         # build build/bin/zerocc and runtimes
make test                               # regression suite

./build/bin/zerocc prog.c               # JIT-run (default)
./build/bin/zerocc prog.c -o prog       # executable via the system linker
./build/bin/zerocc prog.c -S            # assembly
./build/bin/zerocc prog.c -c -o prog.o  # object file
./build/bin/zerocc prog.c --zerocc-link -o prog  # own linker + zero_rt
./build/bin/zerocc --help               # full CLI
```

For a native Linux C project, the opt-in
[CMake toolchain](tools/toolchain/zerocc.cmake) maps CMake's C99, C11, and
C23 settings to ZeroCC; see the
[build guide](docs/okf/build-and-verification.md#opt-in-native-cmake-toolchain-sprint-703)
for the exact invocation and its limits. To embed the compiler instead,
compile the `src/zero_cc/` sources with your own `main` against the headers
in `include/`; there is no prebuilt compiler archive.

## Support matrix

<!-- zc-backend-support:start -->
The checks below describe coverage, not pass results for this revision. A skipped check is not a pass. Cross execution under QEMU is not execution on a native OS or device.

| Target | ABI | Tier | Checks | Notes |
| :--- | :--- | :--- | :--- | :--- |
| **x86-64 (Linux)** | SysV AMD64 | **Verified (Alpha)** | Execution: `make test-torture`; Execution: `make test-opt`; Execution: `make test-abi-interop`; Execution: `make test-self-host`; Execution: `make test-sysroot`; Execution: `make test-no-toolchain` | Bundled musl and static ELF (`ET_EXEC` / static PIE) via own linker; own-linker `ET_DYN` for `-shared`. System linker for dynamic glibc. |
| **AArch64 (Linux)** | AAPCS64 | **Experimental** | Execution: `make test-isa-qemu`; Execution: `make test-isa128`; Execution: `make test-no-toolchain` | Static ELF64 via own linker; PIC/`-shared` via system linker. |
| **RISC-V 64 (Linux)** | LP64D | **Experimental** | Execution: `make test-isa-qemu`; Execution: `make test-isa128`; Execution: `make test-no-toolchain`; Execution: `make test-backend-capability` | Static ELF64 via own linker; PIC/`-shared` via system linker. Scalable RVV paths (mixed-width, splats, reductions) run under QEMU. |
| **AArch32 (Linux)** | AAPCS-VFP | **Experimental** | Execution: `make test-isa-qemu` | Static ELF32; PIC/`-shared` via system linker (own-linker `-shared` refuses). The AArch32 [GCC ABI interop fixtures](test/abi_interop/aarch32/README.md) describe core-register and VFP coverage. |
| **RISC-V 32 (Linux)** | ILP32 | **Experimental** | Execution: `make test-isa-qemu` | Static ELF32; PIC/`-shared` via system linker; see [cross-target verification](docs/okf/build-and-verification.md). |
| **Windows PE/COFF (x86-64)** | Microsoft x64 | **Experimental** | Structural: `make test-pe` | Dedicated writer. Structural checks plus the Sprint 917 native Win64 unwind test on `windows-2025`; wider native execution not established. |
| **macOS Mach-O (x86-64)** | Darwin x86-64 | **Experimental** | Structural: `make test-macho` | Dedicated writer. Structural checks; native macOS CI smoke landed (Sprint 1608) but its run is not yet observed. |
| **macOS Mach-O (arm64)** | Darwin arm64 | **Experimental** | Structural: `make test-macho` | Dedicated writer. Structural checks; native arm64 execution unproven (needs ad-hoc signing and 16K segments). |
<!-- zc-backend-support:end -->

Evidence labels matter. QEMU and foreign-loader runs are not native
execution, and a structural output check is not a run at all. The
[Windows](docs/windows.md) and [Darwin](docs/darwin.md) plans record exactly
which native CI evidence exists and which claims remain structural.

## Verification

Start with `make test` and `make test-driver`. Optimizer or codegen changes
also need `make test-opt`, because `make test` builds its test binaries with
the host compiler. The full gate catalogue — differential, cross-ISA,
sanitizer, PIC, output-format, smoke, and self-host gates, with their
prerequisites — is in the
[build and verification guide](docs/okf/build-and-verification.md), and
[`AGENTS.md`](AGENTS.md) maps each change class to its required gates.

Two generated snapshots live here so they cannot drift silently:

- Native regression ledger: <!-- zc-native-result:start -->472/472 passed; local native run at `dc7ece19e396` ([evidence](docs/results/native/dc7ece19e39613befceed65cce27d538b593348e/run.json))<!-- zc-native-result:end -->.
  This is a pinned snapshot, not a claim about the current revision.
- IR opcode registry: <!-- zc-ir-count:registry:start -->546 frozen opcode names and operand signatures; 68 hosted (59 producer, 9 loader-internal)<!-- zc-ir-count:registry:end -->.

Per-sprint results are in the [changelog](docs/CHANGELOG.md); hosted gate
definitions are in [`.github/workflows/`](.github/workflows/).

## Documentation

| Start here | For |
| --- | --- |
| [Architecture map](docs/ARCHITECTURE.md) | Pipeline, source layout, IR invariants, gate map |
| [OKF knowledge graph](docs/okf/index.md) | The detailed design record, by subsystem |
| [Development plan](docs/development_plan.md) | Current board, roadmap, standing decisions |
| [Joint-hardening plan](docs/joint_hardening_plan.md) | Boundary contracts and their sequencing |
| [Windows](docs/windows.md) / [Darwin](docs/darwin.md) | Target plans and evidence bars |
| [zero_rt plan](docs/zero-rt-plan.md) | Freestanding runtime scope |
| [Textual IR](docs/ir_text_format.md) | `.zir` format, loader, and verifier contract |
| [Tools](tools/README.md) | Verification and tooling inventory |
| [Changelog](docs/CHANGELOG.md) | Per-sprint changes and results |

## Contributing

Outside contributions come in as pull requests. Read
[CONTRIBUTING.md](CONTRIBUTING.md) first: it covers the Apache-2.0 OR MIT
confirmation every PR needs, sprint numbers assigned at merge, gates by
change class, and maintainer signoff for IR/ABI changes. Check the
[in-flight claims](IN-FLIGHT.md) before starting so your change does not
collide with claimed work.

To report a compiler bug, include the version and commit, host and target,
the exact command and smallest reproducing source, expected versus actual
output with exit status, and the equivalent GCC result if one is available.

## License

ZeroCC is dual-licensed under either the
[Apache License, Version 2.0](LICENSE-APACHE) or the
[MIT License](LICENSE-MIT) (`Apache-2.0 OR MIT`), at your option. See
[LICENSE](LICENSE) for details.

The vendored `gcc.c-torture` corpus comes from `gcc-mirror`, the host static
toolchain vendors musl 1.2.6, and float formatting in `zero_rt` uses the
vendored Ryū algorithm.
