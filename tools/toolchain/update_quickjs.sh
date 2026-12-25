#!/bin/bash
# update_quickjs.sh -- deliberately update the vendored QuickJS smoke corpus.
#
# DELIBERATE UPDATE ONLY: QuickJS-NG is a smoke corpus, not a runtime
# dependency (tools/verify/quickjs_smoke.py builds it as a real-world C
# test). Upgrading changes the test itself, so it requires its own sprint
# with smoke re-verification (make test-quickjs-smoke), not a casual bump.
#
# Downloads the quickjs-ng GitHub tag archive (or takes a local --tarball
# / --url), verifies it against a caller-supplied SHA-256 (fail-closed:
# no checksum, no update), validates the QJS_VERSION_* macros in the
# extracted quickjs.h against --version, stages only the currently
# vendored file subset, reports the diff, replaces the vendored tree
# wholesale (no local patches; our README.md is preserved), and rewrites
# the pinned version/URL/SHA-256 in tools/verify/quickjs_smoke.py.
# See third_party/vendor/quickjs/README.md.
#
# Usage:
#   update_quickjs.sh --version <x.y.z> --sha256 <hex> [--dry-run]
#                     [--tarball PATH] [--url URL] [--report FILE]

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
VENDOR_DIR="$REPO_ROOT/third_party/vendor/quickjs"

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
echo "$VERSION" | grep -Eq '^[0-9]+\.[0-9]+\.[0-9]+$' \
  || { echo "bad version: $VERSION" >&2; exit 2; }
SHA256="$(echo "$SHA256" | tr 'A-F' 'a-f')"
echo "$SHA256" | grep -Eq '^[0-9a-f]{64}$' \
  || { echo "bad sha256: $SHA256" >&2; exit 2; }
[ -d "$VENDOR_DIR" ] || { echo "no vendored tree at $VENDOR_DIR" >&2; exit 1; }

# Current vendored version from the QJS_VERSION_* macros in quickjs.h.
OLD_VERSION="$(awk '/^#define QJS_VERSION_MAJOR/{a=$3} /^#define QJS_VERSION_MINOR/{b=$3} /^#define QJS_VERSION_PATCH/{c=$3} END{print a"."b"."c}' \
  "$VENDOR_DIR/quickjs.h")"

echo "vendored QuickJS: $OLD_VERSION ($VENDOR_DIR)"
echo "target QuickJS:   $VERSION"
if [ -n "$OLD_VERSION" ] && [ "$VERSION" = "$OLD_VERSION" ] && [ "$DRY_RUN" -eq 0 ]; then
  echo "already at $VERSION; nothing to do (use --dry-run to verify a tarball)" >&2
  exit 1
fi

if [ "$DRY_RUN" -eq 0 ]; then
  dirty="$(cd "$REPO_ROOT" && git status --porcelain -- \
    "third_party/vendor/quickjs" "tools/verify/quickjs_smoke.py")"
  [ -z "$dirty" ] || { echo "dirty paths would be overwritten:" >&2; echo "$dirty" >&2; exit 1; }
fi

WORK="$(mktemp -d /tmp/quickjs_update.XXXXXX)"
trap 'rm -rf "$WORK"' EXIT

if [ -n "$TARBALL" ]; then
  [ -f "$TARBALL" ] || { echo "tarball not found: $TARBALL" >&2; exit 1; }
  cp "$TARBALL" "$WORK/pkg.tar.gz"
else
  [ -n "$URL" ] || URL="https://github.com/quickjs-ng/quickjs/archive/refs/tags/v$VERSION.tar.gz"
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
SRC="$WORK/extract/quickjs-$VERSION"
[ -d "$SRC" ] || { echo "tarball has no quickjs-$VERSION/ top directory" >&2; exit 1; }
NEW_VERSION="$(awk '/^#define QJS_VERSION_MAJOR/{a=$3} /^#define QJS_VERSION_MINOR/{b=$3} /^#define QJS_VERSION_PATCH/{c=$3} END{print a"."b"."c}' \
  "$SRC/quickjs.h" 2>/dev/null)"
