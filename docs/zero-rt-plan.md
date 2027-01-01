# zero_rt — ZeroCC's Self-Contained Cross-Platform Runtime (T3 Plan)

**Status** (refreshed Sprint 1565, verified against `origin/main` at
claim time; recheck before relying): Linux and bare-metal phases are
landed and in daily use. The Windows and macOS compiler/linker pieces
this plan originally sequenced as Phase 2/3 have largely landed
separately (PE/COFF and Mach-O writers, Win64 `ms_abi`, SEH unwind);
what has **not** landed is a `zero_rt` OS layer for either platform —
there is no `zero_rt/windows/` or `zero_rt/darwin/` today. Windows
sequencing and its evidence bar are owned by
[`docs/windows.md`](./windows.md), not by this page. Active and parked
claims live in [`IN-FLIGHT.md`](../IN-FLIGHT.md); this page does not
restate volatile claim status.

**Related**: [`docs/okf/zero-rt.md`](./okf/zero-rt.md) (the detailed,
kept-current runtime record — link paths, helper ABIs, entry routing),
[`docs/windows.md`](./windows.md),
[`docs/joint_hardening_plan.md`](./joint_hardening_plan.md),
[`docs/okf/isa-backends.md`](./okf/isa-backends.md)

---

## 1. Purpose

`zero_rt` is a minimal C runtime **owned by ZeroCC**, with **no
dependency on musl or any platform C library**, that lets
ZeroCC-linked programs run self-contained where it has an OS layer:

- **Linux** (ELF, `syscall` instruction) — landed, all five ISAs
  (x86-64, AArch64, AArch32, RISC-V64, RISC-V32).
- **Bare metal** (linker scripts, BSP/UART/semihosting boundary) —
  landed; see the bare-metal section of `docs/okf/zero-rt.md`.
- **Windows** (PE/COFF) and **macOS** (Mach-O) — compiler and linker
  support exists (see §7), but no `zero_rt` OS layer yet; hosted
  programs there use the platform CRT/imports, not `zero_rt`.

It is the *default floor* runtime, not the only one. Three distinct
things must not be conflated (the OKF page tabulates them):

1. **Full `zero_rt` archive** — own-linker without a sysroot: startup,
   supported libc-like routines, and compiler helpers. No general
   libm on this path.
2. **Bundled musl sysroot** (`make sysroot`) — musl provides startup
   and libc **including math** (`libc.a`; `libm.a` is an empty
   compatibility archive in the verified packages), and the slim
   `libzerort.a` supplies compiler helpers only, not a second
   allocator or stdio. A green GNU-interop run is not evidence for
   this bundled no-GCC path, and vice versa.
3. **Compiler-support helper set** — for system-linker/JIT and ELF
   `-shared` links, only the helper modules link
   (`build/lib/zero_rt_pic.a`, `build/lib/libzero_rt.so`, Sprint
   1513), so a ZeroCC-built `.so` never interposes host libc
   `malloc`/`free`/`errno`/stdio or leaks `zc_*` helpers into
   `.dynsym`.

musl (vendored at `third_party/vendor/musl/musl-1.2.6`, pristine)
remains the full-libc option on Linux via the sysroot path above.

## 2. Rationale

musl cannot serve as a cross-platform runtime because two layers are
hard-wired to Linux:

1. **Syscall boundary** — `arch/x86_64/syscall_arch.h` emits a raw
   `syscall` instruction with the Linux ABI (number in `rax`, args in
   `rdi/rsi/rdx/r10/r8/r9`). That instruction enters ring 0; only a
   Linux kernel answers it. A user-mode API like kernel32.dll
   *cannot* interpose.
2. **Binary format** — musl links ELF; Windows loads PE/COFF, macOS
   loads Mach-O.

Therefore a Windows/macOS "libc" would have to be a thin,
ZeroCC-owned OS-boundary layer — and generalizing that layer to all
platforms (instead of musl-on-Linux / zero_rt-elsewhere) gives one
runtime core, thin backends, and no fork of a 100k-LOC codebase.
That rationale still stands; the sequencing conclusion changed:
Windows went MinGW-w64/UCRT-first (`docs/windows.md`), so a
kernel32-only `zero_rt` floor there is no longer the next step, and
no slice of it is queued by this page.

