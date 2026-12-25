# Ryū (vendored)

Shortest/correctly-rounded decimal conversion for `double`/`float`, by
Ulf Adams. Vendored from https://github.com/ulfjack/ryu (dual-licensed
Apache-2.0 OR Boost-1.0 — see `LICENSE-Apache2` / `LICENSE-Boost`).

The zero-rt plan noted "MIT"; the actual license is Apache-2.0/Boost
(equally permissive for our use).

Used by zero_rt's `printf` float conversions:
- `d2fixed_buffered(d, precision, buf)` → correctly-rounded `%f`
- `d2exp_buffered(d, precision, buf)` → correctly-rounded `%e` (and the
  digit source for `%g`)
- `d2s_buffered_n(d, buf)` → shortest round-trip (future `zeroc_dtoa`)

Compile the `*.c` files straight into zero_rt (they are plain C99; the
128-bit arithmetic is portable `umul128`, no `__int128` needed).

## Provenance and version

Vendored from https://github.com/ulfjack/ryu (the `ryu/` sources plus
`LICENSE-Apache2` / `LICENSE-Boost`; this README is ours). **Version not
recorded in tree; pinned snapshot** — no upstream version or download URL
is recorded anywhere in-tree. Record the version here on the first
deliberate update. Unlike the smoke/test corpora (bearssl, quickjs,
c-torture, gcc.dg), Ryu **is** a runtime dependency: the Makefile
compiles `ryu/d2s.c` and `ryu/d2fixed.c` into every target's zero_rt
archive, and `zero_rt/core/stdio.c` includes `ryu/ryu.h`. No local
patches.

## Updating

```sh
tools/toolchain/update_ryu.sh --version <x.y.z> --sha256 <hex> \
  --tarball <ryu.tar.gz> --dry-run
tools/toolchain/update_ryu.sh --version <x.y.z> --sha256 <hex> \
  --tarball <ryu.tar.gz>
```

The tarball must contain a single top directory holding `ryu/` plus
`LICENSE-Apache2` and `LICENSE-Boost` (the upstream repo layout); no
download URL is recorded in-tree, so pass `--tarball` (or `--url`). The
script verifies the caller-supplied SHA-256 fail-closed, validates the
extracted tree, reports the diff, and replaces this tree wholesale
(preserving this README). Before landing an update: record the new
version above, then `make test`, `make test-driver`, and the
float-formatting coverage (printf `%f`/`%e`/`%g`) on the exact tree.
