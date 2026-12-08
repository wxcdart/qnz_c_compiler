#!/bin/sh
# Corpus gate job (Sprint 415, V6; OPT=-O3 added in Sprint 422): compile every c-torture compile/ and execute/
# file at -O2 with -fverify-ir in AOT_FULL mode and fail on any verifier finding.
# Compiles run 4 at a time.  Run from the repo root; ZC defaults to build/bin/zerocc.
ZC=${ZC:-build/bin/zerocc}
dir=third_party/vendor/c-torture
out=$(ls $dir/compile/*.c $dir/execute/*.c | xargs -P4 -I{} sh -c '
    f={}
    all=$(ZC_VERIFY_IR_MODE=aot timeout 30 "$ZC" -fverify-ir ${OPT:--O2} -c -o /dev/null "$f" 2>&1)
    o=$(echo "$all" | grep -a "^ir-verify\[" | grep -av "problem(s)" | head -1)
    [ -n "$o" ] && echo "$f: $o"
    echo "$all" | grep -qa "^ir-verify-note\[" && echo "NOTE $f"
    true')
notes=$(echo "$out" | grep -c "^NOTE ")
out=$(echo "$out" | grep -v "^NOTE ")
if [ -n "$out" ]; then echo "$out"; echo "verify_ir_corpus: FAIL"; exit 1; fi
echo "verify_ir_corpus: OK (no verifier findings; $notes files hit the flow-analysis fallback)"
