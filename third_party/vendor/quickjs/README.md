# Vendored QuickJS-NG (smoke corpus)

This directory holds a subset of the QuickJS-NG JavaScript engine sources
(the 20 engine files: `quickjs.c`/`quickjs.h`, `libregexp`, `libunicode`,
`dtoa`, and their headers), vendored as a **smoke corpus, not a runtime
dependency**: nothing in the compiler or zero_rt links QuickJS.
[`tools/verify/quickjs_smoke.py`](../../../tools/verify/quickjs_smoke.py)
(`make test-quickjs-smoke`) builds QuickJS-NG with zerocc at -O0/-O2
against the bundled sysroot as a real-world C test. It is **not a fork**
and carries no local patches.

## Provenance and version

**QuickJS-NG 0.16.2**: the `QJS_VERSION_MAJOR/MINOR/PATCH` macros in
`quickjs.h` read 0.16.2, and the smoke gate pins the same version with
`QUICKJS_URL = https://github.com/quickjs-ng/quickjs/archive/refs/tags/v0.16.2.tar.gz`
and `QUICKJS_SHA256` in `tools/verify/quickjs_smoke.py`. Only the engine
subset listed above is vendored; the smoke gate downloads the pinned
upstream tarball for the full tree it builds.

## License

MIT-style permissive license (Fabrice Bellard, Charlie Gordon, and the
QuickJS-NG contributors); the full text is in the header of `quickjs.h`.

## Updating (deliberate only)

Upgrading QuickJS changes the smoke test itself, so it is a deliberate
update requiring its own sprint with smoke re-verification, not a casual
bump:

```sh
tools/toolchain/update_quickjs.sh --version <x.y.z> --sha256 <hex> --dry-run
tools/toolchain/update_quickjs.sh --version <x.y.z> --sha256 <hex>
make test-quickjs-smoke
```

The script downloads the quickjs-ng GitHub tag archive (or takes
`--tarball`/`--url`), verifies the caller-supplied SHA-256 fail-closed,
validates the extracted `QJS_VERSION_*` macros against `--version`,
stages only the currently vendored file subset, reports the diff,
replaces this tree wholesale (preserving this README), and rewrites the
version/URL/SHA-256 pins in `tools/verify/quickjs_smoke.py`.
