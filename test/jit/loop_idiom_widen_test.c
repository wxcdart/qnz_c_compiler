/* Regression: loop idiom recognition must not turn a widening or
 * narrowing element copy into memcpy.  In c-torture execute/pr51933,
 * `for (i = 0; i < 18; i++) s[i] = c[i];` with unsigned short s[] and
 * unsigned char c[] was lowered to memcpy(s, c, 18 * 2): the source
 * bytes landed contiguously instead of zero-extended per element and
 * the read ran past the end of c[]. */
#include <stdio.h>
#include <stdlib.h>
#include "zero_cc.h"

int main(void) {
    const char *src =
        "static unsigned char v2[256], v3[256];\n"
        "\n"
        "int main(void) {\n"
        "    char buf[18];\n"
        "    unsigned short s[18];\n"
        "    unsigned char c[18] = \"abcdefghijklmnopq\";\n"
        "    int i;\n"
        "    for (i = 0; i < 256; i++) {\n"
        "        v2[i] = i;\n"
        "        v3[i] = i + 1;\n"
        "    }\n"
        "    for (i = 0; i < 18; i++)\n"
        "        s[i] = c[i];\n"
        "    s[5] |= 0x600;\n"
        "    s[6] |= 0x500;\n"
        "    s[11] |= 0x2000;\n"
        "    s[15] |= 0x500;\n"
        "    for (i = 0; i < 17; i++) {\n"
        "        unsigned short u = s[i];\n"
        "        buf[i] = u < 0x0100 ? v2[u] : v3[u & 0xff];\n"
        "    }\n"
        "    buf[17] = 0;\n"
        "    static const char expected[18] = \"abcdeghhijkmmnoqq\";\n"
        "    for (i = 0; i < 18; i++) {\n"
        "        if (buf[i] != expected[i])\n"
        "            return 1;\n"
        "    }\n"
        "    return 0;\n"
        "}\n";

    ZeroCCCompiler *comp = calloc(1, sizeof(ZeroCCCompiler));
    comp->opts.opt_level = OPT_LEVEL_O2;
    char *prep = zero_cc_preprocess(src, NULL);
    zero_cc_tokenize_c99(prep, comp);
    free(prep);
    zero_cc_compile_c99(comp);

    if (comp->diag.had_error) {
        fprintf(stderr, "Compilation error: %s\n", comp->diag.error_msg);
        return 1;
    }

    int ret = zero_cc_execute_jit(comp, NULL);
    printf("loop idiom widening JIT result: %d\n", ret);
    if (ret == 0) {
        printf("PASS\n");
    } else {
        printf("FAIL: error code %d\n", ret);
    }

    zero_cc_compiler_free(comp);

    return ret == 0 ? 0 : 1;
}
