---
type: Architecture
title: Target Model (ISA profile and environment)
description: The two choices behind every ZeroCC target, what each target flag does today, what errors and what compiles, and which Joint 15 slice changes each.
resource: backend/target-model
tags: [targets, cortex-m, baremetal, soft-float, flags, cross-compile]
timestamp: 2027-01-02T11:41:37Z
generated: claude-agent
verified: unverified
status: active
---

# Target model

A ZeroCC target is two independent choices. Keep them separate.

1. **ISA profile**: which instructions and registers exist.
2. **Environment**: what is underneath the program (Linux, or nothing).

Today neither is recorded in one place. The ISA is picked from `--target`, Thumb
is a separate flag, and "bare metal" is a boolean set by several unrelated
options. Joint 15 (`docs/joint_hardening_plan.md`) puts both behind one shared
table. Rows marked **planned** below do not work yet.

Facts here were checked on `8820632c`, the triple rows on Sprint 1549, by building small programs and reading the
output, or by reading the driver. Nothing on this page was run on Cortex-M
hardware or a Cortex-M emulator.

## Axis 1: ISA profile

| Profile | How you ask today | What you get today | Planned |
|---|---|---|---|
| x86-64, AArch64, RV64GC | `--target` | Hard float | 15a (first part landed) |
| ARMv7-A (`aarch32`) | `--target aarch32` | A32, hard float (VFP) | 15a |
| RV32GC (`ilp32d`) | `--target riscv32` | Hard float | 15a |
| RV32 without F/D (`ilp32`) | `-march=rv32imac`, `-mabi=ilp32` | Integer code; partial soft float with `-c`/`-S` (1559) and in links against a soft musl (1579), else an error on FP use | rest of 15d |
| RV32I without M | `-march=rv32i` | Multiply and divide call libgcc-named helpers (1625); the link must provide an RV32I build of them | 15f |
| Cortex-M7, M4, M3 | `-mthumb`, or a triple naming `thumb`, `cortex-m`, `armv7-m`, `armv7e-m` | Thumb-2. Double-precision VFP, or soft float with `-c`/`-S` (1592, 1598) on cores without it | rest of 15e |
| Cortex-M0, M0+, M1 (ARMv6-M) | `-mcpu=cortex-m0`, `m0plus`, `m1`, or an `armv6-m`/`thumbv6m` name | Bare-metal soft float: objects (1640) and integer programs linked by zerocc (1660); `-S`, PIC and hard float are errors. `-mthumb` or a `cortex-m` triple without a core name still gets Thumb-2 | rest of 15g |

Cortex-M cores are not a separate ISA backend. They are constraint profiles on
the Thumb side of `isa/aarch32`: one table row per core saying which
instructions, registers and float support exist (**planned**, 15a onwards).
Single-precision hardware float on Cortex-M4 is not planned.

All ARM outputs predefine `__ARM_ARCH_7A__`, including Cortex-M requests, and no
target predefines `__SOFTFP__`, `__ARM_FP` or `__riscv_flen`.

Since Sprint 1550 `isa/target_traits.h` holds the float facts per ISA
(`hard_float`, `vfp_arg_bank`, `system_cc_float_flag`, object `elf_flags`).
Every row is hard float and no flag changes them yet. The AArch32 ABI sites
that exist only for the VFP argument variant ask `zc_vfp_arg_abi` (Sprint
1551). Where an FP value itself lives, lowering and the emitters still assume
hard float.

## Requests without an FPU (Sprint 1554)

Except for the RV32 and ARM cases below, these requests compile integer code with no FP
instruction and stop with an error on the first function that needs FP
registers. Where a row below says a flag is ignored or warns, this section
replaces it.

- RISC-V: `-march` without D (`rv32imac`, `rv64imac`), or `-mabi` not ending
  in `d` (`ilp32`, `lp64`, `ilp32f`).
