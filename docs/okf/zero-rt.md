---
type: Concept
title: zero_rt, ZeroCC Freestanding Runtime
description: Freestanding Linux and bare-metal archives, compiler helper ABIs, entry routing, and how the bundled musl runtime differs.
resource: zero-rt
tags: [zero-rt, runtime, freestanding, heap, stdio, ryu, zero-cc-link, phase-0]
timestamp: 2027-01-02T11:41:37Z
generated: antigravity-agent
verified: engineering-lead
status: active
---

# zero_rt: ZeroCC Freestanding Runtime

`zero_rt` provides heap, string, stdio, startup and compiler helper code without requiring system libc for supported programs. Historical work started on Linux x86-64 (Sprint 49) and added AArch64 and RV64 (55), RV32 (145) and AArch32 (185) archives. The current build compiles the runtime with `zerocc` and archives it with `zerocc --ar`. A runtime archive, a bundled sysroot, and a verified packaged target are three distinct things. The phasing plan and what has not landed (a Windows/macOS OS layer) are in [`docs/zero-rt-plan.md`](../zero-rt-plan.md), refreshed Sprint 1565; this page is the detailed current-behavior record.

| Link path | Who provides startup, libc functions and math? |
| --- | --- |
| Own linker without a sysroot | The full target `zero_rt` archive provides supported libc-like routines and helpers; the own linker supplies the hosted start stub. There is no general libm here. |
| Own linker with a bundled or explicit musl sysroot | Musl provides startup and libc, including math in `libc.a`; `libm.a` is an empty compatibility archive in the verified packages. The sysroot's slim `libzerort.a` supplies compiler helpers, not a second allocator or stdio. |
| System linker or host/JIT | The selected libc supplies hosted stdio, threading and other libc services. The host compiler can link its runtime helper objects, and the system-link driver may append a target `zero_rt` archive as fallback. For x86-64 ELF `-shared` links (Joint 10 Stage 2, Sprint 1513), the driver links **only** `build/lib/zero_rt_pic.a` (the 6 compiler-support modules `int128`, `soft_float`, `soft_quad`, `soft_decimal`, `complex`, `atomic`, compiled with `-fPIC -fvisibility=hidden`) and never full `zero_rt.a` — so ZeroCC-built `.so` libraries never interpose or shadow host libc `malloc`/`free`/`errno`/`stdio` and never leak `zc_*` helpers into `.dynsym`. `build/lib/libzero_rt.so` provides the same 6-module compiler-support helper set as a standalone shared library with zero `DT_TEXTREL`. This is not a freestanding-runtime test. |
| Bare metal | The selected BSP/startup and bare-metal runtime supply the I/O and memory boundary. No Linux syscalls or musl are required by the BSP path. |

Sprint 910: the full allocator rejects requests that would overlap the size field's free flag after rounding or cannot leave room for a block header. The check runs before `malloc` or nonzero `realloc` takes the heap lock. `calloc` also rejects multiplication overflow. Arena address addition and total growth are checked, and failed `realloc` does not change the original block. Bundled musl does not use this allocator. `make test-driver` verifies both runtime providers.


Sprint 911: the slim x86-64 `libzerort.a` includes `soft_quad.o` and `soft_decimal.o` from the same build's full archive. Packaging fails if either is missing. The installed-package check verifies helper symbols and executes nonconstant binary128 and Decimal32/64/128 operations at `-O0` through `-O3` with no compiler on `PATH`. This does not change any arithmetic, musl's libc role, or the helper sets on other ISAs.

Sprint 912: x86-64 bundled static AOT can use `-fsanitize=address` for the existing stack/global checks. The slim archive gets `asan_musl.o`, an uninstrumented build of the libc-backed source already used by JIT, rather than freestanding `asan.o` and `os.o`. It resolves `mmap`, `write` and `_exit` from musl. Startup, allocation, normal exit and atexit registration stay with musl. Installed checks run at `-O0` through `-O3` with an empty `PATH`: clean stack/globals and FP args, musl entry and atexit, and exact stack/global reports from separate negative fixtures. No instrumentation change, new heap/use-after-free coverage, other target ISA, or host libasan requirement.

Sprint 913: the same native bundled AOT mode selects the heap wrapper only when linking with `-fsanitize=address`. Compile separately built instrumented objects with the bundled sysroot and the same flag. The wrapper delegates storage to pinned musl, keeps requested size and alignment, adds left/right redzones, and leaves the original allocation intact on failed `realloc`. It passes untracked libc pointers to musl's private free, realloc and size-query entry points. The range checker visits each shadow byte touched by an instrumented operation. Normal unsanitized linking does not select the wrapper. Detection still applies only to instrumented accesses reaching poisoned redzones; it does not inspect operations inside ordinary musl code or detect accesses beyond the finite guards. Free clears shadow for the allocation in this slice; no use-after-free, leaks, other ISA or new intercepted memory routines.

Sprint 914: free and successful moving realloc poison tracked storage while it is held in a FIFO quarantine (up to 64 blocks or 1 MiB of musl allocation requests, whichever limit comes first). Oversized blocks bypass the quarantine. The runtime clears shadow before releasing storage to musl and can drain the quarantine if an allocation fails. Instrumented reads and writes can report `heap-use-after-free` only while the block is quarantined; after eviction or reuse, stale pointers are not distinguished from valid pointers by address alone. No leak checking, new allocator entry points, or change to uninstrumented links.



Sprint 925: package-neon CI stages the native sysroot with `make sysroot-x86_64 SYSROOT_CC="gcc -static"` so Make builds `asan_musl.o` before the staging script checks for it. The AArch64 artifact still uses its separate existing build path.

Sprint 909 separates the existing hashed lock pool and the new wide atomic entry points into `atomic.o`; pulling wide atomics no longer pulls the numeric helpers in `complex.o`. Every relevant JIT, full and slim runtime has the same lock-pool design, and all accesses to one object must use the same runtime instance. Both endpoints of a wide operation use sequentially consistent fences, and acquire/release on the shared bucket serializes all byte copies. Failed compare-exchange writes every observed byte to `expected`; success leaves `expected` untouched. Weak compare-exchange may be implemented as strong. These widths are never lock-free. The installed x86-64 native and AArch64 companion tests run GNU and C11 struct/vector cases with four contending threads, using no toolchain on `PATH`. Hosted interoperability with a separate libatomic lock pool, independent DSO instances, or other native runtimes is not supported.


