#!/bin/sh
# Build ir_verify_fuzz under ASan and UBSan with the host compiler and run it.
# Usage: tools/verify/ir_verify_fuzz.sh [iterations] [seed]   (from the repo root)
set -e
out=${TMPDIR:-/tmp}/ir_verify_fuzz
gcc -std=gnu17 -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -Isrc -Iinclude tools/verify/ir_verify_fuzz.c src/zero_cc/ir/ir_verify.c -o "$out"
"$out" "$@"
