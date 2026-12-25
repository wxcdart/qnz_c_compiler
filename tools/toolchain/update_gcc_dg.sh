#!/bin/bash
# update_gcc_dg.sh -- deliberately update the vendored gcc.dg test files.
#
# DELIBERATE UPDATE ONLY: gcc.dg is a hand-picked test corpus (six GCC
# DejaGnu-style cases; provenance/version not recorded in-tree, see
# third_party/vendor/gcc.dg/README.md). Upgrading changes the test
# itself, so it requires its own sprint re-verifying whatever consumes
# the cases, not a casual bump.
#
# Takes a local --tarball (or --url https://...; no download URL is
# recorded in-tree) whose top directory is gcc.dg/ holding the case
# files in the vendored layout, verifies it against a caller-supplied
# SHA-256 (fail-closed: no checksum, no update), reports the diff
# against the vendored tree, and replaces it wholesale (no local
# patches; our README.md is preserved). --version is the gcc-mirror
# commit the snapshot came from; record it in the README on update.
#
# Usage:
#   update_gcc_dg.sh --version <commit> --sha256 <hex> --tarball PATH
#                    [--dry-run] [--url URL] [--report FILE]

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
VENDOR_DIR="$REPO_ROOT/third_party/vendor/gcc.dg"

VERSION=""; SHA256=""; DRY_RUN=0; TARBALL=""; REPORT=""; URL=""
while [ $# -gt 0 ]; do case "$1" in
  --version) VERSION="$2"; shift 2;;
  --sha256) SHA256="$2"; shift 2;;
  --dry-run) DRY_RUN=1; shift;;
  --tarball) TARBALL="$2"; shift 2;;
  --url) URL="$2"; shift 2;;
  --report) REPORT="$2"; shift 2;;
  -h|--help) grep '^# ' "$0" | sed 's/^# //'; exit 0;;
  *) echo "unknown arg: $1" >&2; exit 2;;
esac; done

[ -n "$VERSION" ] || { echo "need --version <gcc-mirror-commit>" >&2; exit 2; }
[ -n "$SHA256" ] || { echo "need --sha256 <hex> (fail-closed: no checksum, no update)" >&2; exit 2; }
echo "$VERSION" | grep -Eq '^[0-9a-f]{7,40}$' \
  || { echo "bad version: $VERSION" >&2; exit 2; }
SHA256="$(echo "$SHA256" | tr 'A-F' 'a-f')"
echo "$SHA256" | grep -Eq '^[0-9a-f]{64}$' \
  || { echo "bad sha256: $SHA256" >&2; exit 2; }
[ -d "$VENDOR_DIR" ] || { echo "no vendored tree at $VENDOR_DIR" >&2; exit 1; }

# Vendored snapshot commit is not recorded in-tree; nothing to compare.
OLD_VERSION=""

echo "vendored gcc.dg: ${OLD_VERSION:-not recorded} ($VENDOR_DIR)"
echo "target gcc.dg:   $VERSION"

if [ "$DRY_RUN" -eq 0 ]; then
  dirty="$(cd "$REPO_ROOT" && git status --porcelain -- \
    "third_party/vendor/gcc.dg")"
  [ -z "$dirty" ] || { echo "dirty paths would be overwritten:" >&2; echo "$dirty" >&2; exit 1; }
fi

WORK="$(mktemp -d /tmp/gcc_dg_update.XXXXXX)"
trap 'rm -rf "$WORK"' EXIT

if [ -n "$TARBALL" ]; then
  [ -f "$TARBALL" ] || { echo "tarball not found: $TARBALL" >&2; exit 1; }
  cp "$TARBALL" "$WORK/pkg.tar.gz"
elif [ -n "$URL" ]; then
  echo "downloading $URL"
  curl --fail --silent --show-error --location --retry 2 \
    --proto '=https' --proto-redir '=https' --connect-timeout 15 --max-time 300 \
    --output "$WORK/pkg.tar.gz" "$URL"
else
  echo "no download URL is recorded in-tree for gcc.dg; pass --tarball PATH (or --url https://...)" >&2
  exit 2
fi
echo "$SHA256  $WORK/pkg.tar.gz" | sha256sum --check --status \
  || { echo "SHA-256 mismatch; refusing" >&2; exit 1; }
echo "sha256 verified"

mkdir -p "$WORK/extract" "$WORK/staged"
tar -xzf "$WORK/pkg.tar.gz" -C "$WORK/extract"
SRC="$WORK/extract/gcc.dg"
[ -d "$SRC" ] || { echo "tarball has no gcc.dg/ top directory" >&2; exit 1; }
cp -a "$SRC/." "$WORK/staged/"
rm -f "$WORK/staged/README.md"
[ -n "$(find "$WORK/staged" -name '*.c' -print -quit)" ] \
  || { echo "staged tree contains no .c cases" >&2; exit 1; }

DIFF_OUT="$WORK/diff.txt"
diff -qr -x README.md "$VENDOR_DIR" "$WORK/staged" > "$DIFF_OUT" || true
added=$(grep -c "^Only in $WORK/staged" "$DIFF_OUT" || true)
removed=$(grep -c "^Only in $VENDOR_DIR" "$DIFF_OUT" || true)
changed=$(grep -c "^Files .* differ$" "$DIFF_OUT" || true)
echo "diff vs vendored gcc.dg: $added added, $removed removed, $changed changed"
if [ -s "$DIFF_OUT" ]; then
  sed -e "s|$VENDOR_DIR|old|g" -e "s|$WORK/staged|new|g" "$DIFF_OUT"
fi
if [ -n "$REPORT" ]; then
  {
    echo "gcc.dg -> $VERSION diff"
    echo "$added added, $removed removed, $changed changed"
    sed -e "s|$VENDOR_DIR|old|g" -e "s|$WORK/staged|new|g" "$DIFF_OUT"
  } > "$REPORT"
  echo "report written to $REPORT"
fi

if [ "$DRY_RUN" -eq 1 ]; then
  echo "dry run: would replace $VENDOR_DIR (preserving README.md)"
  echo "dry run: commit $VERSION would be recorded in third_party/vendor/gcc.dg/README.md (manual)"
  echo "dry run: nothing modified"
  exit 0
fi

cp "$VENDOR_DIR/README.md" "$WORK/README.md"
rm -rf "$VENDOR_DIR"
mv "$WORK/staged" "$VENDOR_DIR"
mv "$WORK/README.md" "$VENDOR_DIR/README.md"
echo "vendored tree replaced: $VENDOR_DIR"
echo "record commit $VERSION in third_party/vendor/gcc.dg/README.md before landing"
echo "gcc.dg updated -> $VERSION"
echo "next: re-verify the gcc.dg consumers and record the commit in the README."
