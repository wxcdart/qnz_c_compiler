#!/bin/sh
# test_check_softfp_hosted_headers.sh — Self-test for tools/check_softfp_hosted_headers.sh.
set -eu

CHECK="${CHECK:-tools/check_softfp_hosted_headers.sh}"
HEADERS="stdio.h stdlib.h string.h math.h unistd.h"

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM

passes=0
failures=0

expect_pass() {
    label="$1"; target="$2"
    if out=$(sh "$CHECK" "$target" 2>&1); then
        echo "PASS [ok]   $label"
        passes=$((passes + 1))
    else
        echo "FAIL [ok]   $label" >&2
        printf '%s\n' "$out" >&2
        failures=$((failures + 1))
    fi
}

expect_fail() {
    label="$1"; target="$2"; pat="$3"
    if out=$(sh "$CHECK" "$target" 2>&1); then
        echo "FAIL [fail] $label (exited 0)" >&2
        printf '%s\n' "$out" >&2
        failures=$((failures + 1))
    else
        rc=$?
        if [ "$rc" -ne 1 ]; then
            echo "FAIL [fail] $label (exit=$rc, want 1)" >&2
            printf '%s\n' "$out" >&2
            failures=$((failures + 1))
        elif printf '%s\n' "$out" | grep -Fq -- "$pat"; then
            echo "PASS [fail] $label"
            passes=$((passes + 1))
        else
            echo "FAIL [fail] $label (wanted: $pat)" >&2
            printf '%s\n' "$out" >&2
            failures=$((failures + 1))
        fi
    fi
}

# Positive fixtures (file + directory scan)
mkdir -p "$tmp/pos"
cat >"$tmp/pos/clean.c" <<'EOF'
// #include <stdio.h>
/* #include <stdlib.h> */
/*
 * #include <string.h>
 * #include <math.h>
 * #include <unistd.h>
 */
#include "my_stdio.h"
#include <my_stdio.h>
#include <float.h>
#include <limits.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

const char *s1 = "#include <stdio.h>";
const char *s2 = "#include \"stdlib.h\"";
const char *s3 = "#include <string.h> #include <math.h> #include <unistd.h>";
EOF

expect_pass "positive file (comments, my_stdio.h, strings, freestanding)" "$tmp/pos/clean.c"
expect_pass "positive directory scan" "$tmp/pos"

# Negative matrix: 5 forms x 5 headers
for h in $HEADERS; do
    base=$(printf '%s' "$h" | tr '.' '_')
    want="hosted header <$h>"

    printf '#include <%s>\n' "$h" >"$tmp/${base}_inc.c"
    expect_fail "#include <$h>" "$tmp/${base}_inc.c" "$want"

    printf '#include_next <%s>\n' "$h" >"$tmp/${base}_next.c"
    expect_fail "#include_next <$h>" "$tmp/${base}_next.c" "$want"

    printf '#include "%s"\n' "$h" >"$tmp/${base}_quote.c"
    expect_fail "#include \"$h\"" "$tmp/${base}_quote.c" "$want"

    printf '  #\t include\t <%s>\n' "$h" >"$tmp/${base}_ws.c"
    expect_fail "whitespace <$h>" "$tmp/${base}_ws.c" "$want"

    printf '/* prefix */ #include <%s>\n' "$h" >"$tmp/${base}_blk.c"
    expect_fail "block-comment prefix <$h>" "$tmp/${base}_blk.c" "$want"
done

# Multi-line block-comment prefix ending before directive
cat >"$tmp/multiline_blk.c" <<'EOF'
/* leading
   comment */ #include <stdio.h>
EOF
expect_fail "multiline block-comment prefix <stdio.h>" "$tmp/multiline_blk.c" "hosted header <stdio.h>"

if [ "$failures" -ne 0 ]; then
    echo "FAILED: $failures failed, $passes passed" >&2
    exit 1
fi
echo "ALL $passes CHECKS PASSED"
