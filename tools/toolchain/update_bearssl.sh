#!/bin/bash
# update_bearssl.sh -- deliberately update the vendored BearSSL smoke corpus.
#
# DELIBERATE UPDATE ONLY: BearSSL is a smoke corpus, not a runtime
# dependency (tools/verify/bearssl_smoke.py builds it as a real-world C
# test). Upgrading changes the test itself, so it requires its own sprint
# with smoke re-verification (make test-bearssl-smoke), not a casual bump.
#
# Downloads https://bearssl.org/bearssl-<version>.tar.gz (or takes a local
# --tarball / --url), verifies it against a caller-supplied SHA-256
# (fail-closed: no checksum, no update), stages the vendored layout
# (upstream inc/ + src/ merged flat, as vendored), reports the diff
# against the vendored tree, replaces it wholesale (no local patches;
# our README.md is preserved), and rewrites the pinned version/URL/SHA-256
# in tools/verify/bearssl_smoke.py. See third_party/vendor/bearssl/README.md.
#
# Usage:
#   update_bearssl.sh --version <x.y> --sha256 <hex> [--dry-run]
#                     [--tarball PATH] [--url URL] [--report FILE]

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
VENDOR_DIR="$REPO_ROOT/third_party/vendor/bearssl"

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

[ -n "$VERSION" ] || { echo "need --version <x.y>" >&2; exit 2; }
[ -n "$SHA256" ] || { echo "need --sha256 <hex> (fail-closed: no checksum, no update)" >&2; exit 2; }
echo "$VERSION" | grep -Eq '^[0-9]+\.[0-9]+(\.[0-9]+)?$' \
  || { echo "bad version: $VERSION" >&2; exit 2; }
SHA256="$(echo "$SHA256" | tr 'A-F' 'a-f')"
echo "$SHA256" | grep -Eq '^[0-9a-f]{64}$' \
  || { echo "bad sha256: $SHA256" >&2; exit 2; }
[ -d "$VENDOR_DIR" ] || { echo "no vendored tree at $VENDOR_DIR" >&2; exit 1; }

# Current vendored version is pinned in the smoke gate, not in the tree.
OLD_VERSION="$(sed -n 's/^BEARSSL_UPSTREAM_VERSION = "\(.*\)"/\1/p' \
  "$REPO_ROOT/tools/verify/bearssl_smoke.py")"

echo "vendored BearSSL: $OLD_VERSION ($VENDOR_DIR)"
echo "target BearSSL:   $VERSION"
if [ -n "$OLD_VERSION" ] && [ "$VERSION" = "$OLD_VERSION" ] && [ "$DRY_RUN" -eq 0 ]; then
  echo "already at $VERSION; nothing to do (use --dry-run to verify a tarball)" >&2
  exit 1
fi

if [ "$DRY_RUN" -eq 0 ]; then
  dirty="$(cd "$REPO_ROOT" && git status --porcelain -- \
    "third_party/vendor/bearssl" "tools/verify/bearssl_smoke.py")"
  [ -z "$dirty" ] || { echo "dirty paths would be overwritten:" >&2; echo "$dirty" >&2; exit 1; }
fi

WORK="$(mktemp -d /tmp/bearssl_update.XXXXXX)"
trap 'rm -rf "$WORK"' EXIT

if [ -n "$TARBALL" ]; then
  [ -f "$TARBALL" ] || { echo "tarball not found: $TARBALL" >&2; exit 1; }
  cp "$TARBALL" "$WORK/pkg.tar.gz"
else
  [ -n "$URL" ] || URL="https://bearssl.org/bearssl-$VERSION.tar.gz"
  echo "downloading $URL"
  curl --fail --silent --show-error --location --retry 2 \
    --proto '=https' --proto-redir '=https' --connect-timeout 15 --max-time 300 \
    --output "$WORK/pkg.tar.gz" "$URL"
fi
echo "$SHA256  $WORK/pkg.tar.gz" | sha256sum --check --status \
  || { echo "SHA-256 mismatch; refusing" >&2; exit 1; }
