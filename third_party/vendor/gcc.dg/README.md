# Vendored GCC gcc.dg cases (test corpus)

This directory holds six hand-picked GCC DejaGnu-style test cases
(`20030309-1.c`, `pr98304-1.c`, and `tree-ssa/pr105777.c`,
`tree-ssa/pr109938.c`, `tree-ssa/pr109986.c`, `tree-ssa/pr30314.c`),
vendored as a **test corpus only — never linked into compiler or runtime
binaries**. The cases keep their upstream `dg-do`/`dg-options`/`dg-final`
directives. No in-tree consumer of these files was found when this README
was written (Sprint 1271); they date from the repository's initial commit
and are kept as reference cases. It carries no local patches.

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

Upgrading changes the test itself, so it is a deliberate update requiring
its own sprint re-verifying whatever consumes the cases, not a casual
bump:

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
