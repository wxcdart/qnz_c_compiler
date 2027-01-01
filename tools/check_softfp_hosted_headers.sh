#!/bin/sh
# check_softfp_hosted_headers.sh — Reject hosted libc includes in ARM/softfp tests.
# Usage: [EXTRA_HEADERS="errno.h ..."] tools/check_softfp_hosted_headers.sh <file-or-dir> [...]
set -eu

if [ "$#" -lt 1 ]; then
    echo "usage: $0 <file-or-dir> [...]" >&2
    exit 2
fi

headers="stdio.h stdlib.h string.h math.h unistd.h ${EXTRA_HEADERS:-}"
hdr_re=""
for h in $headers; do
    esc=$(printf '%s' "$h" | sed 's/\./[.]/g')
    hdr_re="${hdr_re:+$hdr_re|}$esc"
done

filelist=$(mktemp)
trap 'rm -f "$filelist"' EXIT HUP INT TERM

for path in "$@"; do
    if [ -d "$path" ]; then
        find "$path" -type f \
            \( -name '*.c' -o -name '*.h' -o -name '*.S' -o -name '*.s' \) \
            >>"$filelist"
    elif [ -e "$path" ]; then
        printf '%s\n' "$path" >>"$filelist"
    else
        echo "FAIL [$path]: path not found" >&2
        exit 2
    fi
done

if [ ! -s "$filelist" ]; then
    echo "FAIL: no source/header files found" >&2
    exit 2
fi

if ! out=$(HDR_RE="$hdr_re" awk '
    BEGIN {
        re_body = ENVIRON["HDR_RE"]
        hdr_re  = "^[ \t]*#[ \t]*include(_next)?[ \t]*[<\"]((" re_body "))[>\"]"
        tok_re  = "[<\"]((" re_body "))[>\"]"
        bad = 0
        count = 0
    }
    {
        file = $0
        count++
        in_blk = 0
        lineno = 0
        while ((rc = (getline line < file)) > 0) {
            lineno++
            clean = ""
            s = line
            while (s != "") {
                if (in_blk) {
                    e = index(s, "*/")
                    if (e == 0) { s = ""; break }
                    s = substr(s, e + 2)
                    in_blk = 0
                    clean = clean " "
                } else {
                    b = index(s, "/*")
                    l = index(s, "//")
                    if (l > 0 && (b == 0 || l < b)) {
                        clean = clean substr(s, 1, l - 1)
                        s = ""
                    } else if (b > 0) {
                        clean = clean substr(s, 1, b - 1) " "
                        s = substr(s, b + 2)
                        in_blk = 1
                    } else {
                        clean = clean s
                        s = ""
                    }
                }
            }
            if (clean ~ hdr_re && match(clean, tok_re)) {
                hdr = substr(clean, RSTART + 1, RLENGTH - 2)
                printf "FAIL [%s:%d]: hosted header <%s>: %s\n", file, lineno, hdr, line
                bad = 1
            }
        }
        if (rc < 0) {
            printf "FAIL [%s]: unable to read file\n", file
            bad = 1
        }
        close(file)
    }
    END {
        if (bad) exit 1
        printf "OK   (%d file(s) scanned)\n", count
    }
' "$filelist"); then
    printf '%s\n' "$out" >&2
    exit 1
fi

printf '%s\n' "$out"
