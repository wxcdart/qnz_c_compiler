# Joint 4: virtual headers and sysroot precedence

## Inventory baseline

Baseline: `eae74ea3`, before precedence changes. See the [Joint 4
plan](joint_hardening_plan.md#joint-4--virtual-headers-and-sysroot-precedence).
These checks report what is available today. They are not runtime or ABI
promises and do not classify undeclared names as exclusions.

### Where a header comes from

| Situation | Current lookup order |
| --- | --- |
| Default virtual name | Virtual before physical, even for a same-name quoted sibling or `-I` file |
| Selected sysroot, configured-first name | Configured paths in CLI order, then the appended sysroot include directory, then virtual if not found |
| Selected sysroot, other virtual name | Virtual before physical |
| Nonvirtual quoted name | Nearest real including-file directory, then other real directories on the include stack, then working directory, then configured paths |
| Nonvirtual angle name | Configured paths |

Host fallback is available only without a selected sysroot. A selected
sysroot treats its appended include dir as a system path; `-isystem`
marks a user-supplied path as system without changing CLI search order.
`-MD` records real dependencies. `-MMD` excludes physical system
headers and their include chains. Virtual headers have no file path of
their own. `#include`, `-include`, and `__has_include` share the text
resolver; `__has_include` checks availability without recording a
dependency. Binary `#embed` lookup is a different policy.

The driver resolves explicit `--sysroot`, then eligible `ZC_SYSROOT`,
then its executable-relative bundle. `--bundled-sysroot` uses only the
bundle. Compile-only modes do not select the sysroot merely because
`PATH` lacks host tools. The driver owns selection and include-path
assembly; `src/zero_cc/core/preprocessor_directives.c` owns lookup.

The configured-first names are `math.h`, `errno.h`, `pthread.h`,
`dirent.h`, `signal.h`, `time.h`, `unistd.h`, `sys/ioctl.h`, `poll.h`,
`sys/stat.h`, `fcntl.h`, `sys/time.h`, `limits.h`, `inttypes.h`,
`string.h`, `stdio.h`, `stdlib.h`, `sys/select.h`, and `ucontext.h` (1611). The baseline checker in
`tools/verify/header_coverage.py` repeats that list independently.

### Measured coverage and gaps

- Existing `make test-header-coverage`: 96 standalone compile checks
  (48 virtual headers in GNU11 and GNU23, ISA-specific targets for
  vector headers), 33 paired headers, 780 function names covered,
  and 23 exact exclusions. This is an x86-64 bundled function-name
  gate, not a full type, object, macro, or default-route contract.
- With the same generated musl function list, GCC 15.3 reference and
  native GNU11 default-route compile-only probes: 297 present, 23
  already explicitly excluded, 483 undeclared among 803 names in 33
  paired headers. All 483 unresolved entries came from the 17
  configured-first names (232 present of 715). No host dependency was
  accepted as evidence of virtual coverage.
- Among the 483, 59 math signatures use `long double` and are exact
  candidates for the documented virtual math ABI limitation. This is
  not a checked-in exclusion until reviewed by name and diagnostic.
  `pthread.h` accounts for 76 more, in the documented virtual subset;
  type-dependent groups need separate ABI review. The other 348 are
  unclassified. Standard `fputc`, `tmpfile`, `aligned_alloc`, `strtof`,
  `strtoimax`, `timespec_get`, `fmaf`, `lrintf` and `llrintf` are useful
  first checks, not commitments to support them. A libc archive symbol
  does not prove that a virtual declaration matches its ABI.
- 230 preprocessing/dependency checks across x86-64, AArch32,
  AArch64, RISC-V32 and RISC-V64 (23 headers, both routes) matched the
  expected source. Across these targets, default virtual `errno.h`
  lacks `EDOM` and `EILSEQ`, while bundled `errno.h` exposes them.
  `ERANGE` and `EAGAIN` are controls. Virtual `sys/mman.h` wins on both
  routes and lacks `MAP_FIXED_NOREPLACE`; virtual `linux/mman.h`
  supplies that name and `MLOCK_ONFAULT` on both routes. The native
  musl `sys/mman.h` reference has `MAP_FIXED_NOREPLACE`; it does not
  define `MLOCK_ONFAULT` in the measured mode without `_GNU_SOURCE`.
  It does expose that name with `_GNU_SOURCE`. These are presence samples, not exhaustive
  macro or ABI checks. The parked 1074 errno work remains untouched.
- 1,202 preprocessing cells checked collisions with user,
  system and sibling paths, forced includes, nested quotes, explicit
  and real bundled sysroots, and both dependency modes. A positive
  probe-only `__has_include` did not add a dependency; a missing name
  stayed absent. No emitted object was linked or run.

### Shared resolver and checker policy

`src/zero_cc/core/include_precedence.def` is the single configured-first
list consumed by the C resolver, driver tests, and the coverage checker. The
driver tests keep a fixed behavioral list that guards against policy drift
and check actual preprocessed sentinels and dependency files. The coverage
checker uses the shared policy for bundled declaration dependencies.
Binary resource lookup is unchanged.

### Errno follow-up (Sprint 1074)

The baseline virtual `errno.h` had 26 of the 134 generic musl names,
with `ENOLCK` set to 125 instead of 37. This fix fills the 108 missing
names, corrects `ENOLCK`, and removes the unreachable second branch.
The five supported target references agree on these constants and
aliases. The virtual lvalue accessor and configured-first order stay
unchanged. The header gate checks the values against musl rather than
inferring them from the virtual list.

### Float math follow-up (Sprint 1138)

Default virtual `math.h` now declares `acosf`, `fmaf`, `lrintf` and
`llrintf`. Four previously implicit names have explicit signatures
matching the configured headers. The generated smoke checks their types
through both routes. No runtime or long-double policy change. The
native function inventory moves from 297 present and 483 unresolved
to 301 present and 479 unresolved; the 23 existing exact exclusions
are unchanged.

### Shared mapping flags (Sprint 1139)

Virtual `sys/mman.h` now defines `MAP_HUGETLB` and
`MAP_FIXED_NOREPLACE`. Both values match the five musl target references
and the existing virtual `linux/mman.h`. Both include orders preserve
those values. In the virtual headers, `MLOCK_ONFAULT` stays in
`linux/mman.h` only. Header
selection and memory-mapping functions are unchanged. The remaining
35 to 37 reference macro gaps in the measured flag families stay open.

### Fixed mapping constant (Sprint 1143)

Virtual `sys/mman.h` now defines `MAP_FIXED` as `0x10`. All five musl
references define it in C11, GNU11 and GNU23, with and without
`_GNU_SOURCE`. ZeroCC exposes it in both header routes and with either
include order. This leaves 34 to 36 reference macro gaps in the measured
families. The same reference audit found `MLOCK_ONFAULT` in musl
`sys/mman.h` only with `_GNU_SOURCE`. Its virtual exposure is unchanged;
this is not a decision about GNU feature parity.

### Stdio return type (Sprint 1144)

Virtual `stdio.h` declared `clearerr` but returned `int` instead of
`void`. It therefore accepted returning a nonexistent value from an
`int` function. Both header routes now agree with musl's signature and
reject that use. This corrects one present name's type and does not
change missing-name or exclusion counts.

### Remaining declaration review

For declaration coverage, keep per-header names present, explicitly
excluded with an exact reason, and unresolved distinct. Start with the
fixed native reference above and focused ABI-reviewed families. Retain
independent bundled checks and add representative macro, type and
object probes as their applicable target contracts are identified.
The inventory alone does not satisfy the Joint 4 coverage target.

### Sprint 1145 default virtual function gate

`make test-header-coverage` now also compiles each reference function name
through the default virtual route in native GNU11 and GNU23. Both modes
measure 301 present, 23 existing exact exclusions and 479 unresolved
names across 33 musl header pairs. The checked-in unresolved ledger is
an inventory, not an exclusion list. The usual gate fails on new gaps,
stale entries, overlaps with exclusions, or unexpected diagnostics. A
call that emits an implicit-function warning is not a passing probe,
even if the compiler exits zero. The `fputc` call is a control for that
case. No compiler compatibility policy or header declaration changed.

After `make test-header-coverage`, run
`python3 tools/verify/header_coverage.py --strict-default` with the same
`BUILD_DIR` and `HOST_GCC` settings, if overridden. Strict mode fails for
every unresolved name (958 name/mode checks at this sprint), while
preserving the 23 reasoned exclusions. This is a native function-name
gate, not full macro, object, type or cross-target coverage, and it does
not close Joint 4.

### Stdio byte operations (Sprint 1146)

Virtual `stdio.h` declares `fputc`, `putc`, and `getc` with their musl
function types. The native default gate now finds 304 present, 23 exact
exclusions and 476 unresolved names in each mode. This does not add
unlocked forms or change which header wins. Real musl byte and EOF
checks on the five targeted ISAs cover both header routes.

### Stdio buffering modes (Sprint 1147)

Virtual `stdio.h` used the opposite values for `_IOLBF` and `_IONBF`
from the musl provider. A pipe test exposed the difference: before the
change line-buffered output was readable before newline, and unbuffered
output was held until newline. Virtual and configured headers now both
use `_IOFBF=0`, `_IOLBF=1`, and `_IONBF=2`. Header selection, declarations,
and the musl implementation are unchanged.

### Stdio buffering setter signatures (Sprint 1148)

Virtual `setbuf` and `setlinebuf` returned `int` in their declarations,
letting callers expect a nonexistent value. They now use `void` like
musl. The configured `setlinebuf` visibility remains a GNU/BSD extension;
the virtual header has not changed when it exposes the name. Both
header routes keep the same provider and buffering behavior.

### Shared coverage precedence and targeted musl contracts (Sprint 1149)

The coverage checker reads `include_precedence.def` to verify the actual
bundled header dependencies. The driver test's independent expected
header set and dependency checks are unchanged.

`make test-header-coverage` now independently compiles selected native
contracts on the default, bundled, and GCC/musl reference routes. It checks
`setbuf` and `setlinebuf` function types, the three stdio buffering constants,
and visibility under explicit GNU and POSIX feature macros. It preserves
existing differences: POSIX-only musl hides `setlinebuf`, while virtual
`stdio.h` exposes it. With GNU extensions enabled, musl `sys/mman.h` and
virtual `linux/mman.h` expose `MLOCK_ONFAULT=1`; virtual `sys/mman.h` does
not. These tests do not change which header wins or which names it exposes.

The default name ledger still has 476 unresolved names and 23 exact
exclusions per mode. These selected native contract cases are not full
object, macro, declaration, or cross-target coverage.

### `strtoll` return width (Sprint 1150)

Virtual `stdlib.h` declared `strtoll` as returning `long`. The default
route truncated `4294967297` to `1` on AArch32 and RV32, while the
configured musl route returned the full value. The virtual declaration
now matches musl's `long long` return. The coverage gate checks both
ILP32 targets in GNU11 and GNU23. Header selection and the function-name
ledger are unchanged.

### ISO C stdlib declarations (Sprint 1151)

Virtual `stdlib.h` exposes `atol` and `aligned_alloc` with the musl
signatures expressed using the existing header types. Both routes keep
their existing `size_t` typedef. The default ledger now has 306 present
names, 23 exact exclusions and 474 unresolved names per native mode.
The bundled header and musl conversion and allocation providers are
unchanged.

### Inverse hyperbolic declarations (Sprint 1153)

Virtual `math.h` declares `acosh`, `acoshf`, `asinh`, `asinhf`, `atanh`
and `atanhf` with the musl signatures. The default ledger now has 312
present names, 23 exact exclusions and 468 unresolved names per native
mode. Header precedence, the long-double policy and musl implementations
are unchanged.

### Direct hyperbolic declarations (Sprint 1154)

Virtual `math.h` declares `cosh`, `coshf`, `sinh`, `sinhf`, `tanh` and
`tanhf` with the musl signatures. The default ledger now has 318
present names, 23 exact exclusions and 462 unresolved names per native
mode. Header precedence, the long-double policy and musl implementations
are unchanged.

## Platform contracts (Sprint 1155)

`--bundled-sysroot` is a Linux/musl request, rejected for board, Mach-O
and PE/COFF targets. An explicit root is also rejected on those targets
if it is a known Linux/musl root: new packages have a `ZEROCC_SYSROOT`
marker, and a path to the installed bundle, including a symlink, is
recognized even for older unmarked installs. An unmarked custom root
continues to provide headers as before; this does not validate a matching
SDK or CRT. A relocated older unmarked package cannot be distinguished
from a custom root. `-ffreestanding` alone does not select a board SDK;
existing Linux header behavior is unchanged.

| Target/runtime contract | Header scope | Link or import evidence | Execution evidence for the six Sprint 1154 math calls |
| --- | --- | --- | --- |
| Linux/musl | Default virtual and configured bundled musl are separate routes; compare against installed musl with the matching target ABI | Static musl supplies the implementations | Sprint 1154 ran both routes at O0 through O3 across five Linux ISAs |
| Bare-metal board | Default virtual headers can declare names outside the board runtime's supported surface | Board startup and `zero_rt`/BSP provide the freestanding runtime; AArch32 own-linker probe failed at unresolved `cosh` | No run for these calls; a board-compatible provider is needed first |
| Darwin Mach-O | Current virtual fallback is not a validated Apple SDK contract | Cross-emitted arm64 and x86-64 binaries referenced the six names and loaded `libSystem.B.dylib` by load command | No native macOS run for these calls |
| Windows PE/COFF | Current virtual fallback is not a validated Windows SDK/CRT contract | Cross-emitted Win64 PE imports the six names from `msvcrt.dll`; this is not validation of a UCRT contract or Windows loader resolution | No native Windows run for these calls |

The driver gate checks the Linux sysroot boundary independently. The
prospective hosted routes need a matching SDK and runtime selection and
native tests; this change installs neither. It does not change the four
platforms' default include or link routes or implement new math functions.

### Inverse-angle and exponent scaling declarations (Sprint 1156)

Virtual `math.h` now declares `asinf` and `atanf`, plus the float and
double forms of `scalbn` (int exponent) and `scalbln` (long exponent).
Default coverage is 324 present, 23 exact exclusions, and 456 unresolved
names per native mode. The runtime, long-double scope, and platform
precedence rules are unchanged.

### Missing libc call diagnostics (Sprint 1157)

For each absent recorded function in the default virtual-header inventory,
the checker now compiles a real call independently of its address probe.
The 23 exact exclusions must still reject the call. The unresolved ledger
records 456 names per native mode whose calls still warn, not supported
API or exclusions. A quiet fallback, wrong diagnostic, or new gap fails
the normal gate; strict mode still fails every unresolved name. The
compiler's behavior and the inventory are unchanged by this gate slice.

### Special, exponent and adjacent-value declarations (Sprint 1158)

Virtual `math.h` declares the float and double forms of `erf`, `erfc`,
`tgamma`, `logb`, `ilogb`, and `nextafter`. The default ledger now has
336 present, 23 exact exclusions, and 444 unresolved names per native
mode. `ilogb` and `ilogbf` return int. Runtime checks include exactly
adjacent values on both sides of 1.0. No provider or route change.

### Core header name-use smoke (Sprint 1159)

The coverage gate compiles names from standalone virtual `stdarg.h`,
`stdbool.h`, `stddef.h`, and `stdnoreturn.h` in GNU11 and GNU23 on
x86-64, AArch32, AArch64, RISC-V32, and RISC-V64. The 40 cells exercise
variadic macros and their typedefs, the boolean names and GNU23 keyword
behavior, size and offset types and macros, and `noreturn`. These are
compile-only virtual-route checks, not ABI or runtime comparisons.
The musl function coverage and exclusion ledger are unchanged; other
nonfunction names and target-specific intrinsic families still need work.

### Integral rounding and quotient bits (Sprint 1160)

Virtual `math.h` supplies `lround`, `lroundf`, `remquo`, and `remquof`
with musl signatures, including the `int *` quotient output. Real musl
checks exercise rounding away from zero on ties and the signed
quotient and remainder. The `llround` pair is unchanged: the measured
AArch32 no-GNU path still needs `__aeabi_d2lz` for musl's `llround`.
The default ledger has 340 present, 23 exact exclusions and 440
unresolved per native mode. No provider or precedence change.

### Wide integral rounding (Sprint 1162)

Virtual `math.h` declares `llround` and `llroundf` with `long long`
results. The existing musl implementations use the ARM32 helper from
Sprint 1161 where needed. The AArch32 test now uses the actual header
instead of local prototypes. Checks cover ties on both sides of zero
and results wider than 32 bits. The default ledger has 342 present,
23 exact exclusions and 438 unresolved per native mode. No runtime,
long-double, or precedence change.

### NaN and log-gamma declarations (Sprint 1163)

Virtual `math.h` declares `nan`, `nanf`, `lgamma`, and `lgammaf` with
musl signatures. Tests check NaN classification and log-gamma values
for positive and negative inputs. They do not promise a NaN payload.
No runtime, `signgam` exposure, extension, or precedence change. The
default ledger has 346 present, 23 exact exclusions, and 434 unresolved
per native mode.

### ISO header feature mode (Sprint 1164)

Explicit ISO dialects define `__STRICT_ANSI__` before command-line
macro overrides. GNU modes and permissive parsing are unchanged.
Configured musl headers can now distinguish strict mode from GNU
mode. In bare ISO mode musl hides extension declarations; callers can
request the supported feature profile explicitly. No virtual math
names were added; the 22 feature-gated names remain unresolved.

### Feature-gated math declarations (Sprint 1165)

The six double Bessel declarations accept X/Open, GNU or BSD profiles.
The six float Bessel declarations and ten other float/double extension
names require a GNU or BSD profile. Bare GNU modes select the default
profile; ISO and POSIX-only modes leave the declarations hidden. The
profile checks include musl's default/all-source aliases. No `signgam`,
long-double, provider, or route change. The GNU-mode ledger now has 368
present, 23 exact exclusions, and 412 unresolved per mode.

### Musl time64 asm-label redirects (Sprint 1166)

Configured ARM32 musl headers redirect time functions with
`__typeof__(x) x __asm__(#y)` after the spelled prototype. The typeof
operand is a direct function designator, so the redeclaration now has
function type and its asm label binds through the symbol registry;
before, it declared a pointer object shadowing the function and calls
imported the plain names. Verified ordinary test symbols on all five
ISAs and 23 configured ARM32 musl time64 call imports
(`__clock_gettime64`, `__stat_time64`, `__pthread_cond_timedwait_time64`,
and peers) with no plain-name imports. No header, provider, layout, or
route change.

### ISO temporary stream declaration (Sprint 1167)

The default virtual `stdio.h` declares ISO `tmpfile` as `FILE *tmpfile(void)`
without a feature guard. The existing opaque stream type, bundled musl
provider and header selection stay unchanged. Standalone coverage checks the
function-pointer type. `tmpfile` leaves the unresolved ledger; `tmpnam` and
the other unresolved stdio names are unchanged.

### Temporary stream header order (Sprint 1168)

Virtual `stdlib.h` no longer declares `tmpfile` as returning `void *`.
Include `stdio.h` for the standard `FILE *` declaration. Coverage checks
both include orders and requires `tmpfile` to be absent from standalone
`stdlib.h`, on both routes in strict ISO and GNU modes. No provider change.

### ISO float conversion declaration (Sprint 1169)

Virtual `stdlib.h` declares `strtof` with a `float` return and a `char **`
end pointer. Standalone coverage checks the type, and `strtof` leaves the
unresolved ledger. The musl provider, `strtold`, and locale extensions are
unchanged.

### Descriptor-backed streams and file locks (Sprint 1171)

Virtual `stdio.h` declares `fdopen`, `flockfile`, `ftrylockfile`, and
`funlockfile` with the existing opaque `FILE` type. POSIX, X/Open, GNU,
BSD, and default/all-source feature profiles expose the declarations as
in musl. Bare strict ISO modes do not. The four names leave the unresolved
ledger; stream layout, libc providers, and header selection are unchanged.

### Unlocked character and stream status I/O (Sprint 1172)

Virtual `stdio.h` supplies `getc_unlocked`, `getchar_unlocked`,
`putc_unlocked`, and `putchar_unlocked` under the POSIX feature group.
`fgetc_unlocked`, `fputc_unlocked`, `fflush_unlocked`, `clearerr_unlocked`,
`feof_unlocked`, `ferror_unlocked`, and `fileno_unlocked` use the GNU/BSD
group. Both match musl. The bulk routines `fread_unlocked` and
`fwrite_unlocked` remain unresolved pending the ILP32 `size_t` contract.

### Process-local environment APIs (Sprint 1174)

Virtual `stdlib.h` declares `setenv` and `unsetenv` under the POSIX
feature group, `putenv` under X/Open, and `clearenv` under GNU/BSD,
matching musl; the default profile exposes all four and bare strict ISO
modes expose none. Exact standalone prototypes are checked on both header
routes, and the existing musl providers were verified in fresh processes
with synthetic environment keys. The four names leave the unresolved
ledger; header precedence and runtime implementation are unchanged.

### String declarations (Sprint 1175)

Virtual `string.h` now declares all 17 names that were in its
unresolved ledger, grouped as in musl: ISO `strcoll` and `strxfrm`;
the POSIX group `strerror_r`, `stpcpy`, `stpncpy`, `strnlen`,
`strndup`, `strsignal`, `strerror_l`, `strcoll_l`, `strxfrm_l`, and
`memmem`, with the `locale_t` typedef (`struct __locale_struct *`)
the `_l` names need; X/Open `memccpy`; and the GNU/BSD group
`strsep`, `strlcat`, `strlcpy`, and `explicit_bzero`. Default and
all-source profiles expose all 17, bare strict ISO only the ISO pair,
and POSIX-only profiles hide `memccpy` and the GNU/BSD group, matching
musl `features.h`. The header-coverage gate checks exact types and
hidden-name diagnostics on both the virtual and bundled routes.
`strerror_r` is the XSI `int` form as in musl; the glibc-linked
default AOT route binds glibc's GNU `char *` form, so the regression
takes its address only. The `_l` names likewise need a real locale
object and there is no virtual `locale.h` yet. Providers, header
precedence, and the GNU-only names (`strverscmp`, `strchrnul`,
`strcasestr`, `memrchr`, `mempcpy`) are unchanged.

### Native-word stdio (Sprint 1176)

Virtual `stdio.h` declares `getw` and `putw` using its existing opaque
stream type, under musl's GNU/BSD group. The two names leave the
unresolved ledger. A stream round trip checks signed values and
distinguishes a stored -1 from EOF using `feof` and `ferror`. No provider,
layout, or precedence changes.

### Immediate and quick process exit (Sprint 1177)

Virtual `stdlib.h` declares `_Exit`, `quick_exit`, and `at_quick_exit`
with musl's signatures and visibility. The two non-returning declarations
use `_Noreturn`. The three names leave the unresolved ledger. Dedicated
processes check exit codes, callback order, and that neither path runs
ordinary `atexit` callbacks. No provider or precedence changes.

### Legacy integer text conversion (Sprint 1178)

Virtual `stdlib.h` declares `a64l` and `l64a` with musl's `long` types
under X/Open, GNU/BSD, and the matching default/all-source profiles.
Both names leave the unresolved ledger. Runtime probes cover zero,
positive values, and signed 32-bit boundaries on ILP32 and LP64.
No provider or precedence changes.

### Suboption parsing (Sprint 1179)

Virtual `stdlib.h` declares `getsubopt` with musl's pointer types and
feature rules, including POSIX-only profiles and excluding strict ISO
without a feature opt-in. It leaves the unresolved ledger. Linked
probes check recognized, unrecognized, missing-value and empty-value
suboptions. No change to the implementation or header precedence.

### Temporary path creation (Sprint 1180)

Virtual `stdlib.h` declares `mkdtemp`, `mkstemp` and `mkostemp` in
the POSIX and extension group. `mkstemps` and `mkostemps` use the
GNU/BSD extension group. The five exact functions leave the unresolved
ledger; `mktemp` and large-file aliases are not changed. Linked probes
check directory and file creation, suffixes and descriptor close-on-exec
with existing musl providers. Header precedence is unchanged.

### Pseudoterminal declarations (Sprint 1181)

Virtual `stdlib.h` declares `posix_openpt`, `grantpt`, `unlockpt` and
`ptsname` with the musl types under X/Open and GNU/BSD extensions,
including matching default and all-source profiles. Strict ISO and
POSIX-only profiles do not expose them. Linked probes open and close
an isolated pseudoterminal on each header route. No provider change.

### System load sampling (Sprint 1182)

Virtual `stdlib.h` declares `getloadavg` with musl's `double *` and
`int` types under GNU/BSD extensions and the matching default and
all-source profiles. It remains hidden in strict ISO, POSIX-only and
X/Open-only modes. Linked probes check return counts and untouched
array slots without asserting the machine's actual load. The existing
musl provider and header precedence are unchanged.

### Process streams (Sprint 1183)

Virtual `stdio.h` declares `popen` and `pclose` with musl's opaque `FILE`
signatures under POSIX and extension profiles. Strict ISO without feature
opt-ins keeps them hidden. Linked probes check bytes read from and sent
to fixed child commands and decode their exit status with the system
wait macros. Both names leave the unresolved ledger. No provider or
routing change.

### Descriptor formatting (Sprint 1184)

Virtual `stdio.h` declares `dprintf` in the POSIX and extension group
with musl's signature. Direct calls using a string, signed `int`,
`long long` and `double` are checked for exact bytes and count on
both header routes. Non-x86 runtime failures in the separate `vdprintf`
forwarding call were still unresolved here. Sprint 1222 covers it after
the ILP32 cursor fix. There is no provider or routing change.

### Allocating formatting (Sprint 1185)

Virtual `stdio.h` declares `asprintf` under GNU/BSD extensions and
the matching default and all-source profiles. Linked probes check the
reported length, exact formatted contents, allocation for empty
output and caller cleanup. The separate `vasprintf` forwarding check is
covered in Sprint 1222. No provider or routing change.

### POSIX paths (Sprint 1186)

Virtual `stdio.h` adds `renameat`, `ctermid` and `L_ctermid` (20)
under the same POSIX and extension profiles as musl. Linked probes
check a rename between directory descriptors, missing-source failure,
and `ctermid` with caller storage or a null pointer. The `unistd.h`
declaration is tracked separately. No provider or routing change.

### Caller-owned random state (Sprint 1188)

Virtual `stdlib.h` declares `rand_r` in the musl POSIX and extension
profiles. Linked probes check deterministic repetition for equal
caller-provided states, independent state updates and the documented
result range. The rand48 and other random APIs are separate. The
existing musl provider and header precedence are unchanged.

### Stdlib payload placement (Sprint 1189)

Virtual `stdlib.h` now keeps its unchanged text in a sibling source
header. The dispatcher still returns an owned copy and keeps the
configured musl precedence. The raw and preprocessed bytes and route
dependencies are unchanged; no declarations or providers changed.

### X/Open random and srandom (Sprint 1190)

Virtual `stdlib.h` declares `random` and `srandom` in the X/Open and
extension group. Linked probes verify the returned range and that
reapplying a seed repeats the same values. This does not change the
musl provider. `initstate`, `setstate` and rand48 remain separate.

### Standalone wctomb (Sprint 1191)

Virtual `stdlib.h` declares ISO C `wctomb` and supplies its `wchar_t`
using the existing target builtin. Virtual `stddef.h` and `stdlib.h`
use the same typedef guard as musl, so either header can come first,
including when configured `stdlib.h` wins and `stddef.h` remains virtual.
Linked probes exercise ASCII, NUL, state reset and invalid input.
`size_t`, the other conversion names and the musl provider are unchanged.

### ISO stdio position objects (Sprint 1192)

Standalone virtual `stdio.h` supplies `fpos_t` with musl's opaque
16-byte, 8-aligned position layout on the five Linux targets, along
with `fgetpos` and `fsetpos`. Linked probes save and restore a position
and verify that restoration clears end of file. The provider, route
selection, `size_t` and the separate `off_t` interfaces are unchanged.

### Temporary name compatibility (Sprint 1193)

Virtual `stdio.h` declares `tempnam` and defines `P_tmpdir` as `/tmp`
under musl's X/Open and extension profiles. Strict ISO and POSIX-only
profiles keep both hidden. Linked probes verify caller-owned return
strings with explicit and default inputs and free them without creating
files. This is declaration compatibility for a legacy API, not a new
temporary-file mechanism. `tmpnam` stays unresolved; the provider and
header selection are unchanged.

### Legacy stdlib template name (Sprint 1194)

Virtual `stdlib.h` declares `mktemp` where musl's GNU/BSD group
exposes it. Strict ISO, POSIX-only and X/Open-only profiles keep it
hidden. Linked probes check returned template storage and the
invalid-template result without using the name to create a file.
The provider, header selection and `tmpnam` disposition are unchanged.

### Legacy user name interface (Sprint 1195)

Virtual `stdio.h` declares `cuserid` and defines `L_cuserid` as 20
under musl's GNU/BSD group. Strict ISO, POSIX-only and X/Open-only
profiles hide both. Linked probes use a synthetic passwd lookup
to check caller and library storage and a lookup miss. There is no
provider, lookup policy or header selection change.

### Linux file offset type (Sprint 1196)

Virtual `unistd.h`, `sys/types.h` and POSIX-profile `stdio.h` now share
musl's `__DEFINED_off_t` guard and signed 64-bit `off_t`: `long long` on
ARM32/RV32 and `long` on LP64. Mixed virtual and physical include order
must not overwrite the type. The existing `lseek` result and the offset
or length arguments to `lseek`, `pread`, `pwrite` and `ftruncate` use
that type. The other `pread` and `pwrite` positions, legacy names,
providers, route selection and non-Linux declarations are unchanged.
`fseeko` and `ftello` remain separate work.

### POSIX wide stream positions (Sprint 1197)

Standalone virtual Linux `stdio.h` declares `fseeko` and `ftello`
under the musl POSIX and extension profiles, using the shared `off_t`
from Sprint 1196. Strict ISO still hides the two names. Linked tests
check a seek above 4 GiB without writing at that offset, a relative
seek, a rewind to zero and a rejected negative absolute seek.
ISO `fseek` and `ftell`, 64-suffixed names, providers and header routing
are unchanged.

### Random state switching (Sprint 1198)

Virtual `stdlib.h` declares `setstate` under the same X/Open and
extension profiles as `random` and `srandom`, not strict ISO or
POSIX-only profiles. Linked tests switch between two initialized
state buffers, check the previous pointer, and verify each stream
resumes where it left off. A separate configured-musl translation
unit initializes the buffers, so the test does not need a virtual
`initstate` declaration. Types, providers and header routing stay
unchanged outside the one new declaration.

### GNU/BSD unistd capacity queries (Sprint 1170)

Virtual `unistd.h` declares `getpagesize` and `getdtablesize` as
`int (void)` in the musl GNU/BSD feature profiles. Strict ISO,
POSIX-only and X/Open-only profiles keep both hidden. Linked tests
check the page size against `sysconf` and check real pipe descriptors
against the table capacity. Header routing and musl providers are
unchanged.

### Linux process and effective-user identity (Sprint 1219)

Configured musl exposes `int pid_t` and `unsigned int uid_t` on the five
Linux targets. The virtual path had `long pid_t` on LP64 and a signed
return for `geteuid` in `unistd.h`, while `pwd.h` already used unsigned.
Share Linux type guards across the existing headers and match the
`getpid` and `geteuid` signatures. The raw fixture checks type without
requiring a provider. No libc implementation or non-Linux profile changed.

### Linux directory-relative paths (Sprint 1220)

Virtual `fcntl.h` adds `openat` and the five base `AT_*` flags; virtual
`unistd.h` adds `faccessat`, `fchdir`, `link`, `linkat`, `readlinkat`,
`symlinkat` and `unlinkat`. The signatures match configured musl in both
ISO and extension profiles. `readlinkat` reuses the Linux `ssize_t` type.
The raw test checks signatures and flag values without linking libc. A
configured runtime check uses the same source to exercise a directory
fixture, including symlink bytes, missing paths, and `AT_REMOVEDIR`.
Providers, configured header precedence, and non-Linux branches are unchanged.

### Remaining Linux stdio va_list declarations (Sprint 1222)

Virtual Linux `stdio.h` declares `vsscanf` in ISO, `vdprintf` in POSIX
and extension profiles, and `vasprintf` in GNU/BSD and matching default
and all-source profiles. One fixture checks each type and visibility
independently, then forwards mixed arguments to configured musl for
scanning, descriptor output, or allocating output. No change to
`va_list`, non-Linux header payloads, libc, or header routing. The default
GNU-mode `stdio.h` unresolved ledger is now empty.

### Linux process and group queries (Sprint 1223)

Move the existing virtual `unistd.h` text to its own payload file without
changing the dispatcher. One declaration table now generates the virtual
`getuid`, `getgid`, `getegid`, `getppid`, `getpgrp`, `getpgid`, `getsid` and
`tcgetpgrp` signatures and supplies their type checks against both header
routes. Linux `unistd.h` and `sys/types.h` share the musl `gid_t` guard;
its type is still `unsigned int`. Configured runtimes use the same libc
and are checked against host kernel process and controlling-terminal data.
Non-Linux header branches and precedence are unchanged.

### Linux descriptor, path and configuration queries (Sprint 1224)

The virtual Linux `unistd.h` exposes `dup3`, `pipe2`, `posix_close`,
`fpathconf`, `pathconf`, `confstr`, `ttyname`, `ttyname_r`, and `truncate`
in all profiles, like configured musl. The signatures and the `POSIX_CLOSE_RESTART`,
`_PC_`, and `_CS_` values each have a table shared with the compile-time
parity fixture. The runtime fixture exercises nonblocking descriptors,
terminal names, configuration buffers and file lengths above 32 bits
through both header routes, using the same configured musl provider.
The header precedence, underlying types, and non-Linux payload are unchanged.

### Remaining Linux unistd functions (Sprint 1433)

The virtual Linux `unistd.h` declares the last 45 names from the default
unresolved ledger, with musl signatures and musl's XSI, BSD and `usleep`
guards. 360 declared-or-not checks against musl across eight feature profiles
matched. Cross targets check signatures only; runtime calls run on x86-64.

### Linux process-image operations (Sprint 1226)

The virtual Linux `unistd.h` matches musl for `execl`, `execle`, `execlp`,
`execv`, `execve`, `execvp`, `fexecve` and `_Noreturn _exit` in all profiles.
One row list generates the declarations and checks their function types
through both header routes. The configured fixture exercises actual
process replacement with a known child program, argument and environment
forwarding, `PATH` lookup, and termination without exit callbacks.
This does not add `fork`, `vfork` or `execvpe` or change libc, precedence or
other targets' header text.

### Linux descriptor mode and ownership (Sprint 1228)

Linux `fchmod(int, mode_t)` comes from virtual `sys/stat.h` alone, and
`fchown(int, uid_t, gid_t)` comes from virtual `unistd.h`. Both match the
configured musl headers in either include order. The configured runtime
fixture checks mode changes, no-op ownership, and `EBADF` on an invalid
descriptor without reading a virtual `struct stat`. The stat payload moved
into its own header without changing its record layout, routing, or
non-Linux declarations. Other filesystem, record-layout and time64 rows
are separate work.

### Linux file creation and ownership declarations (Sprint 1230)

Unconditional musl profiles agree on `fchmodat`, `umask`, `mkdirat`,
`mkfifo` and `mkfifoat` in `sys/stat.h`, and `chown`, `lchown` and `fchownat`
in `unistd.h`. A shared signature list preserves these header groups and
lets both routes use the same compile checks. Configured musl runs exercise
mode changes, umask, directory and FIFO creation, and ownership calls on a
regular file and a dangling symlink. The harness checks actual filesystem
effects without using the virtual `struct stat` layout. Routing, providers,
non-Linux output and the stat/time64 ABI are unchanged.

### Linux directory record field types (Sprint 1231)

Linux virtual `struct dirent` now uses an unsigned inode field and the
target's signed 64-bit offset type. The header moved into its own payload;
size, alignment and field offsets stayed the same in both routes. The
configured `readdir` fixture checks the actual entry inode against the
host filesystem. Non-Linux output, header precedence and providers are
unchanged. Additional directory APIs and independent `ino_t` contracts
remain separate.

### Linux seekdir and telldir visibility (Sprint 1232)

Virtual Linux `dirent.h` now matches configured musl for `seekdir` and
`telldir`: X/Open, BSD, GNU, the matching feature aliases, and the default
GNU profile expose both. Strict C and POSIX-only profiles do not. The
virtual header does not define or modify feature macros to achieve this.
A configured fixture verifies seeking back to zero and finding the same
entry after the seek. Non-Linux visibility, record fields, routing and
providers are unchanged. No directory declarations were added.

### Linux directory declarations (Sprint 1233)

The virtual Linux header declares `alphasort`, `dirfd`, `fdopendir`,
`readdir_r`, `scandir` and `posix_getdents` in every profile. `getdents`
requires BSD or GNU visibility (including the default GNU dialect with
no explicit profile); `versionsort` requires explicit GNU visibility.
The `_DEFAULT_SOURCE` and `_ALL_SOURCE` aliases follow musl. X/Open alone
does not enable either extension. No feature macros are set by the virtual
header.

`struct posix_dent` matches musl's field types, size, alignment and
flexible name offset on all five Linux targets. A single list supplies
the new signatures to the payload and the type fixture. The configured
fixture separately exercises libc's stream, sorting, and record APIs on
both header routes. The existing `struct dirent`, providers, non-Linux
output, and routing are unchanged. Other public type aliases, directory
macros and legacy large-file names are outside this slice.

### Linux positioned I/O signatures (Sprint 1234)

The virtual Linux `pread` and `pwrite` now return `ssize_t` and take
`size_t` counts with `off_t` offsets. `pwrite` takes a const buffer.
These declarations match musl in both header routes. The configured
fixture verifies sparse offsets above 4 GiB, short reads, EOF, signed
errors, and preservation of the descriptor's sequential offset. The
provider, routing, legacy aliases, read and write, and non-Linux output
are unchanged. No default declaration names are added or excluded.

### Linux read and write public types (Sprint 1235)

The virtual Linux `read` and `write` declarations and standalone Linux
zero_rt definitions agree with musl: the count is `size_t` and the result
is `ssize_t`. Configured builds still use musl and report `-1` with errno;
standalone zero_rt still returns the raw negative syscall result. Internal
runtime signatures and bare-metal output are unchanged. The fixture checks
types at both header routes and at the standalone definitions, then checks
short input, EOF, output and errors with each linked provider.

### Linux file lock commands and ownership (Sprint 1236)

Linux virtual `fcntl.h` owns `struct flock` and the POSIX lock commands.
The record uses musl-compatible `off_t` and `pid_t`. AArch32 and RV32 use
commands 12/13/14 for the 64-bit record; LP64 keeps 5/6/7. Linux virtual
`sys/file.h` keeps `flock()` and `LOCK_*` without repeating the POSIX record.
The configured route already picks physical `fcntl.h`; either include order
with virtual `sys/file.h` now has only one record. In a split-TU test, a
configured parent holds a write lock above 4 GiB and a separately compiled
child query distinguishes overlapping from non-overlapping ranges. The old
virtual query missed the overlap on both ILP32 targets. The new query and
physical control agree on all five Linux targets. Header routing, providers,
and non-Linux output are unchanged. Other `fcntl.h` declarations are separate.

### Linux file-control declarations (Sprint 1237)

Linux virtual `fcntl.h` now declares `fcntl` and `posix_fallocate` without
requiring `unistd.h`; `unistd.h` alone no longer provides either. The
`posix_fallocate` offset and length both use the existing 64-bit `off_t`,
including on ILP32. `creat` takes `mode_t`, matching configured musl. The
three signature rows also drive the type fixture. Separate checks cover
header ownership and include order, link against the existing provider,
and allocation of a 4 KiB range above 4 GiB with both header routes. The
lock record and commands, other aliases, routing, and non-Linux output are
unchanged. The two exact `fcntl.h` rows leave the default unresolved
ledger, from 254 to 252 names per GNU mode. Exclusions are unchanged.

### Linux file advice and `lockf` (Sprint 1238)

Linux virtual `fcntl.h` declares `posix_fadvise(int, off_t, off_t, int)`
with the six `POSIX_FADV_*` constants in every supported musl profile.
Virtual `lockf` and the four lock operations are shared between BSD/GNU
(or default-extension) `fcntl.h` and `unistd.h`; explicit X/Open without
extensions exposes them only in `unistd.h`. Strict C and POSIX-only expose
neither `lockf` nor its operations. The signature and constant tables also
drive the parity checks. With configured musl, advice succeeds on a range
above 4 GiB and returns `EBADF` directly for an invalid descriptor. A
separately compiled lock client distinguishes overlapping and non-overlapping
ranges above 4 GiB against a lock held by a different process. The final two
`fcntl.h` entries and `unistd.h`-`lockf` leave the default unresolved ledger
(252 to 249 per GNU mode). Providers, routing, and non-Linux output are
unchanged.

### Linux LP64 stat records (Sprint 1239)

Virtual `sys/stat.h` used the x86-64 record shape on every target. On
AArch64 and RV64, both configured musl and standalone zero_rt returned
success, but callers read the file owner ID as the mode. Virtual Linux
LP64 now uses the 144-byte x86-64 record or 128-byte AArch64/RV64 record,
with the musl field types, three `timespec` members, and existing timestamp
aliases. Virtual `sys/types.h` and `time.h` share guarded types. The
fixture checks sizes, offsets, types and include order, then verifies
`stat` and `fstat` on a sparse file above 4 GiB with timestamps after 2038
for both providers. Configured `lstat` is checked separately. No provider,
routing, ILP32, non-Linux, or missing declaration changes are included.
RV32 time64 translation and AArch32 time64 redirection/translation remain
separate work.

### Linux RV32 stat and sleep time64 (Sprint 1240)

RV32 is a distinct boundary. Configured musl supplies a 128-byte record
and 64-bit seconds; the old virtual record used the LP64 layout, and the
old raw `fstatat` output used narrow time slots. `sys/stat.h`, `time.h`
and `sys/types.h` now share the RV32 types. Raw `stat` and `fstat` query
`statx` into a private kernel record and translate on success. Configured
musl still owns its own calls. Standalone `thrd_sleep` bridges the shared
time64 record to `clock_nanosleep_time64`; neither provider interprets
public padding as nanoseconds. No AArch32 repairs are included.

Compile `test/isa_qemu/virtual_rv32_stat.c` with `--target riscv32`,
`-DZEROCC_STAT_RUNTIME`, and use either a configured musl sysroot or
`-DZEROCC_STAT_RAW` and `ZERO_RT_RISCV32_A` for standalone linking. The
fixture expects `sample` (mode 0600, size 4294980001, atime in nanoseconds
2210000000123456789 and mtime 2230000000987654321) and `sample-link`
pointing to it; pass `sample` as the argument. `ZEROCC_STAT_TYPES_FIRST`
and `ZEROCC_STAT_TYPES_SECOND` check the two header orders. Compile
`virtual_rv32_time64_sleep.c` with `-DZEROCC_SLEEP_RUNTIME` and, for
standalone only, `-DZEROCC_SLEEP_RAW`; run under QEMU user mode. It checks
valid and out-of-range nanoseconds, dirty padding and an interrupted
sleep with a remainder. The error expectations distinguish raw negative
errno returns from musl's public APIs.

### Linux AArch32 time64 stat and sleep (Sprint 1241)

Unlike RV32, AArch32 musl has legacy symbols and time64 symbol redirects.
The virtual 152-byte record uses the musl field types and layout,
including the legacy timestamp slots and the full time64 fields. The
existing `stat`, `fstat` and `lstat` declarations emit their `__*_time64`
symbols. Configured musl keeps all three. Standalone implements the first
two using `statx`, and does not implement `lstat`. A new standalone
`__thrd_sleep_time64` entry shares the time64 sleep conversion with RV32.
The raw legacy stat and sleep symbols remain available to old objects.

Virtual `time.h` shares the same 16-byte `timespec` and binds its existing
functions to the musl time64 symbols. Existing `thrd_sleep`,
`cnd_timedwait` and the `pthread_cond_timedwait` declaration supplied by
the virtual threads header also redirect. The virtual `pthread.h` subset
still does not add a new timed-wait declaration. The virtual `struct tm`
is still smaller than musl's, so calendar tests of the redirects pad the
reentrant output buffer; they do not prove ordinary `struct tm` layout
parity. `difftime` emits `__difftime64` on both routes, but linking either
route without libgcc still finds musl's existing unresolved `__aeabi_l2d`.
No shim or provider change is included.

The `virtual_aarch32_stat.c` and `virtual_aarch32_time64_sleep.c` fixtures
use the same file and test defines as their RV32 counterparts. The sleep
fixture also checks an interrupted duration above the 32-bit range. Use
`ZEROCC_CALENDAR_RUNTIME`, `ZEROCC_CND_TIMED_RUNTIME` or
`ZEROCC_PTHREAD_TIMED_RUNTIME` for the corresponding configured return
checks, and `ZEROCC_DIFFTIME_SYMBOL` for the separate object-symbol check.
Use `-D_POSIX_C_SOURCE=200809L` for the configured calendar fixture;
`ZEROCC_PHYSICAL_PTHREAD` selects physical pthread types, and `-include`
with the physical musl threads header checks its sleep/condition ABI
without changing the default virtual-first `threads.h` policy.

### Linux struct tm layout (Sprint 1242)

The virtual record stopped at `tm_isdst` (36 bytes) on every target. Musl's
record also holds an offset and a zone pointer: 56 bytes on x86-64, AArch64
and RV64, 44 on AArch32 and RV32. A musl `gmtime_r` call with a virtual
`struct tm` destination wrote 16 bytes (LP64) or 8 bytes (ILP32) past the
object. The virtual Linux record now has the same layout, and the public
member names follow musl's feature macros. Symbol selection, providers and
bare-metal output are unchanged.

`test/isa_qemu/virtual_tm_layout.c` checks size, alignment and offsets.
`ZEROCC_TM_PUBLIC` checks the public names, and `ZEROCC_TM_RUNTIME` (with
`-D_POSIX_C_SOURCE=200809L`) runs `gmtime_r` and `localtime_r` against
guarded objects with `TZ=UTC`.

Found while testing, not fixed here: `_Generic` does not match a plain
`char` or `char *` struct member against its declared type, so the fixture
checks the zone member by width. This reproduces on Sprint 1241.

### Linux inttypes and directory-relative stat calls (Sprint 1347)

The virtual `inttypes.h` now declares `imaxabs`, `imaxdiv`, `strtoimax`,
`strtoumax`, `wcstoimax` and `wcstoumax` on Linux, from its own payload file.
`sys/stat.h` adds `fstatat`, `futimens`, `utimensat`, `mknod`, `mknodat` and
`lchmod` with musl's feature macros and AArch32 time64 symbol names.
`S_ISFIFO` and `S_ISCHR` had the wrong values and now match musl.

Musl supplies the definitions. The standalone `zero_rt` route of the cross
targets does not. `test/isa_qemu/virtual_inttypes_stat_at.c` checks
signatures on every target and runs the calls on x86-64, or elsewhere with
`-DZEROCC_MUSL_RUNTIME` and a musl toolchain.

Found while testing: the built-in `llabs`/`imaxabs` lowering was wrong for
64-bit values on AArch32 (fixed in Sprint 1348). Not fixed: virtual `intmax_t`/`int64_t` are
`long long` on LP64 where musl uses `long`.

## Sprint 1434: time.h and sys/time.h

Declared the 22 `time.h` and 7 `sys/time.h` names left in the unresolved
ledger. `struct timeval` was two `long`s, 8 bytes on ILP32 where musl has 16,
so musl's `gettimeofday` wrote past it on riscv32. The ledger went from 384 to
326 name/mode checks. Strict `-std=c11` still exposes `gmtime_r`,
`localtime_r`, `clock_gettime` and `nanosleep`, as before.

## Sprint 1444: signal.h and poll.h

Declared the 27 remaining musl `signal.h` functions and `ppoll` in `poll.h`,
split into `src/zero_cc/core/virtual_headers_signal.h` with musl feature
guards, musl-compatible `sigset_t`, `siginfo_t`, `struct sigaction`, and
`stack_t` layouts, and AArch32 `__sigtimedwait_time64`/`__ppoll_time64`
redirects. The unresolved ledger dropped from 326 to 270 name/mode checks.

## Sprint 1445: pthread.h

Declared the 76 remaining musl `pthread.h` functions, split into
`src/zero_cc/core/virtual_headers_pthread.h` with musl-compatible
`pthread_*_t` layouts (LP64 and ILP32) and AArch32 `__*_time64`
redirects. The unresolved ledger dropped from 270 to 118 name/mode checks.

## Sprint 1446: math.h long double

Declared the 59 remaining musl `long double` `math.h` functions and split
`math.h` into `src/zero_cc/core/virtual_headers_math.h`. The default virtual
unresolved ledger dropped from 118 to 0 name/mode checks (1,560 present,
46 exact exclusions, 0 unresolved).

## Sprint 1609: float.h values

Remeasured header tail, family batch 1: virtual `float.h` lacked
`FLT_TRUE_MIN`/`DBL_TRUE_MIN`/`LDBL_TRUE_MIN`, `FLT_ROUNDS`, and the
public `DEC32/64/128` names (only the `__DEC*__` predefines from
Sprint 1569 existed). The payload split into
`src/zero_cc/core/virtual_headers_float.h`; every value derives from
the preprocessor's `__FLT_/__DBL_/__LDBL_/__DEC*__` predefines, so the
header never re-derives a target limit. `FLT_ROUNDS` is the compiler
header's constant 1, as in GCC's `float.h`; musl's dynamic
`__flt_rounds()` form needs an fenv provider `zero_rt` lacks. The
decimal public names follow GCC's gating exactly (C23 or
`__STDC_WANT_DEC_FP__`/`__STDC_WANT_IEC_60559_DFP_EXT__`, x86-64
predefines only). The header-coverage gate now checks these values,
not just names.

