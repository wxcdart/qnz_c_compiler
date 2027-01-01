#!/bin/bash
# update_musl.sh -- update the vendored musl source tree to a named release.
#
# Downloads https://musl.libc.org/releases/musl-<version>.tar.gz (or takes a
# local --tarball), verifies it against a caller-supplied SHA-256
# (fail-closed: no checksum, no update), validates the extracted VERSION,
# reports header changes against the currently vendored tree (the Joint 4
# declaration ledger is musl-signature-based, so header drift is the
# tripwire), replaces third_party/vendor/musl/musl-<old> with the new tree,
# rewrites functional version references, and rebuilds the committed
# riscv32 prefix via setup_musl_cross.sh.
#
# There are no local musl patches to rebase (see
# third_party/vendor/musl-cross/README.md), so replacement is wholesale.
# Historical mentions (docs/CHANGELOG.md, test corpora) are not rewritten.
#
# Usage:
#   update_musl.sh --version <x.y.z> --sha256 <hex> [--dry-run]
#                  [--tarball PATH] [--skip-prefix] [--report FILE]
#
# --dry-run downloads/verifies/extracts and prints the header diff and the
# reference files that would change, but modifies nothing.
# --skip-prefix skips the riscv32 prefix rebuild (e.g. no cross gcc handy);
# the prefix must then be rebuilt before landing the update.
#
# After a real run, before landing: review the header diff against the
# Joint 4 ledger (tools/verify/header_default_unresolved.json), then run
# header coverage, make test, make test-driver and the five-ISA gate.

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
VENDOR_DIR="$REPO_ROOT/third_party/vendor/musl"

VERSION=""; SHA256=""; DRY_RUN=0; TARBALL=""; SKIP_PREFIX=0; REPORT=""
while [ $# -gt 0 ]; do case "$1" in
  --version) VERSION="$2"; shift 2;;
  --sha256) SHA256="$2"; shift 2;;
  --dry-run) DRY_RUN=1; shift;;
  --tarball) TARBALL="$2"; shift 2;;
  --skip-prefix) SKIP_PREFIX=1; shift;;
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

# --- current vendored version (exactly one musl-*/VERSION) ---
OLD_VERSION=""; OLD_DIR=""
for d in "$VENDOR_DIR"/musl-*; do
  [ -f "$d/VERSION" ] || continue
  [ -z "$OLD_DIR" ] || { echo "multiple vendored musl trees under $VENDOR_DIR" >&2; exit 1; }
  OLD_DIR="$d"; OLD_VERSION="$(cat "$d/VERSION")"
done
[ -n "$OLD_DIR" ] || { echo "no vendored musl tree under $VENDOR_DIR" >&2; exit 1; }
echo "vendored musl: $OLD_VERSION ($OLD_DIR)"
echo "target musl:   $VERSION"
if [ "$VERSION" = "$OLD_VERSION" ] && [ "$DRY_RUN" -eq 0 ]; then
  echo "already at $VERSION; nothing to do (use --dry-run to verify a tarball)" >&2
  exit 1
fi

# Functional version references rewritten on update. Historical records
# (docs/CHANGELOG.md, docs/okf/log.md, test corpora) keep the old version.
REF_FILES="
Makefile
README.md
docs/okf/build-and-verification.md
docs/okf/host-runtime-and-portability.md
docs/zero-rt-plan.md
third_party/vendor/musl-cross/README.md
tools/toolchain/build_sysroot.sh
tools/toolchain/musl_host_toolchain.sh
tools/toolchain/package_aarch64_sysroot.sh
tools/toolchain/package_release.sh
tools/toolchain/setup_musl_cross.sh
tools/verify/header_coverage.py
src/zero_cc/linker/linker.c
"

if [ "$DRY_RUN" -eq 0 ]; then
  # Refuse to clobber uncommitted work in the paths this script rewrites.
  dirty="$(cd "$REPO_ROOT" && git status --porcelain -- \
    "third_party/vendor/musl" "third_party/vendor/musl-cross/riscv32" \
    $REF_FILES)"
  [ -z "$dirty" ] || { echo "dirty paths would be overwritten:" >&2; echo "$dirty" >&2; exit 1; }
  if [ "$SKIP_PREFIX" -eq 0 ]; then
    command -v riscv64-linux-gnu-gcc >/dev/null \
      || { echo "riscv64-linux-gnu-gcc not found; install it or pass --skip-prefix" >&2; exit 1; }
  fi
fi

WORK="$(mktemp -d /tmp/musl_update.XXXXXX)"
trap 'rm -rf "$WORK"' EXIT

# --- obtain + verify tarball ---
if [ -n "$TARBALL" ]; then
  [ -f "$TARBALL" ] || { echo "tarball not found: $TARBALL" >&2; exit 1; }
  cp "$TARBALL" "$WORK/musl-$VERSION.tar.gz"