- ARM: `-mfloat-abi=soft`, `-msoft-float`, `-mfpu=none` or a single-precision
  `-mfpu=...-sp-...`, `+nofp`, Cortex-M3, M4, M33 and M35P, `-march=armv7-m`,
  or a matching triple. M4 has a single-precision FPU and ZeroCC computes in
  double. On ARM, vector types also use FP registers and are refused.
- ARMv6-M and ARMv8-M Baseline (`cortex-m0`, `m0plus`, `m1`, `m23`,
  `thumbv6m`) get ARMv6-M code for freestanding objects (Sprint 1640).
  `-S`, PIC, linking, hosted targets and hard float are errors. `-g` works
  since Sprint 1648: under `gdb-multiarch` and `qemu-arm`, breakpoints and
  locals read correctly. A backtrace does not reach the caller, because the
  object has no `.debug_frame` and GDB cannot read the expanded prologue. Packed
  and `#pragma pack` structs work since Sprint 1646: once a translation unit
  declares one, each halfword or word load and store checks the address and
  goes byte by byte when it is misaligned. An aligned one stays a single
  access, so volatile registers keep their width. `float` and `double` are soft float
  (Sprint 1644), with the limits in the ARM soft float section below; the
  `__aeabi` helpers come from the same `libgcc.a`. Divide, modulo,
  long multiply and 64-bit divide and shifts call the libgcc/AEABI helpers
  (Sprint 1641), so the link needs the `thumb/v6-m` `libgcc.a`; as with GCC
  freestanding, it must also supply `memcpy`/`memset`
  `zero_rt_baremetal_v6m.a` (Sprint 1643) has startup, UART, OS layer, exit,
  errno, string and heap; there is no M0 float math, stdio, int128 or atomics build.
  Its heap lock is a plain flag, safe against interrupts on one core, not
  against preemptive threads. Since Sprint 1649, `make test-armv6m-boot` boots it on QEMU's
  `micro:bit` machine with a test vector table and linker script, prints through
  semihosting and exits with a status. `zero_rt` ships neither a vector table
  nor a linker script, and nothing has run on a board.
  Since Sprint 1660 zerocc also links an M0 image itself: its linker writes the
  vector table, flash at `0x08000000` and RAM at `0x20000000`, and the runtime
  archive supplies the integer helpers. A program that needs a floating-point
  helper does not link yet. Such an image is over 100 KB because the whole
  archive goes in. `make test-armv6m-link` compares five optimization levels
  with the host under QEMU user mode, reloading the image from flash addresses. Atomic loads, stores and barriers work;
  read-modify-write needs exclusives that ARMv6-M lacks and is an error.
  ZeroCC ignores an `aligned(1)` typedef on every target (GCC lowers the
  alignment), so a misaligned pointer of such a type faults on M0 unless the
  unit also declares a packed struct. Checked by `make test-armv6m-exec` under QEMU
  user mode, not on a board.

Any M-profile request builds Thumb without `-mthumb`, and `-marm` with one is
an error (Sprint 1555).

Not covered: Cortex-M7, M55, M85, `armv7e-m`/`thumbv7em` and plain `-mthumb`
are assumed to have a double-precision FPU. `-mfloat-abi=softfp` is refused on the first function that uses floating point
(Sprint 1588): it passes FP values in integer registers, and ZeroCC generates
only the hard-float convention. Before 1588 it silently produced hard-float
code.
Linking is not checked: the runtime and libc archives are built hard float, so
the guarantee covers your own objects (`-c`, `-S`), not a linked image.
`-march=rv32i` (no `M` or `G`) makes every multiply, divide and remainder a call
to `__mulsi3`, `__muldi3` (high halves), `__divsi3`, `__udivsi3`, `__modsi3` or
`__umodsi3`, in both `-c` and `-S`. ZeroCC ships no build of these. A 64-bit
overflow-checked multiply is refused. `make test-soft-float` scans the
outputs.

## ARM and Thumb soft float (Sprints 1592 and 1598)

