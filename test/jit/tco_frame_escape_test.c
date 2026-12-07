/* Regression: tail-call optimization must not apply when any local's
 * address was taken in the function.  A self tail call re-enters the body
 * and reinitializes the same slots, so a pointer captured in the previous
 * "frame" silently aliases the new iteration (c-torture execute/20000412-2);
 * a sibling tail call tears the frame down before the callee runs, so a
 * pointer that escaped earlier dangles (execute/20000706-4,
 * execute/20000706-5). */
#include <stdio.h>
#include <stdlib.h>
#include "zero_cc.h"

int main(void) {
    const char *src =
        "int *gp;\n"
        "\n"
        "int self_tco(int a, int *y) {\n"
        "    int x = a;\n"
        "    if (a == 0) return *y;\n"
        "    return self_tco(a - 1, &x);\n"
        "}\n"
        "\n"
        "int sib_check(int b) {\n"
        "    return (*gp != 1 || b != 2) ? 3 : 0;\n"
        "}\n"
        "\n"
        "int sib_caller(int a, int b) {\n"
        "    gp = &a;\n"
        "    return sib_check(b);\n"
        "}\n"
        "\n"
        "struct baz { int a, b, c; };\n"
        "struct baz *gs;\n"
        "\n"
        "int sib_check_struct(int b) {\n"
        "    return (gs->a != 1 || gs->b != 2 || gs->c != 3 || b != 4) ? 4 : 0;\n"
        "}\n"
        "\n"
        "int sib_caller_struct(struct baz a, int b) {\n"
        "    gs = &a;\n"
        "    return sib_check_struct(b);\n"
        "}\n"
        "\n"
        "int main(void) {\n"
        "    int r = self_tco(100, (int *)0);\n"
        "    if (r != 1) return 1;\n"
        "    r = sib_caller(1, 2);\n"
        "    if (r != 0) return r;\n"
        "    struct baz a;\n"
        "    a.a = 1; a.b = 2; a.c = 3;\n"
        "    r = sib_caller_struct(a, 4);\n"
        "    if (r != 0) return r;\n"
        "    return 0;\n"
        "}\n";

    ZeroCCCompiler *comp = calloc(1, sizeof(ZeroCCCompiler));
    comp->opts.opt_level = OPT_LEVEL_O1;
    char *prep = zero_cc_preprocess(src, NULL);
    zero_cc_tokenize_c99(prep, comp);
    free(prep);
    zero_cc_compile_c99(comp);

    if (comp->diag.had_error) {
        fprintf(stderr, "Compilation error: %s\n", comp->diag.error_msg);
        return 1;
    }

    int ret = zero_cc_execute_jit(comp, NULL);
    printf("TCO frame escape JIT result: %d\n", ret);
    if (ret == 0) {
        printf("PASS\n");
    } else {
        printf("FAIL: error code %d\n", ret);
    }

    zero_cc_compiler_free(comp);

    return ret == 0 ? 0 : 1;
}