## Sprint 1610: statx record

`STATX_*` constants already existed under `_GNU_SOURCE` (Sprint 1511), but
`struct statx`, `struct statx_timestamp`, and the `statx` declaration did
not, so the family was unusable from the virtual header. The virtual
`sys/stat.h` now carries musl's `_GNU_SOURCE` layout: 256-byte record,
16-byte timestamp, same offsets on LP64 and ILP32, declaration
`int statx(int, const char *__restrict, int, unsigned, struct statx *__restrict)`.
Fixed-width fields are spelled with builtin types because the payload has
no stdint. The header-coverage gate checks size/alignment/offsets/type/
constants on all five targets plus the bundled route, and
`test/jit/virtual_statx.c` calls it at runtime. zero_rt's private Linux
statx UAPI record in `zero_rt/linux/os.c` remains the internal translation
shape; this is the public header surface.

## Sprint 1611: ucontext record

There was no virtual `ucontext.h`; the default route fell back to host
glibc headers, which fail outright for cross targets
(`gnu/stubs-32.h: No such file or directory`). The virtual payload
(`virtual_headers_ucontext.h`) carries musl's per-target layouts:
x86-64/ARM put `uc_mcontext` before `uc_sigmask`, AArch64/RISC-V after it;
GNU/BSD mcontext forms expose `gregset_t`/`fpregset_t`/`struct sigcontext`
and `NGREG`, other feature modes keep musl's opaque form. Sizes:
x86-64 936, AArch64 4560, ARM 744, riscv64 960, riscv32 816.
`getcontext`/`makecontext`/`setcontext`/`swapcontext` are declared with
musl signatures. `ucontext.h` joins the configured-first list so a
selected sysroot keeps its physical ucontext+signal pair; the default
route is virtual on every target. Header coverage checks layout/type on
five targets plus bundled, in both signal include orders;
`test/jit/virtual_ucontext.c` checks layout/types address-only;
makecontext/swapcontext were run AOT against glibc manually.
Residual: musl ships the header without an implementation and
JIT/zero_rt have no context-call provider (`zerocc --run` reports
undefined `swapcontext`); the header surface is complete, the runtime
provider is a separate family. `sys/ucontext.h` aliases the payload.
