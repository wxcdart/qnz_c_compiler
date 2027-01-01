#!/bin/sh
# test_check_thumb_softfp.sh — Self-test for tools/check_thumb_softfp.sh.
# Requires: arm-none-eabi-as, arm-none-eabi-objdump, arm-none-eabi-readelf, python3.
set -eu

AS="${AS:-arm-none-eabi-as}"
OBJDUMP="${OBJDUMP:-arm-none-eabi-objdump}"
READELF="${READELF:-arm-none-eabi-readelf}"
CHECK="${CHECK:-tools/check_thumb_softfp.sh}"

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM

failures=0

asm() {
    name="$1"
    cat >"$tmp/$name.s"
    "$AS" "$tmp/$name.s" -o "$tmp/$name.o"
}

patch_eflags() {
    python3 - "$1" "$2" "$3" "$4" <<'PY'
import struct, sys
src, dst = sys.argv[1], sys.argv[2]
clr, val = int(sys.argv[3], 0), int(sys.argv[4], 0)
b = bytearray(open(src, "rb").read())
assert b[:4] == b"\x7fELF" and b[4] == 1 and b[5] == 1, "expected ELF32 LE"
(flags,) = struct.unpack_from("<I", b, 0x24)
struct.pack_into("<I", b, 0x24, (flags & ~clr) | val)
open(dst, "wb").write(b)
PY
}

expect_pass() {
    label="$1"; obj="$2"; req="${3:-0}"; od="${4:-$OBJDUMP}"
    if out=$(OBJDUMP="$od" READELF="$READELF" REQUIRE_SOFT_EFLAG="$req" \
             "$CHECK" "$obj" 2>&1); then
        echo "PASS [expected ok]   $label"
    else
        echo "FAIL [expected ok]   $label" >&2
        printf '%s\n' "$out" >&2
        failures=$((failures + 1))
    fi
}

expect_fail() {
    label="$1"; obj="$2"; pat="$3"; req="${4:-0}"; od="${5:-$OBJDUMP}"
    if out=$(OBJDUMP="$od" READELF="$READELF" REQUIRE_SOFT_EFLAG="$req" \
             "$CHECK" "$obj" 2>&1); then
        echo "FAIL [expected fail] $label (script exited 0)" >&2
        printf '%s\n' "$out" >&2
        failures=$((failures + 1))
    elif printf '%s\n' "$out" | grep -Eq -- "$pat"; then
        echo "PASS [expected fail] $label"
    else
        echo "FAIL [wrong reason]  $label (wanted /$pat/)" >&2
        printf '%s\n' "$out" >&2
        failures=$((failures + 1))
    fi
}

# 1. Positive control: clean Thumb + $d literal pool holding vadd.f32 bits
asm ok_thumb <<'EOF'
    .syntax unified
    .thumb
    .arch armv7e-m
    .fpu softvfp
    .eabi_attribute 28, 0   @ Tag_ABI_VFP_args = 0 (AAPCS base / soft)
    .text
    .global ok_fn
    .thumb_func
ok_fn:
    movs r0, #1
    adds r0, r0, #2
    bx   lr
    .align 2
    .word 0xee300a81        @ bit pattern of vadd.f32 s0, s1, s2 (must skip via $d)
EOF

# 2. Positive control: non-VFP coprocessor p15 must not trip p10/p11 check
asm ok_cp15 <<'EOF'
    .syntax unified
    .thumb
    .arch armv7-a
    .fpu softvfp
    .text
    .global ok_cp15_fn
    .thumb_func
ok_cp15_fn:
    mrc p15, 0, r0, c1, c0, 0
    bx  lr
EOF

# 3. Negative: UAL VFP instructions in Thumb-2
asm neg_ual <<'EOF'
    .syntax unified
    .thumb
    .arch armv7e-m
    .fpu fpv4-sp-d16
    .text
    .global bad_ual
    .thumb_func
bad_ual:
    vadd.f32 s0, s1, s2
    vldr     s0, [r0]
    vmrs     APSR_nzcv, fpscr
    bx       lr
EOF

# 4. Negative: pre-UAL VFP spellings (ARM state + divided syntax for GAS)
asm neg_pre_ual <<'EOF'
    .syntax divided
    .arm
    .arch armv7-a
    .fpu vfpv3-d16
    .text
    .global bad_pre_ual
