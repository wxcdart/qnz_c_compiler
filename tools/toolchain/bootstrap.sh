#!/bin/sh
# bootstrap.sh -- build ZeroCC from source using a pinned prebuilt seed binary (task 7.12).
#
# Usage:
#   bootstrap.sh [--seed-bin PATH] [--dry-run]
#   ZC_SEED_URL=... ZC_SEED_SHA256=... bootstrap.sh
#
# Fallback: if no seed is available, build with host gcc via `make build/bin/zerocc`.
set -eu

cd "$(dirname "$0")/../.."
REPO="$(pwd)"
SEED_FILE="$REPO/tools/toolchain/bootstrap_seed.json"
SEED_BIN=""
DRY_RUN=0

while [ $# -gt 0 ]; do case "$1" in
  --seed-bin) SEED_BIN="$2"; shift 2;;
  --dry-run) DRY_RUN=1; shift;;
  -h|--help) sed -n '2,/^set -eu/p' "$0" | sed '$d;s/^# \{0,1\}//'; exit 0;;
  *) echo "bootstrap.sh: unknown arg $1" >&2; exit 2;;
esac; done

ARCH="$(uname -m)"
case "$ARCH" in
  x86_64|amd64) ARCH="x86_64";;
  aarch64|arm64) ARCH="aarch64";;
  riscv64) ARCH="riscv64";;
  *) echo "bootstrap.sh: unsupported host arch $ARCH" >&2; exit 1;;
esac

if [ -z "$SEED_BIN" ]; then
  URL="${ZC_SEED_URL:-$(python3 -c "import json; d=json.load(open('$SEED_FILE')); print(d['seeds']['$ARCH']['url'])")}"
  SHA="${ZC_SEED_SHA256:-$(python3 -c "import json; d=json.load(open('$SEED_FILE')); print(d['seeds']['$ARCH']['sha256'])")}"
  if [ "$DRY_RUN" -eq 1 ]; then
    echo "[dry-run] seed url=$URL sha256=$SHA"
    echo "[dry-run] would build stage1 with seed, then rebuild zero_rt + sysroot"
    exit 0
  fi
  TMP="$(mktemp -d "${TMPDIR:-/tmp}/zc_boot.XXXXXX")"
  trap 'rm -rf "$TMP"' EXIT
  TARBALL="$TMP/seed.tar.gz"
  echo "==> downloading seed $URL"
  curl -fsSL "$URL" -o "$TARBALL" || {
    echo "bootstrap.sh: seed download failed; fallback: run 'make build/bin/zerocc' with host gcc" >&2
    exit 1
  }
  if [ "$SHA" != "pinned-on-release" ]; then
    ACTUAL="$(sha256sum "$TARBALL" | awk '{print $1}')"
    [ "$ACTUAL" = "$SHA" ] || { echo "bootstrap.sh: sha256 mismatch ($ACTUAL != $SHA)" >&2; exit 1; }
  fi
  tar -xzf "$TARBALL" -C "$TMP"
  SEED_BIN="$(find "$TMP" -name zerocc -type f | head -n 1)"
fi

[ -x "$SEED_BIN" ] || { echo "bootstrap.sh: seed binary '$SEED_BIN' not executable" >&2; exit 1; }
if [ "$DRY_RUN" -eq 1 ]; then
  echo "[dry-run] using local seed $SEED_BIN"
  exit 0
fi

echo "==> bootstrapping stage1 using seed: $SEED_BIN"
python3 tools/toolchain/build_stage1.py --cc "$SEED_BIN" --own-linker
echo "==> bootstrap complete"
