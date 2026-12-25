#!/bin/bash
# update_ryu.sh -- update the vendored Ryu float-formatting sources.
#
# Ryu IS a real runtime dependency: zero_rt compiles ryu/d2s.c and
# ryu/d2fixed.c into every target runtime for printf float conversions.
# There are no local patches, so replacement is wholesale (our README.md
# is preserved). The vendored snapshot's upstream version is not recorded
# in-tree (see third_party/vendor/ryu/README.md), so this script cannot
# refuse a same-version run; the first real update should record the new
# version in that README.
#
# Takes a local --tarball (or --url https://...; no download URL is
# recorded in-tree), verifies it against a caller-supplied SHA-256
# (fail-closed: no checksum, no update), validates the extracted tree,
# reports the diff against the vendored tree, and replaces it. The
# tarball must contain a single top directory holding ryu/ plus
# LICENSE-Apache2 and LICENSE-Boost (the upstream repo layout).
#
# Usage:
#   update_ryu.sh --version <x.y.z> --sha256 <hex> --tarball PATH
#                 [--dry-run] [--url URL] [--report FILE]
#
# After a real run, before landing: make test, make test-driver, and the
# float-formatting coverage (printf %f/%e/%g) on the exact tree.

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
VENDOR_DIR="$REPO_ROOT/third_party/vendor/ryu"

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

[ -n "$VERSION" ] || { echo "need --version <x.y.z>" >&2; exit 2; }
[ -n "$SHA256" ] || { echo "need --sha256 <hex> (fail-closed: no checksum, no update)" >&2; exit 2; }
echo "$VERSION" | grep -Eq '^[0-9]+\.[0-9]+\.[0-9]+([._-][A-Za-z0-9]+)?$' \
  || { echo "bad version: $VERSION" >&2; exit 2; }
SHA256="$(echo "$SHA256" | tr 'A-F' 'a-f')"
echo "$SHA256" | grep -Eq '^[0-9a-f]{64}$' \
  || { echo "bad sha256: $SHA256" >&2; exit 2; }
[ -d "$VENDOR_DIR" ] || { echo "no vendored tree at $VENDOR_DIR" >&2; exit 1; }

# Vendored version is not recorded in-tree; nothing to compare against.
OLD_VERSION=""

echo "vendored Ryu: ${OLD_VERSION:-not recorded} ($VENDOR_DIR)"
echo "target Ryu:   $VERSION"

if [ "$DRY_RUN" -eq 0 ]; then
  dirty="$(cd "$REPO_ROOT" && git status --porcelain -- \
    "third_party/vendor/ryu")"
  [ -z "$dirty" ] || { echo "dirty paths would be overwritten:" >&2; echo "$dirty" >&2; exit 1; }
fi

WORK="$(mktemp -d /tmp/ryu_update.XXXXXX)"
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
  echo "no download URL is recorded in-tree for Ryu; pass --tarball PATH (or --url https://...)" >&2
  exit 2
fi
echo "$SHA256  $WORK/pkg.tar.gz" | sha256sum --check --status \
  || { echo "SHA-256 mismatch; refusing" >&2; exit 1; }
echo "sha256 verified"

mkdir -p "$WORK/extract" "$WORK/staged"
tar -xzf "$WORK/pkg.tar.gz" -C "$WORK/extract"
SRC="$(find "$WORK/extract" -mindepth 1 -maxdepth 1 -type d | head -1)"
[ -n "$SRC" ] && [ -d "$SRC/ryu" ] \
  || { echo "tarball has no <top>/ryu/ directory" >&2; exit 1; }
cp -a "$SRC/ryu" "$WORK/staged/ryu"
for f in LICENSE-Apache2 LICENSE-Boost; do
  [ -f "$SRC/$f" ] || { echo "extracted tree missing $f" >&2; exit 1; }
  cp -a "$SRC/$f" "$WORK/staged/$f"
done
[ -f "$WORK/staged/ryu/ryu.h" ] && [ -f "$WORK/staged/ryu/d2s.c" ] \
  && [ -f "$WORK/staged/ryu/d2fixed.c" ] \
  || { echo "staged tree missing ryu.h, d2s.c, or d2fixed.c" >&2; exit 1; }

DIFF_OUT="$WORK/diff.txt"
diff -qr -x README.md "$VENDOR_DIR" "$WORK/staged" > "$DIFF_OUT" || true
added=$(grep -c "^Only in $WORK/staged" "$DIFF_OUT" || true)
removed=$(grep -c "^Only in $VENDOR_DIR" "$DIFF_OUT" || true)
changed=$(grep -c "^Files .* differ$" "$DIFF_OUT" || true)
echo "diff vs vendored Ryu: $added added, $removed removed, $changed changed"
if [ -s "$DIFF_OUT" ]; then
  sed -e "s|$VENDOR_DIR|old|g" -e "s|$WORK/staged|new|g" "$DIFF_OUT"
fi
if [ -n "$REPORT" ]; then
  {
    echo "Ryu -> $VERSION diff"
    echo "$added added, $removed removed, $changed changed"
    sed -e "s|$VENDOR_DIR|old|g" -e "s|$WORK/staged|new|g" "$DIFF_OUT"
  } > "$REPORT"
  echo "report written to $REPORT"
fi

if [ "$DRY_RUN" -eq 1 ]; then
  echo "dry run: would replace $VENDOR_DIR (preserving README.md)"
  echo "dry run: version $VERSION would be recorded in third_party/vendor/ryu/README.md (manual)"
  echo "dry run: nothing modified"
  exit 0
fi

cp "$VENDOR_DIR/README.md" "$WORK/README.md"
rm -rf "$VENDOR_DIR"
mv "$WORK/staged" "$VENDOR_DIR"
mv "$WORK/README.md" "$VENDOR_DIR/README.md"
echo "vendored tree replaced: $VENDOR_DIR"
echo "record version $VERSION in third_party/vendor/ryu/README.md before landing"
echo "Ryu updated -> $VERSION"
echo "next: make test, make test-driver, float-formatting coverage; record the version in the README."