With `-c` or `-S`, an ARM request without an FPU (other than
`-mfloat-abi=softfp`) accepts `float` and `double`: arithmetic, comparisons,
conversions, locals, globals, memory, and since 1598 parameters, return values
and calls, including variadic and indirect calls. The `s` registers become
words in the frame and each VFP instruction becomes integer code plus an
`__aeabi` helper call. Calls follow the base AAPCS (no VFP argument registers,
no homogeneous-aggregate rule). Objects carry the soft-float `e_flags` bit.

Refused with an error: `_Complex` or vector values (of any element type) as a
parameter, return value or argument; `_Float16` and `__bf16` passed or returned
by value; floating arguments of nested functions; `_Alignas` above 16 in a
function using floating point; and any VFP instruction the expansion does not
know. Linking is still refused. The caller of `ld` supplies the `__aeabi`
helpers.

`make test-soft-float` and the CI ILP32 job compare such programs with GCC
(hard float inside functions, `softfp` across calls) under `qemu-arm`, after `tools/check_thumb_softfp.sh` finds no VFP instruction or
hard-float mark in each object. The QEMU core is A-profile, which would also
run a stray VFP instruction, so the scan is the guard. For Cortex-M0,
`make test-armv6m-exec` also runs float and double arithmetic, comparisons,
conversions and mixed GCC calls under `qemu-arm -cpu cortex-m0`. **Nothing here
has run on Cortex-M hardware or a system emulator.** Since Sprint 1645 the
hosted CI ILP32 job runs `make test-armv6m-lower` and `make test-armv6m-exec`.

## RV32 soft float (Sprints 1559 and 1561)

With `-c` or `-S`, an RV32 request without F/D accepts `float` and `double`:
arithmetic, comparisons, conversions, locals, globals, memory, variadic
arguments and, since 1561, parameters, return values and calls. Each FP
instruction becomes integer code plus a call to a libgcc-named helper. Calls
follow the `ilp32` convention (no FP argument registers, no FP record rules).
The object says soft float in `e_flags`.

Still refused, with an error naming the reason:

- returning `long double _Complex` on a `-elf` triple, where `long double` is
  `double`;
- a nested function with a floating signature (its trampoline);
- `_Float16` conversions, whose helpers take FP values the expansion cannot
  pass yet, and other types the expansion does not know;
- a function using floating point whose locals leave no room for the FP slots
  below the 2 KB addressing limit (roughly 1.6 KB of locals);
- `_Alignas` above 16 in such a function;
- linking without a soft libc: ZeroCC vendors none, so a program that needs FP
  is refused unless `ZC_RV32_MUSL` names one (below).

### Linking (Sprint 1579)

Set `ZC_RV32_MUSL` to an `ilp32` (soft float) static musl prefix with
`lib/crt1.o` and `lib/libc.a`. A soft request then compiles and links with
ZeroCC's own linker against that musl and
`zero_rt_riscv32_soft_support.a` (atomics, `__int128`, soft float and quad
helpers). Objects from GCC `-mabi=ilp32` link in both directions. Not covered:

- `_Float16` and `__bf16` (the soft runtime leaves those helpers out);
- sanitizers, `-shared`, `--sysroot`, linker scripts and bare metal.

Sprint 1582 added float and double conversion to and from `long double`, which
makes musl's `<math.h>` usable. Sprint 1589 removed the frame-size limit: a
slot beyond the 12-bit offset range is reached through a borrowed register,
whose value waits in a word reserved between the s-register save area and the
locals.

No test in CI links a soft program, because CI has no soft musl. The driver
tests cover the refusals and the object's `e_flags`.

`long double` is treated as `double` on RV32, which is not what GCC's `ilp32`
does (16-byte quad). That predates soft float.

To use the output, link it with `ilp32` soft-float helpers and libraries, for
example GCC's. Inline assembly that names FP instructions is not meant to work
on a soft request. `make test-soft-float` runs such programs under QEMU with F
and D off.

## Axis 2: environment