bad_pre_ual:
    fadds  s0, s1, s2
    flds   s0, [r0]
    fmstat
    bx     lr
EOF

# 5. Negative: raw p10/p11 coprocessor encodings (assembled even under softvfp)
asm neg_coproc <<'EOF'
    .syntax unified
    .thumb
    .arch armv7-a
    .fpu softvfp
    .text
    .global bad_coproc
    .thumb_func
bad_coproc:
    .inst.w 0xee500a70      @ mrc  p10, 2, r0, cr0, cr0, 3
    .inst.w 0xfe500b70      @ mrc2 p11, 2, r0, cr0, cr0, 3
    bx      lr
EOF

# 6. Negative: Tag_ABI_VFP_args = 1 (VFP registers) with clean code
asm neg_vfp_args <<'EOF'
    .syntax unified
    .thumb
    .arch armv7e-m
    .fpu softvfp
    .eabi_attribute 28, 1   @ Tag_ABI_VFP_args = 1 (VFP registers)
    .text
    .global bad_attr
    .thumb_func
bad_attr:
    movs r0, #0
    bx   lr
EOF

# 7. e_flags fixtures (GAS leaves 0x200/0x400 unset on relocatable .o files)
patch_eflags "$tmp/ok_thumb.o" "$tmp/ok_no_eflag.o"   0x600 0x000
patch_eflags "$tmp/ok_thumb.o" "$tmp/ok_soft_eflag.o" 0x400 0x200
patch_eflags "$tmp/ok_thumb.o" "$tmp/neg_hard_eflag.o" 0x200 0x400

# 8. Text stub so pre-UAL regex & p10/p11 spellings are exercised even when
#    GNU objdump re-decodes VFP opcodes as UAL.
cat >"$tmp/fake_objdump.sh" <<'EOF'
#!/bin/sh
printf '   0:\ted90 0a00 \tflds\ts0, [r0]\n'
printf '   4:\tee30 0a81 \tfadds\ts0, s1, s2\n'
printf '   8:\teef1 fa10 \tfmstat\n'
printf '   c:\tee50 0a70 \tmrc\tp10, 2, r0, cr0, cr0, 3\n'
printf '  10:\tee00 0b00 \tcdp\tp11, 0, c0, c0, c0, 0\n'
printf '  14:\tfd90 0b00 \tldc2\tp11, c0, [r0]\n'
EOF
chmod +x "$tmp/fake_objdump.sh"

expect_pass "clean Thumb + literal pool"   "$tmp/ok_thumb.o"
expect_pass "non-VFP mrc p15"              "$tmp/ok_cp15.o"
expect_pass "soft e_flags=0x200 required"  "$tmp/ok_soft_eflag.o"  1
expect_fail "missing e_flags=0x200"        "$tmp/ok_no_eflag.o"    "missing soft-float e_flags \(0x200\)" 1
expect_fail "UAL VFP instructions"         "$tmp/neg_ual.o"        "UAL VFP instr:"
expect_fail "pre-UAL VFP object"           "$tmp/neg_pre_ual.o"    "(pre-UAL|UAL) VFP instr:"
expect_fail "raw p10/p11 encodings"        "$tmp/neg_coproc.o"     "p10/p11 coproc instr:"
expect_fail "Tag_ABI_VFP_args=1"           "$tmp/neg_vfp_args.o"   "Tag_ABI_VFP_args"
expect_fail "hard-float e_flags=0x400"     "$tmp/neg_hard_eflag.o" "hard-float e_flags \(0x400\)"
expect_fail "stub pre-UAL VFP regex"       "$tmp/ok_thumb.o"       "pre-UAL VFP instr:.*flds" 0 "$tmp/fake_objdump.sh"
expect_fail "stub p10/p11 coproc regex"    "$tmp/ok_thumb.o"       "p10/p11 coproc instr:.*cdp" 0 "$tmp/fake_objdump.sh"

if [ "$failures" -ne 0 ]; then
    echo "FAILED: $failures case(s)" >&2
    exit 1
fi
echo "ALL CHECKS PASSED"
