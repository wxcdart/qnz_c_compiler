# Vendored GCC c-torture (test corpus)

This directory holds the GCC `gcc.c-torture` test suite, vendored as a
**test corpus only — never linked into compiler or runtime binaries**.
[`tools/verify/torture_run.py`](../../../tools/verify/torture_run.py)
(`make test-torture`) drives it against a gcc-15 reference and the
ratcheting baseline `test/torture/baseline.json`; see
[`docs/okf/c-torture-gate.md`](../../../docs/okf/c-torture-gate.md) for
the gate design. Layout: `compile/` and `execute/` are the active corpus
(~3,940 tests); `compat/` and `unsorted/` are vendored but excluded from
the gate. Six wrappers (`compile/pr88423.c`, `execute/pr98304-2.c`,
`execute/pr105777.c`, `execute/pr109938.c`, `execute/pr109986.c`,
`execute/pr30314.c`) `#include` cases from the sibling vendored
[`gcc.dg/`](../gcc.dg/README.md) tree via relative `../../` paths, so a
gcc.dg update changes live torture tests and needs baseline
re-verification for those wrappers. It carries no local patches.

## Provenance and version

Snapshot of **gcc-mirror commit `442eb35f4d2ed59a7977bf4f93a2e2545a5b451c`**
(pinned as `corpus_commit` in `tools/verify/torture_run.py`), i.e. GCC's
`gcc/testsuite/gcc.c-torture` renamed to `c-torture/`. No download URL is
recorded in-tree.

## License

GPL-2.0-or-later, as part of GCC; individual test files carry their own
copyright headers. Test corpus only — the license does not reach the
compiler or runtime binaries, which never link this code.

## Updating (deliberate only)

Upgrading the corpus changes the test itself: new, removed, and changed
cases shift the baseline. It therefore requires its own sprint with a
full `make test-torture` run and an intentional baseline re-ratchet, not
a casual bump:

```sh
tools/toolchain/update_c_torture.sh --version <gcc-mirror-commit> \
  --sha256 <hex> --tarball <c-torture.tar.gz> --dry-run
tools/toolchain/update_c_torture.sh --version <gcc-mirror-commit> \
  --sha256 <hex> --tarball <c-torture.tar.gz>
make test-torture
```

The tarball's top directory must be `c-torture/` in the vendored layout
(`compile/`, `execute/`, `compat/`, `unsorted/`). The script verifies
the caller-supplied SHA-256 fail-closed, reports the diff against this
tree, replaces it wholesale (preserving this README), and rewrites the
`corpus_commit` pins in `tools/verify/torture_run.py`.
