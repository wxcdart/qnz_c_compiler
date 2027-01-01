#!/bin/sh
# check_thumb_softfp.sh — Reject VFP, p10/p11, and hard-float ELF metadata.
# Usage: [OBJDUMP=...] [READELF=...] [REQUIRE_SOFT_EFLAG=1] \
#        tools/check_thumb_softfp.sh [--force-thumb] <obj.o> [...]
set -eu

OBJDUMP="${OBJDUMP:-arm-none-eabi-objdump}"
READELF="${READELF:-arm-none-eabi-readelf}"
REQUIRE_SOFT_EFLAG="${REQUIRE_SOFT_EFLAG:-0}"
FORCE_THUMB=0

if [ "${1:-}" = "--force-thumb" ]; then
    FORCE_THUMB=1
    shift
fi

if [ "$#" -lt 1 ]; then
    echo "usage: $0 [--force-thumb] <obj.o> [...]" >&2
    exit 2
fi

tmp_hdr=$(mktemp)
tmp_att=$(mktemp)
tmp_dis=$(mktemp)
trap 'rm -f "$tmp_hdr" "$tmp_att" "$tmp_dis"' EXIT HUP INT TERM

status=0

for obj in "$@"; do
    fail=0

    # 1. ELF header e_flags (EF_ARM_ABI_FLOAT_SOFT=0x200, HARD=0x400)
    "$READELF" -h "$obj" >"$tmp_hdr"
    flags_line=$(awk '/^[[:space:]]*Flags:/ { print; exit }' "$tmp_hdr")
    if [ -z "$flags_line" ]; then
        echo "FAIL [$obj]: missing Flags line in readelf -h" >&2
        fail=1
    else
        flags_hex=$(printf '%s\n' "$flags_line" |
            sed -n 's/.*\(0x[0-9a-fA-F][0-9a-fA-F]*\).*/\1/p')
        if [ -z "$flags_hex" ]; then
            echo "FAIL [$obj]: unparseable e_flags: $flags_line" >&2
            fail=1
        else
            if [ $(( flags_hex & 0x400 )) -ne 0 ]; then
                echo "FAIL [$obj]: hard-float e_flags (0x400): $flags_line" >&2
                fail=1
            fi
            if [ "$REQUIRE_SOFT_EFLAG" = "1" ] && [ $(( flags_hex & 0x200 )) -eq 0 ]; then
                echo "FAIL [$obj]: missing soft-float e_flags (0x200): $flags_line" >&2
                fail=1
            fi
        fi
        case "$flags_line" in
            *hard-float*)
                echo "FAIL [$obj]: hard-float ABI text in e_flags: $flags_line" >&2
                fail=1
                ;;
        esac
    fi

    # 2. ARM build attributes (Tag_ABI_VFP_args; absent or 0/AAPCS = soft)
    "$READELF" -A "$obj" >"$tmp_att"
    if ! awk -v obj="$obj" '
        BEGIN { bad = 0; in_vfp = 0 }
        /Tag_ABI_VFP_args:/ {
            val = $0
            sub(/^.*Tag_ABI_VFP_args:[[:space:]]*/, "", val)
            sub(/[[:space:]]*$/, "", val)
            if (val !~ /^(0|AAPCS([[:space:]]|$))/) {
                printf "FAIL [%s]: disallowed %s\n", obj, $0
                bad = 1
            }
        }
        /TagName:[[:space:]]*ABI_VFP_args([[:space:]]|$)/ { in_vfp = 1; next }
        in_vfp && /Value:[[:space:]]*[0-9]+/ {
            val = $0
            sub(/^.*Value:[[:space:]]*/, "", val)
            sub(/[^0-9].*$/, "", val)
            if (val + 0 != 0) {
                printf "FAIL [%s]: disallowed Tag_ABI_VFP_args Value=%s\n", obj, val
                bad = 1
            }
            in_vfp = 0
        }
        in_vfp && /}/ { in_vfp = 0 }
        END { exit bad }
    ' "$tmp_att" >&2; then
        fail=1
    fi

    # 3. Disassembly scan: UAL VFP, pre-UAL VFP, coprocessor p10/p11
    if [ "$FORCE_THUMB" = "1" ]; then
        "$OBJDUMP" -d -M force-thumb "$obj" >"$tmp_dis"
    else
        "$OBJDUMP" -d "$obj" >"$tmp_dis"
    fi

    if ! awk -F'\t' -v obj="$obj" '
        BEGIN {
            bad = 0
            cond = "(eq|ne|cs|hs|cc|lo|mi|pl|vs|vc|hi|ls|ge|lt|gt|le|al)"
            mode = "(ia|db|ea|fd)"
            ual_vfp = "^v(abs|add|cmpe?|cvt[abmnprt]?|div|fma|fms|fnma|fnms|" \
                      "ldm" mode "?|ldr|maxnm|minnm|mla|mls|mov|mrs|msr|mul|neg|" \
                      "nmla|nmls|nmul|pop|push|rint[amnrxz]|sel|sqrt|stm" mode "?|" \
                      "str|sub)" cond "?(\\.[[:alnum:]]+)*$"
            pre_vfp = "^f((ld|st)[sd]|" \
                      "(ld|st)m" mode "(" cond "?[sdx]|[sdx]" cond "?)|" \
                      "(add|sub|mul|nmul|div|mac|nmac|msc|nmsc|neg|abs|sqrt|cpy|const)[sd]|" \
                      "cmp(e?z?)[sd]|cvt(ds|sd)|[su]ito[sd]|to[su]iz?[sd]|" \
                      "msr|mrs|mdlr|mdhr|mrdl|mrdh|mdrr|mrrd|mstat|mrx|mxr)" cond "?$"
            cp_gen  = "^(cdp|mcr|mcrr|mrc|mrrc)(2|" cond ")?$"
            cp_mem  = "^(ldc|stc)(2l?|l?" cond "?|" cond "?l?)$"
        }
        $1 ~ /^[[:space:]]*[0-9a-fA-F]+:[[:space:]]*$/ && NF >= 3 {
            mnem = $3
            ops  = (NF >= 4) ? $4 : ""
            # Handle objdump variants that use spaces between mnemonic and operands
            if (match(mnem, /[[:space:]]+/)) {
                ops  = substr(mnem, RSTART + RLENGTH) (ops != "" ? " " ops : "")
                mnem = substr(mnem, 1, RSTART - 1)
            }
            sub(/^[[:space:]]+/, "", mnem)
            sub(/[[:space:]]+$/, "", mnem)
            mnem = tolower(mnem)

            # Skip directives emitted for $d literal pools
            if (mnem ~ /^\./) next

            # Strip symbol hints (<sym>) and trailing comments (; or @)
            sub(/[;@<].*$/, "", ops)
            sub(/^[[:space:]]+/, "", ops)
            ops = tolower(ops)

            if (mnem ~ ual_vfp) {
                printf "FAIL [%s]: UAL VFP instr: %s\n", obj, $0
                bad = 1
            } else if (mnem ~ pre_vfp) {
                printf "FAIL [%s]: pre-UAL VFP instr: %s\n", obj, $0
                bad = 1
            } else if ((mnem ~ cp_gen || mnem ~ cp_mem) && ops ~ /^p?1[01]([^0-9]|$)/) {
                printf "FAIL [%s]: p10/p11 coproc instr: %s\n", obj, $0
                bad = 1
            }
        }
        END { exit bad }
    ' "$tmp_dis" >&2; then
        fail=1
    fi

    if [ "$fail" -eq 0 ]; then
        echo "OK   [$obj]"
    else
        status=1
    fi
done

exit "$status"