else
  URL="https://musl.libc.org/releases/musl-$VERSION.tar.gz"
  echo "downloading $URL"
  curl --fail --silent --show-error --location --retry 2 \
    --proto '=https' --proto-redir '=https' --connect-timeout 15 --max-time 300 \
    --output "$WORK/musl-$VERSION.tar.gz" "$URL"
fi
echo "$SHA256  $WORK/musl-$VERSION.tar.gz" | sha256sum --check --status \
  || { echo "SHA-256 mismatch for musl-$VERSION.tar.gz; refusing" >&2; exit 1; }
echo "sha256 verified"

# --- extract + validate ---
mkdir -p "$WORK/extract"
tar -xzf "$WORK/musl-$VERSION.tar.gz" -C "$WORK/extract"
NEW_SRC="$WORK/extract/musl-$VERSION"
[ -d "$NEW_SRC" ] || { echo "tarball has no musl-$VERSION/ top directory" >&2; exit 1; }
[ "$(cat "$NEW_SRC/VERSION" 2>/dev/null)" = "$VERSION" ] \
  || { echo "extracted VERSION does not match $VERSION" >&2; exit 1; }
[ -f "$NEW_SRC/COPYRIGHT" ] && [ -d "$NEW_SRC/include" ] \
  || { echo "extracted tree missing COPYRIGHT or include/" >&2; exit 1; }

# --- header diff vs vendored tree (Joint 4 tripwire) ---
DIFF_OUT="$WORK/header-diff.txt"
diff -qr "$OLD_DIR/include" "$NEW_SRC/include" > "$DIFF_OUT" || true
added=$(grep -c "^Only in $NEW_SRC/include" "$DIFF_OUT" || true)
removed=$(grep -c "^Only in $OLD_DIR/include" "$DIFF_OUT" || true)
changed=$(grep -c "^Files .* differ$" "$DIFF_OUT" || true)
echo "header diff vs musl $OLD_VERSION: $added added, $removed removed, $changed changed"
if [ -s "$DIFF_OUT" ]; then
  sed -e "s|$OLD_DIR/include|old/include|g" -e "s|$NEW_SRC/include|new/include|g" "$DIFF_OUT"
fi
if [ -n "$REPORT" ]; then
  {
    echo "musl $OLD_VERSION -> $VERSION header diff"
    echo "$added added, $removed removed, $changed changed"
    sed -e "s|$OLD_DIR/include|old/include|g" -e "s|$NEW_SRC/include|new/include|g" "$DIFF_OUT"
  } > "$REPORT"
  echo "report written to $REPORT"
fi

if [ "$DRY_RUN" -eq 1 ]; then
  echo "dry run: would replace $OLD_DIR with musl-$VERSION"
  echo "dry run: would rewrite version references in:"
  for f in $REF_FILES; do
    if grep -q "musl-$OLD_VERSION\|musl $OLD_VERSION" "$REPO_ROOT/$f" 2>/dev/null; then
      echo "  $f"
    fi
  done
  [ "$SKIP_PREFIX" -eq 1 ] || echo "dry run: would rebuild riscv32 prefix via setup_musl_cross.sh"
  echo "dry run: nothing modified"
  exit 0
fi

# --- replace vendored tree (keep backup until references are rewritten) ---
NEW_DIR="$VENDOR_DIR/musl-$VERSION"
mv "$OLD_DIR" "$WORK/musl-$OLD_VERSION.bak"
mv "$NEW_SRC" "$NEW_DIR"
echo "vendored tree replaced: $NEW_DIR"

# --- rewrite functional version references ---
for f in $REF_FILES; do
  [ -f "$REPO_ROOT/$f" ] || continue
  if grep -q "musl-$OLD_VERSION\|musl $OLD_VERSION" "$REPO_ROOT/$f"; then
    sed -i -e "s/musl-$OLD_VERSION/musl-$VERSION/g" \
           -e "s/musl $OLD_VERSION/musl $VERSION/g" "$REPO_ROOT/$f"
    echo "rewrote $f"
  fi
done
rm -rf "$WORK/musl-$OLD_VERSION.bak"

# --- rebuild committed riscv32 prefix ---
if [ "$SKIP_PREFIX" -eq 1 ]; then
  echo "WARNING: riscv32 prefix not rebuilt (--skip-prefix); rebuild before landing:"
  echo "  MUSL_SRC=$NEW_DIR tools/toolchain/setup_musl_cross.sh --arch riscv32 \\"
  echo "    --ccbin riscv64-linux-gnu-gcc --extra \"-march=rv32gc -mabi=ilp32d\" --host riscv32-linux-musl"
else
  MUSL_SRC="$NEW_DIR" "$SCRIPT_DIR/setup_musl_cross.sh" --arch riscv32 \
    --ccbin riscv64-linux-gnu-gcc --extra "-march=rv32gc -mabi=ilp32d" \
    --host riscv32-linux-musl
fi

echo "musl updated $OLD_VERSION -> $VERSION"
echo "next: review header diff vs tools/verify/header_default_unresolved.json,"
echo "then header coverage, make test, make test-driver, five-ISA gate."