**Design precedent**: the same shape as the existing
`ZeroCCISABackend` vtable — portable core + per-target backends —
applied to the OS boundary instead of the ISA.

## 3. Architecture (as built)

```
zero_rt/                          # repo-root runtime (not src/zero_cc/rt/)
  core/        # portable C, no direct OS calls
  #   heap.c     first-fit free-list over a growable arena
  #   stdio.c    puts / printf subset incl. float formatting (Ryū, §5)
  #   string.c   memcpy / memset / strlen / strcmp / strcpy
  #   exit.c     exit(), _exit/_Exit, atexit list
  #   int128.c   __int128 arithmetic (incl. 32-bit div/mod quartets)
  #   soft_float.c / soft_quad.c / soft_decimal.c   software FP helpers
  #   atomic.c   wide whole-object atomics (Sprint 909, §6)
  #   complex/   complex.c (__muldc3/__mulsc3/__mulxc3, __divdc3, ...)
  #   asan.c / san_report.c        target-side sanitizer instrumentation
  #   thread.c / errno.c / pgo.c
  #   aeabi_ldivmod.S / aeabi_uldivmod.S   ARM EABI division helpers
  linux/       # Linux: os.c (__syscallN inline-asm + syscall-number tables)
  baremetal/   # Baremetal: os.c, startup.c, uart.c/uart.h
  dlfcn/       # in-process ELF dynamic loader (dynlink.c, dlfcn.c);
  #              dlfcn_win32.h / dlfcn_darwin.h are loader-side headers,
  #              not a Windows/macOS OS layer
  jit/         # asan_host.c, asan_heap_musl.c, san_report_host.c
  rt_os.h      # OS-boundary interface header
```

The runtime is compiled by `zerocc` itself and archived with
`zerocc --ar`. `make all` builds the full archives
(`zero_rt.a`, `zero_rt_aarch64.a`, `zero_rt_aarch32.a`,
`zero_rt_riscv64.a`, `zero_rt_riscv32.a`), the bare-metal archives
(`zero_rt_baremetal{,_rv32,_arm,_thumb}.a`), and the PIC helper set
(`zero_rt_pic.a`, `libzero_rt.so`). A runtime archive, a bundled
sysroot, and a verified packaged target are three distinct things;
only the last is a support claim.

### OS boundary (the entire per-OS surface, where one exists)

| Op | Linux (landed) | Bare metal (landed) | macOS / Windows (no zero_rt layer) |
|---|---|---|---|
| write | `syscall` write | UART / semihosting | platform CRT/imports today |
| exit | `syscall` exit_group | halt / semihosting exit | platform CRT/imports today |
| grow heap | `brk` / `mmap` | physical SRAM arena | platform CRT/imports today |
| entry | own-linker `_start` stub → `zeroc_main_wrapper` | BSP startup | PE/Mach-O entry + CRT startup |

## 4. Platform cost table (original planning insight, outcome noted)

| Target | Compiler ABI work | Linker work | zero_rt OS layer |
|---|---|---|---|
| **Linux** | done | ELF own linker done (incl. ET_DYN `-shared`, Sprint 1520–1522) | done, five ISAs |
| **macOS** | SysV-like x86-64 / AAPCS arm64; no separate ABI vtable landed | Mach-O writer landed (`MH_EXECUTE`/`MH_DYLIB`/`MH_OBJECT`, `make test-macho` structural) | **not landed**; native execution unverified |
| **Windows** | Win64 `ms_abi` landed (Sprint 253; matrix/boundary rows through Sprint 1346, SEH unwind default Sprint 1360, `-c`/multi-file Sprint 1419) | PE/COFF writer landed (imports, DLL export table, multi-object links) | **not landed**; MinGW-w64/UCRT direction in `docs/windows.md` |

Consequences that held up:

1. The Linux/bare-metal split inside zero_rt is nearly free: one
   core, thin OS files.
2. **Windows compiler-ABI work was tracked as its own item**, not
   smuggled inside "runtime" scope — it landed as the `ms_abi`
   surface and the Windows neighborhood plan, and its remaining
   evidence bar (native execution beyond the Sprint 917 unwind
   test) is stated there, not here.