echo "sha256 verified"

mkdir -p "$WORK/extract" "$WORK/staged"
tar -xzf "$WORK/pkg.tar.gz" -C "$WORK/extract"
SRC="$WORK/extract/bearssl-$VERSION"
[ -d "$SRC" ] || { echo "tarball has no bearssl-$VERSION/ top directory" >&2; exit 1; }
if [ -d "$SRC/inc" ] && [ -d "$SRC/src" ]; then
  cp -a "$SRC/inc/." "$WORK/staged/"
  cp -a "$SRC/src/." "$WORK/staged/"
else
  cp -a "$SRC/." "$WORK/staged/"
fi
rm -f "$WORK/staged/README.md"
[ -f "$WORK/staged/bearssl.h" ] && [ -f "$WORK/staged/inner.h" ] \
  || { echo "staged tree missing bearssl.h or inner.h" >&2; exit 1; }

DIFF_OUT="$WORK/diff.txt"
diff -qr -x README.md "$VENDOR_DIR" "$WORK/staged" > "$DIFF_OUT" || true
added=$(grep -c "^Only in $WORK/staged" "$DIFF_OUT" || true)
removed=$(grep -c "^Only in $VENDOR_DIR" "$DIFF_OUT" || true)
changed=$(grep -c "^Files .* differ$" "$DIFF_OUT" || true)
echo "diff vs vendored BearSSL $OLD_VERSION: $added added, $removed removed, $changed changed"
if [ -s "$DIFF_OUT" ]; then
  sed -e "s|$VENDOR_DIR|old|g" -e "s|$WORK/staged|new|g" "$DIFF_OUT"
fi
if [ -n "$REPORT" ]; then
  {
    echo "BearSSL $OLD_VERSION -> $VERSION diff"
    echo "$added added, $removed removed, $changed changed"
    sed -e "s|$VENDOR_DIR|old|g" -e "s|$WORK/staged|new|g" "$DIFF_OUT"
  } > "$REPORT"
  echo "report written to $REPORT"
fi

if [ "$DRY_RUN" -eq 1 ]; then
  echo "dry run: would replace $VENDOR_DIR (preserving README.md)"
  echo "dry run: would rewrite BEARSSL_UPSTREAM_* pins in tools/verify/bearssl_smoke.py"
  echo "dry run: nothing modified"
  exit 0
fi

cp "$VENDOR_DIR/README.md" "$WORK/README.md"
rm -rf "$VENDOR_DIR"
mv "$WORK/staged" "$VENDOR_DIR"
mv "$WORK/README.md" "$VENDOR_DIR/README.md"
echo "vendored tree replaced: $VENDOR_DIR"

sed -i -e "s/^BEARSSL_UPSTREAM_VERSION = \".*\"/BEARSSL_UPSTREAM_VERSION = \"$VERSION\"/" \
       -e "s|^BEARSSL_UPSTREAM_URL = \".*\"|BEARSSL_UPSTREAM_URL = \"https://bearssl.org/bearssl-$VERSION.tar.gz\"|" \
  "$REPO_ROOT/tools/verify/bearssl_smoke.py"
python3 - "$REPO_ROOT/tools/verify/bearssl_smoke.py" "$SHA256" <<'INNER'
import re, sys
p, sha = sys.argv[1], sys.argv[2]
s = open(p).read()
s2 = re.sub(r'(BEARSSL_UPSTREAM_SHA256 = \(\n\s*")[0-9a-f]{64}(")',
            r'\g<1>' + sha + r'\g<2>', s)
assert s2 != s, "BEARSSL_UPSTREAM_SHA256 pin not found"
open(p, "w").write(s2)
INNER
echo "rewrote tools/verify/bearssl_smoke.py pins"
echo "BearSSL updated $OLD_VERSION -> $VERSION"
echo "next: run make test-bearssl-smoke and record the result in the update sprint."