[ "$NEW_VERSION" = "$VERSION" ] \
  || { echo "extracted QJS_VERSION $NEW_VERSION does not match $VERSION" >&2; exit 1; }
# Stage only the currently vendored subset (tracked files minus README.md).
(cd "$REPO_ROOT" && git ls-files "third_party/vendor/quickjs") | while read -r f; do
  rel="${f#third_party/vendor/quickjs/}"
  [ "$rel" = "README.md" ] && continue
  [ -f "$SRC/$rel" ] || { echo "upstream tree missing vendored file $rel" >&2; exit 1; }
  mkdir -p "$WORK/staged/$(dirname "$rel")"
  cp -a "$SRC/$rel" "$WORK/staged/$rel"
done

DIFF_OUT="$WORK/diff.txt"
diff -qr -x README.md "$VENDOR_DIR" "$WORK/staged" > "$DIFF_OUT" || true
added=$(grep -c "^Only in $WORK/staged" "$DIFF_OUT" || true)
removed=$(grep -c "^Only in $VENDOR_DIR" "$DIFF_OUT" || true)
changed=$(grep -c "^Files .* differ$" "$DIFF_OUT" || true)
echo "diff vs vendored QuickJS $OLD_VERSION: $added added, $removed removed, $changed changed"
if [ -s "$DIFF_OUT" ]; then
  sed -e "s|$VENDOR_DIR|old|g" -e "s|$WORK/staged|new|g" "$DIFF_OUT"
fi
if [ -n "$REPORT" ]; then
  {
    echo "QuickJS $OLD_VERSION -> $VERSION diff"
    echo "$added added, $removed removed, $changed changed"
    sed -e "s|$VENDOR_DIR|old|g" -e "s|$WORK/staged|new|g" "$DIFF_OUT"
  } > "$REPORT"
  echo "report written to $REPORT"
fi

if [ "$DRY_RUN" -eq 1 ]; then
  echo "dry run: would replace $VENDOR_DIR (preserving README.md)"
  echo "dry run: would rewrite QUICKJS_* pins in tools/verify/quickjs_smoke.py"
  echo "dry run: nothing modified"
  exit 0
fi

cp "$VENDOR_DIR/README.md" "$WORK/README.md"
rm -rf "$VENDOR_DIR"
mv "$WORK/staged" "$VENDOR_DIR"
mv "$WORK/README.md" "$VENDOR_DIR/README.md"
echo "vendored tree replaced: $VENDOR_DIR"

sed -i -e "s/^QUICKJS_VERSION = \".*\"/QUICKJS_VERSION = \"$VERSION\"/" \
  "$REPO_ROOT/tools/verify/quickjs_smoke.py"
python3 - "$REPO_ROOT/tools/verify/quickjs_smoke.py" "$VERSION" "$SHA256" <<'INNER'
import re, sys
p, ver, sha = sys.argv[1], sys.argv[2], sys.argv[3]
s = open(p).read()
s, n1 = re.subn(r'quickjs-ng/quickjs/archive/refs/tags/v[0-9.]+\.tar\.gz',
                'quickjs-ng/quickjs/archive/refs/tags/v' + ver + '.tar.gz', s)
s, n2 = re.subn(r'(QUICKJS_SHA256 = \(\n\s*")[0-9a-f]{64}(")',
                r'\g<1>' + sha + r'\g<2>', s)
assert n1 and n2, "QUICKJS_URL/SHA256 pins not found"
open(p, "w").write(s)
INNER
echo "rewrote tools/verify/quickjs_smoke.py pins"
echo "QuickJS updated $OLD_VERSION -> $VERSION"
echo "next: run make test-quickjs-smoke and record the result in the update sprint."
