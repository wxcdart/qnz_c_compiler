# Vendored BearSSL (smoke corpus)

This directory holds the BearSSL TLS/crypto library sources, vendored as a
**smoke corpus, not a runtime dependency**: nothing in the compiler or
zero_rt links BearSSL. [`tools/verify/bearssl_smoke.py`](../../../tools/verify/bearssl_smoke.py)
(`make test-bearssl-smoke`) builds every vendored `.c` file with zerocc at
-O0/-O2/-O3 and runs a crypto/PEM/TLS harness against it, as a real-world C
test. It is **not a fork** and carries no local patches.

## Provenance and version

**BearSSL 0.6**, pinned in the smoke gate (`BEARSSL_UPSTREAM_VERSION`,
`BEARSSL_UPSTREAM_URL = https://bearssl.org/bearssl-0.6.tar.gz`, and
`BEARSSL_UPSTREAM_SHA256` in `tools/verify/bearssl_smoke.py`); the version
is not recorded inside this tree itself. The vendored layout is the
upstream `inc/` headers and `src/` sources merged flat into this
directory. The smoke gate also downloads the pinned upstream tarball to
run BearSSL's own crypto test suites; the vendored tree is what zerocc
compiles.

## License

MIT-style permissive license, Copyright (c) 2016 Thomas Pornin; the full
text is in the header of every vendored file (e.g. `bearssl.h`).

## Updating (deliberate only)

Upgrading BearSSL changes the smoke test itself, so it is a deliberate
update requiring its own sprint with smoke re-verification, not a casual
bump:

```sh
tools/toolchain/update_bearssl.sh --version <x.y> --sha256 <hex> --dry-run
tools/toolchain/update_bearssl.sh --version <x.y> --sha256 <hex>
make test-bearssl-smoke
```

The script downloads the release tarball from bearssl.org (or takes
`--tarball`/`--url`), verifies the caller-supplied SHA-256 fail-closed,
stages the merged `inc/`+`src/` layout, reports the diff against this
tree, replaces it wholesale (preserving this README), and rewrites the
version/URL/SHA-256 pins in `tools/verify/bearssl_smoke.py`.