| | Linux | Bare metal |
|---|---|---|
| Underneath | Kernel and syscalls | No OS |
| C library | musl or the selected sysroot's libc | `zero_rt_baremetal*.a` (no musl) |
| Startup | libc `crt1.o` | `zero_rt/baremetal/startup.c` (`Reset_Handler`, `.data` copy, `.bss` clear) |
| I/O | syscalls | MMIO UART, or semihosting |
| Layout | hosted ELF | `-T` script, or the built-in default map |

The four bare-metal archives (x86-64, RV32, ARM, Thumb) provide `sqrt`,
`sqrtf`, `fma` and `fmaf`, rounding to nearest, with no `errno` or `fenv`.
Other `libm` functions are not provided. `make test-soft-math` checks them
against the host bit for bit.

Cortex-M is always bare metal. ARMv7-A, AArch64 and RISC-V can be either.

### What selects bare metal today

| Option | Macros (`__BAREMETAL__`, `__STDC_HOSTED__=0`) | Bare-metal runtime and startup | Bare-metal link and layout |
|---|---|---|---|
| `--baremetal` | yes | yes | yes |
| `--semihosting` | yes, plus `__SEMIHOSTING__` | yes | yes |
| `-T` script with `MEMORY` or an `ENTRY` other than `main`/`_start` | yes | yes | yes |
| `-ffreestanding` | no (`__STDC_HOSTED__=0` only) | no | no, stays Linux |
| `-ffreestanding` with a Cortex-M core | yes | yes | as the core supports |
| triple with `-none-`, `-elf`, `-eabi`, `-baremetal` (and not `linux`) | yes | yes | yes (since 1549) |

Since Sprint 1659 `-eabi` is one of those strings, so `arm-eabi` is bare metal.

Since Sprint 1656 `-ffreestanding` on a Linux target keeps `__linux__`,
`__unix__`, the Linux runtime and the Linux link, as GCC does.

The runtime and startup archives exist for x86-64, ARMv7-A, Thumb and RV32.
`make` builds none for AArch64 or RV64. Since Sprint 1659 such a link is an
error unless the inputs provide `Reset_Handler` or `_start`, or `-nostdlib` is
given.

## Flags

| Flag | Does today | Planned |
|---|---|---|
| `--target` | Substring match picks the ISA; also sets PE, Mach-O, Thumb and bare-metal bits. An unknown name **warns and builds x86-64** | 15a: resolves a profile and an environment |
| `-mthumb` / `-marm` | Thumb or A32 encoding only | |
| `-march=` | Read only for `+sve`, `+sve2`, RISC-V `v` and `zvfhmin`. Everything else in it is silently ignored | 15b reads F, D, M and the ARM architecture |
| `-mabi=` | `ms`, `win64`, `sysv` work. Others (`ilp32`, `aapcs`) warn "ignoring" | 15b |
| `-mfloat-abi=`, `-mcpu=`, `-mfpu=`, `-msoft-float` | Warn "ignoring". The output stays hard float | 15b error, 15d/15e honor them |
| `--baremetal`, `--semihosting`, `-ffreestanding`, `-T` | See the table above | 15h |
| `-nostdlib`, `-nodefaultlibs` | No automatic `zero_rt` archive | |
| `-m32` | Error | |

## Errors and silent acceptance

Errors today: `-m32`; a missing cross sysroot when a Linux link needs one.

Accepted but **not what was asked** (check the output, not the exit status):

- Any FPU-less request (RV32 without F/D, Cortex-M) still emits FPU instructions.

Slice 15b turns the first two into errors until code generation exists.

## Building a bare-metal image today

Use a board triple or `--baremetal`, for example
`zerocc --target thumbv7m-none-eabi app.c -o app.elf`. This links the
startup code, the Thumb runtime and a vector table at `0x08000000` with RAM at
`0x20000000`. It is **not verified to run on any Cortex-M**: the code uses
double-precision VFP, no FPU enable was found in the startup code, and the
Thumb runtime has no soft-float routines. `make test-baremetal` checks the image
statically.

## See also

[isa-backends](./isa-backends.md), [own-linker](./own-linker.md) (scripts,
vector table), [zero-rt](./zero-rt.md) (runtime archives).