Sprint 1462: the public `mmap`, `munmap`, `mprotect` and `lseek` in `linux/os.c` use `size_t` lengths and 64-bit `off_t` offsets, as the built-in headers declare them. On AArch32 and RV32, `mmap` passes a page offset to `mmap2` and rejects unaligned offsets, and `lseek` uses `_llseek`. `test/isa_qemu/242_rt_mmap_offset.c` covers all of them.

Sprint 1524: `linux/os.c` also provides `ftruncate` and `truncate` (`ftruncate64`/`truncate64` on ARM with an even register pair, a plain lo/hi pair on RV32). Like the other calls here they return the raw `-errno`. Gate: `tools/verify/zero_rt_truncate.py`.

## Layout (`zero_rt/`)

- `rt_os.h` — OS-boundary declarations. Syscalls go through the `__zerocc_syscall(...)` IR builtin (`OP_SYSCALL`, see [ir-and-regalloc.md](./ir-and-regalloc.md) and [isa-backends.md](./isa-backends.md)), which is implemented across all **5 target ISAs** (`x86_64` `syscall`, `aarch64` `svc #0`, `aarch32` `swi #0`, `riscv64`/`riscv32` `ecall`) in both raw machine-code and GAS `.s` assembly emitters (Sprint 89), not inline asm.
- `linux/os.c` — syscall implementations: `read`, `write`, `brk`, `getpid`, `exit_group`.
- `baremetal/startup.c` — freestanding microcontroller startup crt0: weak `Reset_Handler` and `_start` copying initialized `.data` from Flash LMA (`_sidata`) to RAM VMA (`_sdata`..`_edata`), zeroing `.bss` (`_sbss`..`_ebss`), invoking `main(0, 0)`, and calling `exit(ret)`.
- `baremetal/uart.h` & `baremetal/uart.c` — MMIO UART driver supporting 16550 (`0x10000000` on RISC-V), ARM PL011 (`0x09000000` on ARM/AArch32), and in-memory trace ring buffer (`g_baremetal_uart_buf`).
- `baremetal/os.c` — freestanding OS layer routing `zeroc_rt_write` to UART, `zeroc_rt_read` to UART input, bump-pointer `zeroc_rt_brk` between `_ebss` and `_stack_top - guard`, and recording `g_baremetal_exit_code` on CPU halt.
- `core/heap.c` — `malloc`/`free`/`calloc`/`realloc` on a `brk`-backed first-fit allocator, plus the `-fsanitize=leak` atexit report (Sprint 169): `zeroc_rt_leak_report_set`/`zeroc_rt_leak_ignore` walk the arena at exit, report live blocks to fd 2 (stdio-free), and request exit code 23; the report is enabled by the `zeroc_leak_main_wrapper` entry (see `exit.c` below). Under `__BAREMETAL__`, `rt_arena_init` falls back to smaller arenas down to 4096 bytes when RAM is constrained.
- `core/string.c` — Accelerated string & memory primitives (Sprint 221):
  - `memcpy`: 8-byte aligned preheader alignment, 32-byte unrolled 64-bit word loop, 8-byte word step, scalar remainder. On x86-64 and AArch64, leverages hardware unaligned memory access; on other architectures, ensures pointer alignment safety.
  - `memset`: 8-byte destination alignment followed by 32-byte unrolled 64-bit word stores with 64-bit replicated pattern (`w |= w << 8; w |= w << 16; w |= w << 32`).
  - `memcmp`: 64-bit word comparison loop with fast mismatch isolation.
  - `strlen`: 8-byte aligned address pre-scan followed by 64-bit word zero-byte detection using Alan Mycroft's zero-byte algorithm (`((w - 0x0101010101010101ULL) & ~w & 0x8080808080808080ULL)`), completely eliminating byte-by-byte looping overhead while guaranteeing page-boundary safety.
  - `memmove`: High-to-low 64-bit chunked copy for overlapping regions, forward routing to `memcpy`.
  - `strcpy`: Accelerated via `strlen` + `memcpy`.
