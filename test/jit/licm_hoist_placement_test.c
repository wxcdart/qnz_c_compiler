/* Regression: LICM store hoisting must not place the accumulator load or
 * the commit store where paths that never run the loop can reach them.
 * In c-torture execute/991016-1 three switch-case loops share one
 * function: the accumulator load landed before a case label that the
 * switch dispatch branches to (so it never executed on the entry path),
 * and the commit store landed on the shared epilogue label (so every
 * case executed it with a garbage accumulator and a dead address temp,
 * scribbling 8 bytes through an unrelated pointer). */
#include <stdio.h>
#include <stdlib.h>
#include "zero_cc.h"

int main(void) {
    const char *src =
        "typedef int T0;\n"
        "typedef long T1;\n"
        "typedef long long T2;\n"
        "\n"
        "int doit(int sel, int n, void *p) {\n"
        "    T0 * const p0 = p;\n"
        "    T1 * const p1 = p;\n"
        "    T2 * const p2 = p;\n"
        "    switch (sel) {\n"
        "    case 0:\n"
        "        do *p0 += *p0; while (--n);\n"
        "        return *p0 == 0;\n"
        "    case 1:\n"
        "        do *p1 += *p1; while (--n);\n"
        "        return *p1 == 0;\n"
        "    case 2:\n"
        "        do *p2 += *p2; while (--n);\n"
        "        return *p2 == 0;\n"
        "    default:\n"
        "        return -1;\n"
        "    }\n"
        "}\n"
        "\n"
        "int main(void) {\n"
        "    T0 v0; T1 v1; T2 v2;\n"
        "    v0 = 1; doit(0, 5, &v0);\n"
        "    v1 = 1; doit(1, 5, &v1);\n"
        "    v2 = 1; doit(2, 5, &v2);\n"
        "    if (v0 != 32) return 1;\n"
        "    if (v1 != 32) return 2;\n"
        "    if (v2 != 32) return 3;\n"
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
    printf("LICM hoist placement JIT result: %d\n", ret);
    if (ret == 0) {
        printf("PASS\n");
    } else {
        printf("FAIL: error code %d\n", ret);
    }

    zero_cc_compiler_free(comp);

    return ret == 0 ? 0 : 1;
}
