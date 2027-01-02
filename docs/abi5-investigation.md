# The five x86-64 ABI interop failures (Sprint 1624)

## Finding

None of the five is shown to be a ZeroCC ABI bug. All five fail in the
GCC-only control build on a host whose `gcc` is 11.4, before ZeroCC is
involved. With GCC 15.3 as the reference (`ABI_INTEROP_GCC`), the matrix is
47/48 with one skip (`s27_decimal`, that GCC has no decimal float), and all
five pass in both directions at -O0, -O1 and -O2. Hosted CI runs the matrix
with the Ubuntu 24.04 system GCC.

| Scenario | What GCC 11.4 does in the control build |
| :--- | :--- |
| `s20_vzeroupper` | builds, but `gc_run` prints 28.00 where 0.00 is expected (upper YMM lanes left dirty by the GCC-built provider) |
| `s21_float16` | `_Float16` is not supported on this target |
| `s21_halfvar` | `_Float16` and the `f16` suffix are not supported |
| `s26_bf16` | unknown type `__bf16` |
| `s31_long_double_snan` | link failure, no `__builtin_issignaling` |

## Extra probes

Split translation units, ZeroCC against GCC 15.3, both directions, -O0 to -O2:
`_Float16` and `__bf16` returns, ninth (stack) argument and two-member records,
variadic `_Float16` with 2 and 9 arguments, and an 80-bit signaling NaN passed
and returned as `long double`. Payloads were subnormal, 1.0, -0.0, quiet NaN
and signaling NaN.

One difference: a `_Float16` signaling NaN `0x7d00` arrives as `0x7d01` when
ZeroCC is the caller (stack argument and record; the register return is
unchanged) or when a ZeroCC callee reads it with `va_arg`. Every other value
matched, including `__bf16` signaling NaN and the `long double` bytes. The
cause has not been traced.

## Proposed fixes (not applied)

1. `tools/verify/abi_interop.py`: probe the reference GCC for `_Float16`,
   `__bf16` and `__builtin_issignaling` and print `[skip]` for scenarios it
   cannot build, as it already does for decimal float. `s20` needs its
   expectation tied to a GCC version, or a provider that GCC 11 also clears.
2. Local gate runs: use GCC 12 or newer, preferably the Bootlin GCC 15.
3. Do not wire a hook that requires exactly these five to fail. It would fail
   wherever they pass, including hosted CI.
4. Trace the `_Float16` signaling NaN change under its own claim.

## Follow-up (Sprint 1631)

The hook in the plan above was dropped. `abi_interop.py` instead probes the
reference GCC and prints `[skip]` for these five when it cannot run them:
feature probes for `_Float16`, `__bf16` and `__builtin_issignaling`, and a
minimum major of 13 for `s20_vzeroupper` (11.4 mismatches, 13 on hosted CI and
15.3 match, 12 unverified). With GCC 11.4: 43 ok, 5 skipped. With GCC 15.3:
47 ok, 1 skipped (`s27_decimal`).
