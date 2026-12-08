/* Regression (Sprint 412, c-torture pr30984): LICM emits hoisted code just
 * before the loop header label, so a loop header that is also entered by a
 * jump (or has a second outside predecessor) must not be hoisted from. Here
 * `goto top` skips the code placed above the label, so a hoisted a*7 would
 * be read before it was ever computed. */
#include <stdio.h>
#include <stdlib.h>
#include "zero_cc.h"

int main(void) {
    const char *src =
        "int f(int a, int k) {\n"
        "  int s = 0, i = 0;\n"
        "  if (k) goto top;\n"
        "  s = 1;\n"
        "top:\n"
        "  s += a * 7;\n"
        "  i++;\n"
        "  if (i < 5) goto top;\n"
        "  return s;\n"
        "}\n"
        "int main(void) {\n"
        "  if (f(3, 1) != 105) return 1;\n"
        "  if (f(3, 0) != 106) return 2;\n"
        "  return 0;\n"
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
    printf("LICM header side entry JIT result: %d\n", ret);
    printf(ret == 0 ? "PASS\n" : "FAIL: error code %d\n", ret);
    zero_cc_compiler_free(comp);
    return ret == 0 ? 0 : 1;
}
