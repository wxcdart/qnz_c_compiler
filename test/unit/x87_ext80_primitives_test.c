/* Wide literal boundaries and direct single-rounding emitter. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "zero_cc.h"
#include "zero_cc/ir/asm_emitter.h"
#include "zero_cc/isa/x86/x86_64_common.h"
#include "zero_cc/parser/quad_literal.h"
#include "zero_cc/parser/x87_ext80_fold.h"

static const struct {
    const char *text;
    uint64_t sig, se;
} ext80_cases[] = {
    {"-0.0", 0, 0x8000},
    {"0x1p-16445", 1, 0},
    {"0x1p-16446", 0, 0},
    {"0x1.00000000000000000000001p-16446", 1, 0},
    {"0x1.fffffffffffffffcp-16383", 0x7fffffffffffffffULL, 0},
    {"0x1p-16382", 0x8000000000000000ULL, 1},
    {"0x1.0000000000000001p0", 0x8000000000000000ULL, 0x3fff},
    {"0x1.00000000000000010001p0", 0x8000000000000001ULL, 0x3fff},
    {"1.0000000000000000000542101086242752217003726400434970855712890625", 0x8000000000000000ULL, 0x3fff},
    {"0x1.fffffffffffffffep16383", 0xffffffffffffffffULL, 0x7ffe},
    {"0x1.ffffffffffffffffp16383", 0x8000000000000000ULL, 0x7fff},
    {"1e-99999999999999999", 0, 0},
};

static int check_literals(void) {
    uint64_t lo = 0, hi = 0;
    for (size_t i = 0; i < sizeof ext80_cases / sizeof ext80_cases[0]; i++) {
        const char *text = ext80_cases[i].text;
        if (!zc_ext80_from_literal(text, strlen(text), &lo, &hi) ||
            lo != ext80_cases[i].sig || hi != ext80_cases[i].se) return 1;
    }
    static const char tail[] = "0x1.000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000001p0";
    if (!zc_ext80_from_literal(tail, sizeof tail - 1, &lo, &hi) ||
        lo != 0x8000000000000000ULL || hi != 0x3fff) return 2;
    if (!zc_binary128_from_literal(tail, sizeof tail - 1, &lo, &hi) ||
        lo != 0 || hi != 0x3fff000000000000ULL) return 3;
    return 0;
}

static int check_arithmetic(void) {
    const ZcExt80 one = {ZC_EXT80_IMP, 0x3fff};
    const ZcExt80 half = {ZC_EXT80_IMP, 0x3ffe};
    const ZcExt80 three = {0xc000000000000000ULL, 0x4000};
    const ZcExt80 min_subnormal = {1, 0};
    const ZcExt80 midpoint = {ZC_EXT80_IMP, 0x3fbf};
    const ZcExt80 above_midpoint = {ZC_EXT80_IMP + 1, 0x3fbf};
    ZcExt80 got = zc_ext80_addsub(one, midpoint, 0);
    if (got.sig != one.sig || got.se != one.se) return 9;
    /* Binary128 followed by ext80 loses the nonzero tail in this sum. */
    got = zc_ext80_addsub(one, above_midpoint, 0);
    if (got.sig != one.sig + 1 || got.se != one.se) return 10;
    got = zc_ext80_addsub(min_subnormal, min_subnormal, 1);
    if (got.sig != 0 || got.se != 0) return 11;
    got = zc_ext80_mul(min_subnormal, half);
    if (got.sig != 0 || got.se != 0) return 12;
    got = zc_ext80_mul((ZcExt80){3, 0}, half);
    if (got.sig != 2 || got.se != 0) return 13;
    got = zc_ext80_div(one, three);
    if (got.sig != 0xaaaaaaaaaaaaaaabULL || got.se != 0x3ffd) return 14;
    uint64_t lo, hi;
    zc_ext80_to_binary128((ZcExt80){1, 0x8000}, &lo, &hi);
    if (lo != (UINT64_C(1) << 49) || hi != UINT64_C(0x8000000000000000)) return 15;
    got = zc_ext80_from_binary128(lo, hi);
    if (got.sig != 1 || got.se != 0x8000) return 16;
    got = zc_ext80_from_binary128(UINT64_C(1) << 48, UINT64_C(0x3fff000000000000));
    if (got.sig != one.sig || got.se != one.se) return 17;
    got = zc_ext80_from_binary128((UINT64_C(1) << 48) | 1, UINT64_C(0x3fff000000000000));
    if (got.sig != one.sig + 1 || got.se != one.se) return 18;
    return 0;
}

static int check_emitters(void) {
    static ZeroCCCompiler c;
    uint8_t bytes[16];
    const uint8_t rbp[] = {0xd9, 0x9d, 0xec, 0xff, 0xff, 0xff};
    const uint8_t rsp[] = {0xd9, 0x9c, 0x24, 0xec, 0xff, 0xff, 0xff};
    c.tgt.isa = ISA_X86_64;
    c.tgt.isa_backend = zero_cc_get_backend(c.tgt.isa);
    c.out.text_section.data = (char *)bytes;
    c.out.text_section.capacity = sizeof bytes;
    x86_emit_x87_fstp_m32real(&c, X86_RBP, -20);
    if (c.out.text_section.length != sizeof rbp || memcmp(bytes, rbp, sizeof rbp)) return 4;
    c.out.text_section.length = 0;
    x86_emit_x87_fstp_m32real(&c, X86_RSP, -20);
    if (c.out.text_section.length != sizeof rsp || memcmp(bytes, rsp, sizeof rsp)) return 5;
    const uint8_t expected[] = {0xde, 0xc1, 0xde, 0xe9, 0xde, 0xc9, 0xde, 0xf9};
    c.out.text_section.length = 0;
    for (int i = 0; i < ZC_X87_BIN_COUNT; i++) x86_emit_x87_bin_pop(&c, (ZcX87BinOp)i);
    if (c.out.text_section.length != sizeof expected || memcmp(bytes, expected, sizeof expected)) return 8;
    char *text = NULL;
    size_t size = 0;
    c.asm_st.out = open_memstream(&text, &size);
    if (!c.asm_st.out) return 6;
    const Instr inst = {.op = OP_FSTP_M32REAL, .temp_dest = TEMP_NONE,
        .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE, .imm64 = -20};
    asm_emit_instruction(&c, &inst, 0, 0);
    for (int i = 0; i < ZC_X87_BIN_COUNT; i++) {
        Instr bin = {.op = OP_X87_BIN_POP, .temp_dest = TEMP_NONE,
            .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE, .imm64 = i};
        asm_emit_instruction(&c, &bin, 0, 0);
    }
    const Instr cmp = {.op = OP_X87_CMP_POP2, .temp_dest = TEMP_NONE,
        .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE};
    asm_emit_instruction(&c, &cmp, 0, 0);
    fclose(c.asm_st.out);
    int bad = !text || strcmp(text, "\tfstps\t-20(%rbp)\n"
        "\tfaddp\t%st, %st(1)\n\tfsubrp\t%st, %st(1)\n"
        "\tfmulp\t%st, %st(1)\n\tfdivrp\t%st, %st(1)\n"
        "\tfucomip\t%st(1), %st\n\tfstp\t%st(0)\n");
    free(text);
    return bad ? 7 : 0;
}

int main(void) {
    int result = check_literals();
    if (!result) result = check_arithmetic();
    return result ? result : check_emitters();
}
