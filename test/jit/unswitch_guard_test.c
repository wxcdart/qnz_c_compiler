/* Regression: loop unswitching's preheader guard must recompute the
 * branch condition, not test a stale temp.  The pass copied the loop's
 * CMP and branch but not the COND_SET between them, so the guard branch
 * tested whatever the condition temp held before the loop and every
 * call took the same clone (c-torture execute/20100416-1: movegt
 * returned y for every input).  The peel guard had the same shape and
 * is fixed the same way. */
#include <stdio.h>
#include <stdlib.h>
#include "zero_cc.h"

int main(void) {
    const char *src =
        "int movegt(int x, int y, long long a) {\n"
        "    int i;\n"
        "    int ret = 0;\n"
        "    for (i = 0; i < y; i++) {\n"
        "        if (a >= (long long)0xf000000000000000LL)\n"
        "            ret = x;\n"
        "        else\n"
        "            ret = y;\n"
        "    }\n"
        "    return ret;\n"
        "}\n"
        "\n"
        "struct test { long long val; int ret; };\n"
        "\n"
        "int main(void) {\n"
        "    struct test tests[5];\n"
        "    tests[0].val = (long long)0xf000000000000000LL; tests[0].ret = -1;\n"
        "    tests[1].val = (long long)0xefffffffffffffffLL; tests[1].ret = 1;\n"
        "    tests[2].val = (long long)0xf000000000000001LL; tests[2].ret = -1;\n"
        "    tests[3].val = 0;                              tests[3].ret = -1;\n"
        "    tests[4].val = (long long)0x8000000000000000LL; tests[4].ret = 1;\n"
        "    for (int i = 0; i < 5; i++) {\n"
        "        if (movegt(-1, 1, tests[i].val) != tests[i].ret)\n"
        "            return i + 1;\n"
        "    }\n"
        "    return 0;\n"
        "}\n";

    ZeroCCCompiler *comp = calloc(1, sizeof(ZeroCCCompiler));
    comp->opts.opt_level = OPT_LEVEL_O3;
    char *prep = zero_cc_preprocess(src, NULL);
    zero_cc_tokenize_c99(prep, comp);
    free(prep);
    zero_cc_compile_c99(comp);

    if (comp->diag.had_error) {
        fprintf(stderr, "Compilation error: %s\n", comp->diag.error_msg);
        return 1;
    }

    int ret = zero_cc_execute_jit(comp, NULL);
    printf("unswitch guard JIT result: %d\n", ret);
    if (ret == 0) {
        printf("PASS\n");
    } else {
        printf("FAIL: error code %d\n", ret);
    }

    zero_cc_compiler_free(comp);

    return ret == 0 ? 0 : 1;
}