- `core/exit.c` — `atexit`/`exit`/`abort` plus **`zeroc_main_wrapper`**: calls `main`, then `exit(status)`, so the atexit list runs on a plain `return` from `main`. **`zeroc_leak_main_wrapper`** (Sprint 169) is the `-fsanitize=leak` variant: it first calls `zeroc_rt_leak_report_set(1)`, then takes the same entry path; the own linker routes the `_start` stub through it when the driver requests it (and `exit()` honors `zeroc_rt_set_exit_override` — the leak report's exit 23 — only when the program would otherwise exit 0).
- `core/stdio.c` — unbuffered `printf`/`fprintf`/`sprintf`/`snprintf`/`puts`/`putchar`; float formatting via vendored **Ryū** (`third_party/vendor/ryu/`, Apache-2.0 OR Boost-1.0: `d2fixed_buffered` for `%f`, `d2exp_buffered` for `%e`/`%g`) on hosted targets, or compact zero-table `bm_fmt_float` under `__BAREMETAL__` to conserve microcontroller Flash capacity. **Sprint 472 fix**: the `%g` case formats into a local `gcore[80]` through an `RtSink` whose `sink_put` never NUL-terminates, but `sink_emit`'s `core_len >= width` fast path called `sink_puts` (writes up to NUL), so a short `%g` after a longer conversion re-emitted the previous conversion's trailing bytes (`"20"` printed as `"205"` after `"2.5"`); the fast path now emits exactly `core_len` bytes. The cross-runtime gate exposed the bug; a native test that links host libc is not evidence for `zero_rt` printf. Regression: `test/isa_qemu/48_printf_g_backtoback.c`.
- `core/int128.c` — freestanding 128-bit integer div/mod/shift (`zc_udiv128`, `zc_sdiv128`, `zc_umod128`, `zc_smod128`, `zc_shl128_v`, `zc_shr128_v`, `zc_sar128_v`).
- `core/soft_float.c` — half/bfloat16 conversion helpers (`__truncdfhf2`/`__extendhfdf2`, `__truncdfbf2`/`__extendbfdf2`) over noinline bit-level cores. The two `__extend*` wrappers extract their parameter's bits with `__builtin_memcpy`, never via a union member read of the FP value: on targets without a native half->double op the compiler widens a `_Float16` value by calling `__extendhfdf2` itself, so a union round-trip inside that function's own body recursed into itself until the stack ran out (found by the 2026-12 QEMU audit: every `_Float16` use segfaulted zerocc-built riscv32/riscv64/aarch32 binaries; the `make sysroot` archive's different implementation masked it). The memcpy form lowers to a pure bit copy with no helper call. On AArch32, Sprint 598 added private `zc_a32_trunc_f16_bits` / `zc_a32_extend_f16_bits` entry points: half bits cross the helper boundary as a core-register word, while the double side uses the ordinary ABI. This is separate from the public named-`_Float16` argument convention tested by the [split-TU GCC probes](../../test/abi_interop/aarch32/README.md).
- `core/soft_quad.c` — IEEE binary128 (`__float128`) libgcc replacements: `__addtf3`/`__subtf3`/`__multf3`/`__divtf3`/`__sqrttf2` are true 128-bit implementations (116-bit working significand, RNE packing with gradual underflow; 128×128→256 limb multiply; restoring division; bit-by-bit integer sqrt) — they were double fallbacks (extend(trunc(a) op trunc(b))) before the x86-64 binary128 object model. Plus the conversion/compare exports (`__fixtf*`/`__float*tf`/`__trunctf{d,s}f2`/`__extend{d,s}ftf2`, `__eqtf2` family returning `long` — gcc's callers test the sign of the full `%rax`). By-value exports use the libgcc `__float128` signatures (SSE-register convention), not the internal `unsigned __int128` core type. Verified bit-exact vs libquadmath on the host (2,053,950 checks). Wired into the x86-64 `zero_rt.a` and the JIT link (`JIT_SOFT_QUAD_OBJ`, host-compiled like `jit_soft_float.o`). RV32 uses its reference/sret ABI for binary128 exports; its `__floatunsitf` has one definition as of Sprint 655. That change restored the RV32 sysroot link that needed `soft_quad.o`; `make test-sysroot` recorded 17/17 in that sprint.
- `core/soft_decimal.c` — C23 decimal floating point (BID encoding) libgcc replacements for x86-64: the `__bid_*` surface (add/sub/mul/div and the six compares for sd/dd/td, `__bid_fix*`/`__bid_float*` integer conversions with libgcc's sentinel semantics — signed targets get INT_MIN of the width on NaN/Inf/overflow, unsigned get 0 — the width conversions with the trailing `2`, and the binary-FP conversion matrix `__bid_extend/trunc{sf,df}`). Cores work on an unpacked (sign, exponent, coefficient) triple with the coefficient in an `unsigned __int128` and a base-1e9 limb bignum for exact intermediates, rounding once with the IEEE preferred-exponent rules libgcc implements. The compare helpers return `long`, not libgcc's declared `int`: gcc's call sites test the full return register, so the -1/0/+1 result (eq/ne: 0 iff equal; lt/le: -1 iff the relation holds; gt/ge: +1 iff it holds) must be sign-extended into all of `%rax`. Binary->decimal is exact (mantissa × 2^e / 5^-e in the decimal bignum) and follows libgcc's cohort rule; decimal->binary is an exact binary long division rounded once. Verified vs libgcc on host gcc-13 (gcc-15 has DFP disabled): 4,330,976 arithmetic/compare checks (bit-exact D64/D128; D32 value-exact, NaN payloads differ — libgcc's D32 path mangles them through a 64-bit internal form), 2,100,000 integer-conversion checks and 993,010 binary-conversion checks, 0 failures. Known divergences: non-canonical encodings convert to binary FP as zero here (libgcc yields 0/Inf by exponent), and NaN payloads are not preserved through decimal->binary conversions. Wired into the x86-64 `zero_rt.a` (`soft_decimal.o`, compiled by zerocc itself) and the JIT link (`JIT_SOFT_DECIMAL_OBJ`, host-compiled).
- `complex/complex.c` (Sprint 144 + task 7.1a) — clean-room MIT complex arithmetic libgcc replacements: `__divdc3` (complex double division, scaled Smith's algorithm, CACM 1962, Alg 116, ISO C99 Annex G.5.1 infinity/NaN recovery), `__muldc3` (complex double multiply), `__mulsc3` (complex float multiply), `__mulxc3` (complex long double multiply). Together with `__popcountdi2` (population count of a 64-bit integer), these cover the corresponding `libgcc` calls in the self-host work; linked as `ZC_COMPLEX_OBJ` into `zerocc` for host static musl JIT symbol resolution, and compiled into target `zero_rt.a` archives. Differential test `test/jit/libgcc_replacement.c` covers bit-exact results including NaN/infinity recovery at `-O0`..`-O3`.
- `dlfcn/dlfcn.c` (Sprint 143, host side) — self-hosting `dlopen`/`dlsym`/`dlclose`/`dlerror` for static musl builds: resolves symbols by parsing the running executable's own ELF `.symtab` via `/proc/self/exe`. Not part of target `zero_rt.a` archives; linked into `zerocc` ahead of whole-archived musl `libc.a`. See [host-runtime-and-portability.md](./host-runtime-and-portability.md) for the in-process dynamic loader architecture (`dynlink.c` adaptation) and baremetal/non-Linux porting model.

## Threading Architecture (Dual-Path & C11 `<threads.h>`)

Bundled sysroot mode uses its musl `pthread.h` rather than the virtual subset (Sprint 697). This keeps types such as `pthread_attr_t` and their functions paired with the linked libc. Non-sysroot resolution is unchanged.

ZeroCC follows a **runtime-follows-link-mode** dual-path model for multithreading:
1. **Full POSIX Path (musl / host link)**: Programs requiring full POSIX compliance (cancellation points, thread-specific keys, signal masks, robust mutexes) link against musl `libc.a` / host libc, providing complete `pthreads` functionality.
2. **Freestanding Path (`zero_rt` & `--zerocc-link`)** (Sprint 146): To maintain a small, zero-dependency, self-contained runtime without dragging in full POSIX runtime complexity, `zero_rt` provides a lightweight ISO C11 `<threads.h>` runtime (`thrd_create`, `thrd_join`, `thrd_detach`, `thrd_exit`, `thrd_yield`, `thrd_current`, `thrd_equal`, `thrd_sleep`, `mtx_*`, `cnd_*`, `call_once`) plus POSIX `pthread_*` compatibility wrappers (`zero_rt/core/thread.c`).
   - **`__zerocc_clone` Intrinsic (`OP_CLONE`)**: Lowered in IR across all **5 target ISAs** (`x86_64`, `aarch64`, `aarch32`, `riscv64`, `riscv32`) in both raw machine-code and GAS text assembly emitters, invoking Linux `SYS_clone` (syscall 56 on x86-64, 220 on arm64/riscv) with a child trampoline that pops the thread function and argument, executes the entry point, and invokes `SYS_exit` with the return code.
   - **Ulrich Drepper 3-State Mutex**: State `0` (unlocked), `1` (locked uncontended), `2` (locked contended). Fast paths execute single-instruction atomic CAS / fetch-sub; slow path suspends via Linux `SYS_futex` (`FUTEX_WAIT`, `FUTEX_WAKE`).
   - **Futex Domain Alignment**: Uses standard process-shared futexes (`FUTEX_WAIT = 0`, `FUTEX_WAKE = 1`) matching kernel `CLONE_CHILD_CLEARTID` wakeups on thread exit, avoiding lost wakeups in `thrd_join` / `pthread_join`.
   - **Thread-Safe Heap**: `zero_rt/core/heap.c` protects `malloc`, `free`, and `realloc` with an internal futex spin-wait lock.
   - **Atomic LL/SC Hardware CAS Loops**: Fixed AArch64 and RISC-V atomic CAS sequences to use proper LL/SC retry loops (`ldxr`/`stxr` + `cbnz`, `lr`/`sc` + `bnez`), eliminating spurious branch hangs.
   - **Verification**: `test/jit/thread_test.c` and `test/jit/pthread_test.c` differential-tested and validated under `--zerocc-link` natively on x86-64 and under QEMU on AArch64, RISC-V 64, and RISC-V 32 (`tools/verify/linker_tests.py`, 31/31 passed).

## Stack Protection Runtime Support (Sprint 147)

ZeroCC supports GCC/Clang-compatible `-fstack-protector[-all|-strong]` across all **5 target ISAs**:
- **Canary Guard & Failure Handler**: `zero_rt/core/exit.c` provides `uintptr_t __stack_chk_guard = 0x00000aff0a0d0a00ULL;` (terminator canary with NULL, LF, CR, 0xFF bytes) and `void __stack_chk_fail(void)` writing `*** stack smashing detected ***: terminated\n` to stderr (fd 2) and exiting with status 127 via `RT_SYS_EXIT_GROUP`.
- **x86-64 `%fs:40` TLS Initialization**: Under freestanding execution (`--zerocc-link`), `zeroc_main_wrapper` allocates a static TLS block `g_x86_tls_block[8]`, sets `g_x86_tls_block[5] = __stack_chk_guard`, and issues `arch_prctl(ARCH_SET_FS, g_x86_tls_block)` (`RT_SYS_ARCH_PRCTL 158`, `RT_ARCH_SET_FS 0x1002`). This matches host glibc/musl ABI where `%fs:40` holds the canary, ensuring identical canary checking code across JIT, host AOT, and freestanding execution.
- **AArch64 / RISC-V Guard Access**: On AArch64 and RISC-V, the compiler directly accesses `__stack_chk_guard` via PC-relative addressing (`adrp`+`add` or `auipc`+`addi`) and resolves through `zero_rt.a` or host libc.
- **Canary Frame Slot Placement**: Positioned at `BE(c)->callee_save_frame_reserve + 8` between local variables and callee-saved registers / frame pointer / return address so overflows corrupt the canary first.

Virtual freestanding headers in [`src/zero_cc/core/virtual_headers.h`](../../src/zero_cc/core/virtual_headers.h) (extracted from `core/preprocessor.h` in Sprint 80, with preprocessor expansion in [`src/zero_cc/core/preprocessor.c`](../../src/zero_cc/core/preprocessor.c)) provide `inttypes.h` (`stdint.h` + `PRI*`/`SCN*` macros), `assert.h` (always-evaluated, `abort()` on failure), `atexit` in `stdlib.h`, `immintrin.h` (Sprint 89), and full `<stdio.h>` stream declarations including `freopen`, `feof`, `ferror`, `clearerr`, and `ungetc` (Sprint 106). Non-local jumps (`setjmp`/`longjmp`, `__builtin_setjmp`/`__builtin_longjmp`) are lowered directly to inline multi-ISA `OP_SETJMP`/`OP_LONGJMP` instructions across all **5 target ISAs** (Sprint 88) without requiring any host libc helper.

## Build & Self-Compilation

`make all` includes the five full Linux archives in `build/lib/`: `zero_rt.a` (x86-64), `zero_rt_aarch64.a`, `zero_rt_aarch32.a`, `zero_rt_riscv64.a` and `zero_rt_riscv32.a`. It also includes `zero_rt_baremetal.a`, `zero_rt_baremetal_rv32.a`, `zero_rt_baremetal_arm.a` and `zero_rt_baremetal_thumb.a`. See the [Makefile](../../Makefile) for the source lists. Build coverage is not proof of native or packaged execution on each target. `make test-self-host-ownlink` checks the own-linker compiler fixed point; it is not a contract that every system-linked user binary avoids `libgcc`.

## Auto-Linking (`--zerocc-link` & `--baremetal`)

The [link pipeline](../../src/zero_cc/driver/link_pipeline.c) resolves the target archive beside the compiler or through its per-target `ZERO_RT_*_A` override. `--baremetal` and `-T` select the bare-metal path; AArch32 separates ARM and Thumb variants. `--no-zerocc-rt`, `-nostdlib` and `-nodefaultlibs` disable automatic ZeroCC-runtime archive insertion. Do not infer that these flags erase an explicitly selected sysroot or every other link input.

For a non-bare-metal sysroot, the link pipeline substitutes the slim `libzerort.a` for the full archive when available so the runtime does not conflict with musl's allocator or stdio. The packaged x86-64 native sysroot and version-matched AArch64 companion are separate artifacts. The AArch64 companion has project-owned binary128 and complex helper objects built using the producer's AAPCS64 ABI instead of a shipped `libgcc.a` (Sprint 593). On AArch64 (AAPCS64), `long double` is IEEE double (8 bytes, same as `double`), matching musl's `long double` model; external `long double` libm calls work correctly at the ABI boundary. `__float128` (binary128) remains a separate 16-byte type and is outside the claimed libm coverage.

### AArch32 float-to-integer entry point

Sprint 1140 adds `__aeabi_f2lz` in the existing `soft_float.o` member of
both full and slim AArch32 zero_rt. It takes float bits in core register
`r0` and returns a signed 64-bit value in `r0` and `r1`, even when
called by hard-float musl. `__fixsfdi` keeps its existing calling
convention and shares the same conversion core. Musl still owns `llrintf`.
`tools/verify/aarch32_aeabi_f2lz.py` checks real musl `llrintf` and `rintf`
archive members with full and slim zero_rt, no external linker or
libgcc, under QEMU. It isolates the conversion helper: linking the full
ARMv7VE development sysroot without libgcc at Sprint 1140 still hit
`__aeabi_uldivmod` in musl stdio. Sprint 1142 addresses that separate entry.

Sprint 1161 adds `__aeabi_d2lz` to the same full and slim archive member.
The base PCS receives the binary64 words in `r0` and `r1` and returns the
signed 64-bit result in the same pair. It shares the bit conversion with
`__fixdfdi`, which keeps its existing calling convention. The test runner's
`--helper d2lz` mode calls real musl `llround` and `llroundf` and checks
conversion boundaries without libgcc. This does not add virtual declarations.

Sprint 1249 adds `__aeabi_l2d` (signed 64-bit integer to binary64, base PCS)
for musl `difftime`. The `__floatdisf`, `__floatundisf`, `__floatdidf` and
`__floatundidf` conversions share `u64_to_sf`/`u64_to_df`, which round to
nearest even. The runner's `--helper l2d` mode covers both.

### AArch32 unsigned quotient and remainder

Sprint 1142 supplies `__aeabi_uldivmod` from project-owned assembly in
producer-built slim AArch32 `libzerort.a`. The Arm run-time ABI passes two
64-bit operands in `r0` through `r3` and returns quotient in `r0:r1` and
remainder in `r2:r3`. The helper calls the overridable `__aeabi_ldiv0`
hook on division by zero. The weak default returns its argument, and the
helper returns the numerator as the remainder.

The sysroot producer assembles the object with its existing ARM cross
compiler because the ZeroCC AArch32 raw emitter does not yet emit
file-scope assembly. That compiler is not used for consumer linking.
Reusing an already built musl prefix with `--from-prefix` and an explicit
ARM `--cc` also stages the helper without copying libgcc. Compiler-free
prefix reuse, the full freestanding archive, optional development libgcc
staging and release support scopes are unchanged.

`tools/verify/aarch32_musl_uldivmod.py` checks independent ARM register
capture, exact full musl `printf` output and both project-owned div0
paths under QEMU at `-O0` through `-O3`. `--with-libgcc` separately checks
defined division and stdio with the existing fallback present.

### AArch32 signed quotient and remainder

Sprint 1225 supplies signed `__aeabi_ldivmod` on the same producer-built
slim-runtime path. Configured musl `fork` can pull `__tz.o`, which needs
the signed entry even when its caller does not explicitly divide. The
helper uses the unsigned division core for operand magnitudes and restores
both signs in the Arm register-pair convention. It preserves the numerator
on division by zero and uses the same overridable `__aeabi_ldiv0` hook.
`tools/verify/aarch32_musl_ldivmod.py` separately checks the register returns
and a real `fork`/`waitpid` call with no consumer compiler archive. The
optional compiler archive, libc and freestanding runtime stay unchanged.

### RV64 binary128 helpers

Sprint 1141 builds `soft_quad.o` into the full RV64 `zero_rt_riscv64.a`
and requires the same member in the slim musl `libzerort.a`. The RV64
LP64D calling convention passes binary128 in integer register pairs
because it is wider than ABI_FLEN; the binary128 arithmetic is unchanged.
Musl still owns the math functions and stdio. The optional libgcc staging in
the development sysroot and release support scopes are unchanged.

`python3 tools/verify/riscv64_musl_quad.py --compiler build/bin/zerocc
--sysroot <rv64-musl-sysroot> --qemu <qemu-riscv64-static> --reference-cc
<rv64-musl-gcc>` checks real musl math and exact floating `printf` output
at `-O0` through `-O3`, with and without `-lm`. It also checks actual
binary128 calls from an independent LP64D caller object. The reference
compiler only emits that object; ZeroCC links both sets of executables
without a toolchain on `PATH`. `--with-libgcc` checks a separate
fallback-present development sysroot, not the no-libgcc configuration.

### Math and verification boundaries

- In sysroot mode, the packaged musl `math.h` and `errno.h` take precedence over the freestanding virtual headers (Sprint 652). Freestanding declarations alone do not provide musl's math implementation.
- Without a sysroot, virtual `errno.h` exposes the Linux generic musl errno constants and keeps `errno` as an lvalue through `__errno_location()`. Coverage independently checks every constant and alias from the installed musl reference; path selection is unchanged (Sprint 1074).
- `make test-release-math` checks the installed x86-64 artifact and separate AArch64 sysroot with an empty consumer `PATH`. Its [math smoke](../../test/sysroot/math_smoke.c) exercises x86-64 including `long double`, and AArch64 excluding that external ABI boundary, at `-O0` through `-O3`. A header-to-symbol matrix checks exported names, not every function's behavior or ABI.
- `make test-sysroot` checks relocated sysroots; `make test-no-toolchain` checks targets with the required sysroots and QEMU available. Neither a target name in the tool nor a skipped target is execution evidence. Use `make test-linker` for own-linker startup and archive extraction and `make test-neon-qemu-gnu` for separate system-toolchain interop. See the [verification guide](./build-and-verification.md) and [release roadmap](./hermetic-toolchain-roadmap.md).

### RV32 standalone time64 boundary

Linux RV32 `stat` and `fstat` request `STATX_BASIC_STATS` and copy the
result into the public musl-compatible record. The kernel's `statx`
record is separate from the caller's `struct stat`. The old `fstatat`
record used 32-bit timestamp slots when emulated, and Linux RV32 musl
uses `statx`. The raw return remains negative errno; errors leave the
stat record untouched.

Standalone RV32 `thrd_sleep` converts the public `struct timespec` to
`clock_nanosleep_time64`'s two signed 64-bit fields, without reading
public padding. On interruption it copies back the remainder. Configured
musl keeps both operations, and the other targets keep their existing
runtime paths (Sprint 1240).

Linux AArch32 also translates `statx`, into its separate 152-byte musl
record. `__stat_time64` and `__fstat_time64` are standalone entries; no
standalone `__lstat_time64` is added. `__thrd_sleep_time64` uses the same
kernel time64 bridge as RV32. The old AArch32 raw `stat`, `fstat` and
`thrd_sleep` entries remain for existing objects. The new raw stat/sleep
entries require the Linux statx/time64 syscalls; configured musl keeps
its own kernel fallback behavior (Sprint 1241).

## Linker Changes for zero_rt (`src/zero_cc/linker/linker.c`)

- **Entry routing**: when the linked set contains zero_rt's `zeroc_main_wrapper`, the generated `_start` stub (see [own-linker.md](./own-linker.md)) calls the **wrapper** instead of `main`. The wrapper member is **force-extracted** from the archive (`member_defines(RT_ENTRY_WRAPPER)`) under hosted mode so it is present even if nothing references it; without zero_rt the stub keeps calling `main` directly. In baremetal mode, `startup.o` (`Reset_Handler` / `_start`) is force-extracted if no entry symbol is already defined, while `zeroc_main_wrapper` extraction is skipped.
- **Per-round re-resolve**: `extract_archives` re-runs `resolve_symbols` after any round that extracted new members, so a newly extracted member's undefined references (e.g. `zeroc_main_wrapper` → `main`, `stdio` → `os.write`) are visible to *subsequent* archive scans. Pre-fix the greedy extraction stopped one member short on exactly this pattern.
- **`elf_reader.c`**: `shoff` is parsed as a full 64-bit `Elf64_Shdr` offset (the old 16-bit mask broke section-header bounds checks for objects whose section table sits above 64 KiB).

## Phase 0 & Phase 1 Closeout (Sprint 49 & Sprint 55 — Resolved)

Historical closeout: the Sprint 49/55 fixtures exercised formatted I/O, heap and strings on Linux x86-64, AArch64 and RV64. The bullets below record what those changes established, not an exhaustive or current gate result:
- **Cross Runtime Archives (`build/lib/zero_rt_aarch64.a`, `build/lib/zero_rt_riscv64.a`)**: Built directly with zerocc self-compilation (`--target aarch64`, `--target riscv64`) and auto-linked under `--zerocc-link` matching `--target` or sniffing input object `e_machine`.
- **AArch64 Relocations & Stores**: Fixed `R_AARCH64_ABS64`/`ABS32` relocation stomping lower 32 bits of pointer targets in `linker.c`, corrected `R_AARCH64_ADR_PREL_PG_HI21` instruction mask (`0x60FFFFE0`), and eliminated broken `param_save` offset calculations in `aarch64.c`.
- **RISC-V 64-bit Immediates & Branches**: Added full 64-bit immediate materialization in `riscv.c` (`slli 32` + low 32 bits ORed), inverted B-type branch skip (+8) over 20-bit JAL trampolines for >4KB jumps, and mapped variadic float args to GP register streams per psABI.
- **Syscall Non-Leaf Frame Safety & 4-ISA QEMU Gate (Sprint 89)**: `OP_SYSCALL` marks lowering functions as non-leaf, preventing x86-64 red zone stack omission (`alloc_frame_size = 0`) from corrupting stack variables during syscall register push/pop sequences; `aarch64_emit_syscall_asm` maintains 16-byte stack alignment (`112`-byte register save area) across `svc #0`; and [`test/isa_qemu/13_syscall.c`](../../test/isa_qemu/13_syscall.c) differential-tests `__zerocc_syscall` (`SYS_getpid`, `SYS_write`, `SYS_brk`) across all **5 target ISAs** (`x86_64`, `aarch64`, `aarch32`, `riscv64`, `riscv32`) in both raw binary and `-S` assembly modes under `make test-isa-qemu`.
- **Linux Generic Syscalls**: Corrected `RT_SYS_BRK` to 214 and enabled `RT_HAS_BRK` for both AArch64 and RISC-V64. Fixed 64-bit heap allocation free-bit mask in `heap.c` and copy loops in `string.c`.

## Bare-Metal & Embedded Execution Architecture (Board Support Package Layer)

In freestanding bare-metal environments (microcontrollers, bootloaders, kernels, or embedded SoCs), there is **no Linux kernel**, **no POSIX syscall layer**, **no MMU virtual memory paging**, and **no filesystem**. `zero_rt` supports bare-metal targets through a **clean two-layer architecture**:

```mermaid
flowchart TD
    subgraph ZeroRT_Core ["PVI / Core C Layer (100% Portable C)"]
        A["String & Memory: memcpy, memset, strlen, strcmp, qsort"]
        B["Formatted I/O: printf, snprintf, puts, Ryū Float Formatter"]
        C["Memory Allocator: heap.c (First-fit, 16B alignment, coalescing)"]
        D["Lifecycle: atexit dispatch, __stack_chk_fail canary"]
        E["Baremetal Dynamic Loading: baremetal.h symbol table & lookup"]
    end

    subgraph BSP ["Board Support Package (BSP) Layer"]
        F["zeroc_rt_write() --> Hardware UART MMIO FIFO"]
        G["zeroc_rt_brk()   --> Physical SRAM Linker Boundary (_end)"]
        H["zeroc_rt_exit()  --> CPU Halt (wfi / wfe / hlt) or Reset"]
        I["zero_rt_cache_flush() --> I-Cache Invalidation (fence.i / isb)"]
    end

    ZeroRT_Core --> BSP
    BSP --> HW["Hardware (SRAM, UART, CPU Cores)"]
```

### 1. Two-Layer Separation: Core C Logic vs. Hardware BSP

- **Portable Pure-C Core (~95% of `zero_rt`)**:
  - `core/heap.c`, `core/string.c`, `core/stdio.c`, `core/exit.c`, `core/int128.c`, `complex/complex.c`, and `dlfcn/baremetal.h` are written in clean, ANSI/ISO C.
  - The x86-64 SysV 128-bit atomic load/store helper in `complex/complex.c` is an architecture-specific exception: it checks CPU and OS features and uses guarded inline assembly for aligned atomic AVX moves.
  - They execute without OS abstractions and compile directly to machine code using ZeroCC (`--target riscv32`, `aarch64`, `riscv64`, `x86_64`).
- **The Hardware BSP Boundary (`rt_os.h` / `linux/os.c`)**:
  - On Linux hosts, OS operations execute kernel syscall instructions (`syscall`, `svc #0`, `ecall`).
  - On bare metal, the platform boundary file is replaced by a lightweight **Board Support Package (BSP)** binding runtime functions directly to hardware registers.

### 2. Syscall to Bare-Metal Hardware Mapping

| Feature / Subsystem | Linux Kernel Target | Bare Metal BSP Equivalent |
| :--- | :--- | :--- |
| **`printf()` / Serial Console** | `write(1, buf, len)` syscall | Directly writes characters into a **Hardware UART MMIO FIFO** register (e.g., 16550, ARM PL011, STM32 USART). |
| **`malloc()` / Dynamic Heap** | `brk()` / `mmap()` syscalls | Bumps a pointer over a contiguous chunk of physical SRAM bounded by linker script symbols (`_end` to `_ram_end`). |
| **`exit()` / Termination** | `exit_group()` syscall | Runs registered `atexit` callbacks, then halts the CPU: executes `wfi` (RISC-V), `wfe` (ARM), or `hlt` (x86), or triggers a watchdog reset. |
| **Stack Canary Check** | Writes to stderr, exits 127 | Emits `"*** stack smashing detected ***"` over serial UART and enters an infinite trap/halt loop. |
| **Instruction Pipeline Sync** | Kernel `mprotect(PROT_EXEC)` | CPU-specific instruction cache invalidation: `fence.i` (RISC-V) or `isb` (ARM/AArch64). |

### 3. Subsystem Implementation Details

#### Heap Management on Physical SRAM (`core/heap.c`)
`zero_rt`'s allocator does not require page tables or virtual memory:
- It is a single-arena, first-fit allocator with 16-byte alignment and bidirectional block coalescing.
- On bare metal, `rt_arena_init()` is initialized from linker script boundaries:
  ```c
  extern char _end;       /* End of .bss in RAM (provided by linker script) */
  extern char _ram_end;   /* Top of physical SRAM */

  static uint8_t *g_baremetal_heap_ptr = (uint8_t *)&_end;

  uintptr_t zeroc_rt_brk(uintptr_t new_brk) {
      if (new_brk == 0) return (uintptr_t)g_baremetal_heap_ptr;
      if (new_brk > (uintptr_t)&_ram_end) return (uintptr_t)-1; /* Out of SRAM */
      g_baremetal_heap_ptr = (uint8_t *)new_brk;
      return new_brk;
  }
  ```
- All standard memory allocation calls (`malloc`, `free`, `calloc`, `realloc`) operate normally on physical RAM.

#### Serial Console I/O (`core/stdio.c`)
`printf()`, `puts()`, and `putchar()` format strings and floats (via Ryū) in memory and dispatch blocks through `zeroc_rt_write(1, buf, len)`:
```c
/* Bare metal BSP serial console driver */
intptr_t zeroc_rt_write(int fd, const void *buf, size_t count) {
    volatile uint32_t *uart_tx = (volatile uint32_t *)0x10000000; /* MMIO UART FIFO */
    const char *p = (const char *)buf;
    for (size_t i = 0; i < count; i++) {
        if (p[i] == '\n') *uart_tx = '\r'; /* CR-LF conversion */
        *uart_tx = p[i];
    }
    return count;
}
```

#### Semihosting Traps (`--semihosting`, Sprint 285)

Baremetal programs can route system calls to a debugger host instead of a UART/BSP by passing `--semihosting`. The compiler emits an `OP_SEMIHOSTING` IR opcode lowered to a target-specific trap instruction:

| Target ISA | Semihosting Trap |
| :--- | :--- |
| Thumb-2 / Thumb (AArch32) | `bkpt 0xab` (opcode `0xbeab`) |
| ARM / AArch32 | `svc 0x123456` |
| RISC-V 32 & 64 | `slli x0, x0, 31; ebreak; srai x0, x0, 7` |
| AArch64 | `hlt 0xf000` |
| x86-64 | non-trapping return 0 |

`zero_rt/baremetal/os.c` implements `baremetal_semihosting_call` to route `sys_write`, `sys_read`, `sys_open`, `sys_close`, and `sys_exit` through these host semihosting traps when the flag is active, so baremetal binaries can print to the debugger console and terminate under host control without any UART hardware. All baremetal static archives (`zero_rt_baremetal_{thumb,aarch32,riscv32,riscv64,aarch64,x86_64}.a`) are rebuilt with semihosting support, and `make test-baremetal` verifies trap-instruction disassembly across Thumb, AArch32, and RISC-V 32/64.

#### Core Halting on `exit()` or `abort()` (`core/exit.c`)
On bare metal, a process cannot return to an OS. Calling `exit(code)` or returning from `main()` runs registered `atexit` functions and enters low-power sleep:
```c
void zeroc_rt_exit_group(int code) {
    (void)code;
#if defined(__riscv)
    for (;;) { __asm__ volatile("wfi"); }
#elif defined(__aarch64__) || defined(__arm__)
    for (;;) { __asm__ volatile("wfe"); }
#elif defined(__x86_64__)
    for (;;) { __asm__ volatile("cli; hlt"); }
#endif
}
```

### 4. Dynamic Loading & Plugins on Bare Metal (`dlfcn/baremetal.h`)

For embedded systems supporting firmware plugins, JIT engines, or runtime diagnostics without an OS or filesystem:
1. **Flash Symbol Registry**: Exported firmware driver APIs are declared in a table in ROM/Flash:
   ```c
   static const BaremetalSym g_firmware_symbols[] = {
       { "uart_write",   (void *)uart_write },
       { "sensor_read",  (void *)sensor_read },
       { "gpio_set",     (void *)gpio_set },
   };

   zero_rt_baremetal_register_symbols(g_firmware_symbols, 3);
   ```
2. **In-Memory Symbol Resolution**: Calls to `zero_rt_baremetal_lookup("sensor_read")` resolve function pointers directly from Flash/RAM in constant or linear time without ELF parser overhead.
3. **Instruction Cache Invalidation (`zero_rt_cache_flush`)**:
   Modern Harvard-architecture microcontrollers feature separate instruction (I-cache) and data (D-cache) caches. When code is loaded into RAM, the instruction pipeline must be serialized:
   - **RISC-V**: issues `fence.i` (pipeline synchronization and I-cache invalidate).
   - **ARM / AArch64**: issues `isb` (instruction synchronization barrier).

### 5. Custom RTOS Construction Pattern

Because `zero_rt` provides dynamic memory allocation, serial formatting, atomic synchronization, and stack overflow guarding with zero OS overhead, it serves as an ideal runtime foundation for custom **Real-Time Operating Systems (RTOS)** or microkernels (e.g., FreeRTOS- or Zephyr-style systems):

```mermaid
flowchart TD
    subgraph AppTasks ["APPLICATION TASKS"]
        T1["Task 1: Sensor Polling"]
        T2["Task 2: Motor Control"]
        T3["Task 3: Telemetry"]
    end

    subgraph CustomRTOS ["CUSTOM RTOS KERNEL"]
        S1["Preemptive / Priority Scheduler"]
        S2["Task Control Blocks (TCB) & Stacks"]
        S3["Timer Tick ISR (SysTick / mtimecmp)"]
        S4["Context Switcher (save_context / restore_context)"]
    end

    subgraph ZeroRT ["zero_rt RUNTIME SERVICES"]
        Z1["Heap Allocator: malloc / free (core/heap.c)"]
        Z2["Serial Diagnostics: printf & Ryū formatting (core/stdio.c)"]
        Z3["Memory & String: memcpy / memset (core/string.c)"]
        Z4["Stack Hardening: -fstack-protector (__stack_chk_fail)"]
        Z5["Sync Primitives: Atomics & spinlocks (core/thread.c)"]
        Z6["Dynamic Modules: Flash symbol dictionary (dlfcn/baremetal.h)"]
    end

    AppTasks --> CustomRTOS
    AppTasks --> ZeroRT
    CustomRTOS --> ZeroRT
```

#### Kernel Architecture Division:
1. **What `zero_rt` Supplies (Zero Code Needed)**:
   - **Task Stack Allocation**: Tasks use `malloc()` from `core/heap.c` to allocate task stacks directly from physical SRAM.
   - **Task Synchronization**: Inter-task queues and semaphores build upon `zero_rt`'s hardware atomic CAS and LL/SC primitives.
   - **Kernel Hardening**: `-fstack-protector` inserts canary guards into task activation frames; any task stack overflow triggers `__stack_chk_fail` before kernel data structures are compromised.
   - **Logging & Telemetry**: Kernel and tasks call `printf()` for serial output over UART with no external C library bloat.
2. **What the Kernel Developer Implements (~100-150 lines)**:
   - **Task Control Block (TCB)**: Stores the saved stack pointer (`uintptr_t *sp`), task priority, and ready/blocked state.
   - **Timer Tick ISR**: Configures a hardware timer (e.g., RISC-V `mtimecmp` or ARM Cortex `SysTick`) to fire periodic preemption interrupts (e.g., every 1 ms).
   - **Context Switch Assembly**: A small naked assembly routine saving the current task's GPRs onto its stack, updating `g_current_task->sp`, switching to the next task's stack pointer, restoring registers, and executing `mret` / `eret` / `sret`.

## Related Concepts

- [Host Runtime & Non-POSIX Portability](./host-runtime-and-portability.md) — in-process dynamic loader, host musl, and cross-platform porting models.
- [ZeroCC Own Linker (T2)](./own-linker.md) — the linker zero_rt is linked with.
- [Multi-Translation-Unit Driver (T1)](./multi-tu.md)
- [Frontend, Type System & Semantic Analysis](./frontend-and-types.md) — string-literal array initializers (needed by runtime code).
- [Build, Test & Verification Guide](./build-and-verification.md)

## ARMv6-M bare-metal archive (Sprint 1643)

`zero_rt_baremetal_v6m.a` holds `startup`, `uart`, `os`, `heap`, `string`,
`exit`, `errno` and `v6m_aeabi` built by zerocc for Cortex-M0. `v6m_aeabi.c`
(Sprint 1660) has 32-bit divide, 64-bit multiply, divide and shifts, so an
integer program links with zerocc alone. With GNU ld, link the `thumb/v6-m`
`libgcc.a` too. `heap.c` replaces its compare-and-swap lock with a
volatile flag under `__ARM_ARCH_6M__`, because ARMv6-M has no exclusives.
`make test-armv6m-exec` runs its heap and string routines under QEMU user mode.

M0 programs that use `float` or `double` (Sprint 1644) take the `__aeabi`
helpers from `libgcc.a`. The archive has no floating-point math.

Since Sprint 1649 the semihosting writer opens `:tt` for stdout and stderr
before writing, and a 32-bit exit uses `SYS_EXIT_EXTENDED` so the status
reaches the host. Before that, QEMU system emulation showed no output and
exited 1 whatever the status. This applies to every bare-metal archive.
`make test-armv6m-boot` checks it on Cortex-M0.
