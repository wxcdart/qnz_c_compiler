# Vendored GCC gcc.dg cases (test corpus)

This directory holds six hand-picked GCC DejaGnu-style test cases
(`20030309-1.c`, `pr98304-1.c`, and `tree-ssa/pr105777.c`,
`tree-ssa/pr109938.c`, `tree-ssa/pr109986.c`, `tree-ssa/pr30314.c`),
vendored as a **test corpus only — never linked into compiler or runtime
binaries**. The cases keep their upstream `dg-do`/`dg-options`/`dg-final`
directives. All six are live torture tests: c-torture wrappers
`#include` them via relative `../../` paths (Sprint 1271's README wrongly
reported no in-tree consumer; corrected Sprint 1293):

- `20030309-1.c` ← `c-torture/compile/pr88423.c`
- `pr98304-1.c` ← `c-torture/execute/pr98304-2.c`
- `tree-ssa/pr105777.c` ← `c-torture/execute/pr105777.c`
- `tree-ssa/pr109938.c` ← `c-torture/execute/pr109938.c`
- `tree-ssa/pr109986.c` ← `c-torture/execute/pr109986.c`
- `tree-ssa/pr30314.c` ← `c-torture/execute/pr30314.c`

All six wrappers are class PASS in `test/torture/baseline.json` (the
compile wrapper at O0/O2-aot, the execute wrappers across 8 configs).
It carries no local patches.

## Provenance and version

**Version not recorded in tree; pinned snapshot.** The files are GCC
`gcc/testsuite/gcc.dg` cases (the `prNNNNN` names are GCC problem-report
numbers), but neither the GCC version nor the snapshot commit is recorded
anywhere in-tree, and no download URL is recorded. Record the commit here
on the first deliberate update.

## License

GPL-2.0-or-later, as part of GCC. Test corpus only — the license does
not reach the compiler or runtime binaries, which never link this code.

## Updating (deliberate only)

Upgrading changes live torture tests, so it is a deliberate update
requiring its own sprint re-verifying the torture baseline for the six
wrapper cases above (`make test-torture`), not a casual bump:

```sh
tools/toolchain/update_gcc_dg.sh --version <gcc-mirror-commit> \
  --sha256 <hex> --tarball <gcc.dg.tar.gz> --dry-run
tools/toolchain/update_gcc_dg.sh --version <gcc-mirror-commit> \
  --sha256 <hex> --tarball <gcc.dg.tar.gz>
```

The tarball's top directory must be `gcc.dg/` in the vendored layout.
The script verifies the caller-supplied SHA-256 fail-closed, reports the
diff against this tree, and replaces it wholesale (preserving this
README). Record the snapshot commit in this README in the same change.