## 5. The one real algorithm: float formatting

`%f`/`%e`/`%g` require a correct (ideally shortest-round-trip)
double→decimal converter. Resolved as planned: **Ryū is vendored**
at `third_party/vendor/ryu/` (Apache-2.0 / Boost-1.0) and is a real
`zero_rt` runtime dependency. musl's own `vfprintf` was not lifted;
it is entangled with musl internals (locale, `mbstate_t`).

## 6. Scope discipline

**In and landed**: heap (`malloc`/`free`, allocation-size checks
Sprint 910), minimal stdio, string builtins, `exit`/`atexit`/
`_exit`/`_Exit` (Sprint 1483), file and time syscalls on the Linux
layer (incl. 32-bit `mmap`/`lseek` Sprint 1462, `ftruncate`/
`truncate` Sprint 1524, time64 normalization Sprints 1240/1241),
threads/atomics support code, sanitizer and PGO instrumentation,
the in-process dynamic loader, and the compiler-helper set
(`__int128`, soft float/quad/decimal, complex, AEABI helpers).

**Still out / not claimed**: a general libm in the full-archive
path (math comes from bundled musl, §1), full locale, a
Windows/macOS OS layer, and hosted interop guarantees beyond what
the OKF page states. Unsupported shapes diagnose rather than
silently narrow — that rule is the scope boundary, and the driver
mode matrix (Joint 5, Sprints 1469–1498) gates silent cells across
link modes.

Acceptance criterion for "self-contained" on a landed path: a C99
program using `printf`/`malloc`/strings/`exit` links and runs with
**no external library at all** (Linux own-linker and bare-metal
paths; packaged targets additionally pass the installed-package
gates with no host compiler on `PATH`).

### Wide-atomic parity (Sprints 908 and 909) — landed

This was a compiler-support addition to zero_rt, not a musl libc
feature: the rebuilt x86-64 bundle after Sprint 889 had no generic
wide-atomic provider, and 32-/64-byte struct/vector operations
silently touched only four bytes while the lock-free query reported
true. Both slices landed:

1. **Sprint 908, correctness guard** — unsupported wide operations
   diagnosed instead of narrowed; known non-lock-free sizes report
   false.
2. **Sprint 909, no-GCC whole-object support** — locked 32- and
   64-byte load/store/exchange/compare-exchange in the
   compiler-support runtime, shipped in `libzerort.a`, full-object
   transfer including failed-CAS expected-value writeback, widths
   reported not lock-free.

**Hosted interop remains separate and unscheduled:** independently
locked accesses through zero_rt and GCC's libatomic do not
synchronize with one another. An explicit hosted mode in which both
sides use the same system libatomic is a possible follow-up, not a
requirement of the bundled package. General wide fetch arithmetic
and lock-free SIMD operations are outside this scope.

## 7. Phasing, as it actually went

### Phase 0 — Linux x86-64 (rides on T2) ✅ DONE (Sprints 43 & 49)

zero_rt-Linux on x86-64 was the **first real customer of the T2 ELF
linker**: crt0 stub + heap + printf + archive/member resolution
end-to-end. The linker's generated `_start` stub routes to
`zeroc_main_wrapper`, pure C over the `__zerocc_syscall` builtin
(Sprint 43). Closeout (Sprint 49): dual-stream variadic `va_list`,
unsigned division/modulo codegen, Ryū precision fixes. Standalone
`--zerocc-link` printf matches host gcc.

### Phase 1 — Linux cross ✅ DONE (Sprint 55, extended since)

AArch64 and RISC-V64 parity landed Sprint 55; RISC-V32 (Sprint 145)
and AArch32 (Sprint 185) archives followed, so all five ISAs have
self-compiled runtime archives auto-linked under `--zerocc-link`,
verified under QEMU against reference output. Bare-metal archives
and startup (incl. board-triple routing, Sprint 1549) are part of
this landed surface, as are the PIC helper archive/shared library
(Sprint 1513) and own-linker ET_DYN output (Sprints 1520–1522).

### Phase 2 — Windows: compiler/linker landed, zero_rt layer not started

The original deliverables split three ways, and only two landed:

- **PE/COFF writer** ✅ (Sprints 246/249; imports, multi-object
  linking, structural DLL writer; SEH `.pdata`/`.xdata` for every
  PE output shape by Sprint 1419; native unwind evidence Sprint
  917 on a `windows-2025` runner, six single-unit frame shapes).
- **Win64 ABI** ✅ (`ms_abi`, Sprint 253 onward; see §4).
- **`windows/*` kernel32 wrappers in zero_rt** ❌ not landed, and
  superseded as the direction: `docs/windows.md` decides
  MinGW-w64 first with UCRT as the C runtime direction,
  executable-first, native execution as the evidence bar. The
  original kernel32-only floor and the `-lucrtbase` escape hatch
  are not the plan anymore; do not queue them from this page.

### Phase 3 — macOS: writer landed, zero_rt layer not started

- **Mach-O writer** ✅ (`MH_EXECUTE`/`MH_DYLIB`/`MH_OBJECT`,
  `make test-macho`; constructor/destructor startup Sprint 1482,
  with named residuals there).
- **Mach syscall table / dylib-free zero_rt** ❌ not landed. The
  original risk note still applies to anyone proposing it: a
  raw-syscall Mach-O importing no dylibs is legal but unorthodox,
  and the first task would be the minimal smoke test (empty `main`
  → `exit(0)`) on real macOS before further investment. Native
  macOS execution is unverified today; structural checks are not
  execution evidence.

## 8. Verification

Gate selection follows `AGENTS.md` §6/§9; counts below are gate
names, not ratcheted totals — quote counts from gate output when
reporting a landing.

- Runtime/driver surface: `make test`, `make test-driver`
  (verifies both runtime providers), driver mode matrix
  (`tools/verify/driver_mode_matrix.py`, 0 silent cells since
  Joint 5).
- Cross-ISA execution: `make test-isa-qemu`,
  `make test-dlfcn-isa`, `make test-linker`, `make test-baremetal`.
- Format writers: `make test-pe`, `make test-macho` (structural;
  native evidence bars are in `docs/windows.md` and §7 Phase 3).
- Packaged/bundled paths: `make test-sysroot`,
  `make test-no-toolchain` and the installed-package checks —
  these, not a GNU-interop run, evidence the no-GCC path.
- Docs-only changes: style check, OKF lint, check-claims
  (prose-drift lint included), per the MD-only gate rule.

The OKF page [`docs/okf/zero-rt.md`](./okf/zero-rt.md) is the
detailed record; when this plan and that page disagree about
current behavior, the OKF page and the code win and this page is
the one to fix.

## 9. Historical known gaps (C5/C6 verification, Sprint 25+) — all resolved

Kept as history; none is open work. Detail in the OKF log and
`docs/CHANGELOG.md` for the named sprints.

1. AOT `-S` never emitted `.data` — resolved in `b0975fc`.
2. `CVTSI2SD` (int→double) unimplemented in the asm emitters —
   resolved in `b0975fc` across all five ISAs.
3. `-S` float constant/comparison/arithmetic width — resolved
   Sprint 30 (3-operand FP aliasing, `emit_fp_cmp_asm`, `movsd`
   constants, `VLOADSS`/`VSTORESS` width, `OP_CMP_ZERO`).
4. C8: float call result clobbered by FP arithmetic in the same
   expression — resolved Sprint 28.
5. C9/C10: inline int→float cast dropped in call-argument
   position; float local as call argument inside a loop — resolved
   Sprint 29.

## 10. Open questions

- ~~Ryū vendoring vs a minimal fixed-precision dtoa~~ —
  **RESOLVED**: Ryū vendored (§5).
- ~~Windows: exact kernel32 import set for a Phase-2 minimum~~ —
  **SUPERSEDED** by the MinGW-w64/UCRT direction in
  `docs/windows.md`; import routing today is still
  `KERNEL32.dll`/`msvcrt.dll`-shaped and moving it is explicit
  work owned there.
- macOS: whether a dylib-free Mach-O loads and runs under both
  x86-64 and arm64 remains unanswered because no slice has needed
  it; it is the gating smoke test for any future macOS zero_rt
  layer (§7 Phase 3), not a standing queue item.
- Hosted wide-atomic interop with system libatomic (§6):
  unscheduled; needs a maintainer pick before it becomes a claim.
