/* Sprint 419: a brace group at an anonymous struct/union member initializes
 * the whole anonymous group (C11 6.7.9), global and local, struct and union. */
#include <stdio.h>
#include <stdlib.h>
#include "zero_cc.h"

int main(void) {
    const char *src =
        "struct A { struct { char x[4]; char y[4]; }; };\n"
        "union  U { struct { char x[4]; char y[4]; }; char z[8]; };\n"
        "struct B { int pre; struct { int a; char s[4]; }; int post; };\n"
        "struct A ga = {{\"1234\", \"567\"}};\n"
        "union U gu = {{\"1234\", \"567\"}};\n"
        "struct B gb = {1, {2, \"abc\"}, 3};\n"
        "struct A gc = {\"1234\", \"567\"};\n"
        "int main(void) {\n"
        "    struct A la = {{\"1234\", \"567\"}};\n"
        "    union U lu = {{\"1234\", \"567\"}};\n"
        "    struct B lb = {1, {2, \"abc\"}, 3};\n"
        "    if (ga.y[0] != '5' || ga.y[2] != '7' || ga.y[3] != 0) return 1;\n"
        "    if (gu.z[5] != '6' || gu.z[7] != 0) return 2;\n"
        "    if (gb.pre != 1 || gb.a != 2 || gb.s[2] != 'c' || gb.post != 3) return 3;\n"
        "    if (gc.y[1] != '6') return 4;\n"
        "    if (la.y[0] != '5' || la.y[2] != '7') return 5;\n"
        "    if (lu.z[5] != '6') return 6;\n"
        "    if (lb.pre != 1 || lb.a != 2 || lb.s[2] != 'c' || lb.post != 3) return 7;\n"
        "    return 0;\n"
        "}\n";
    ZeroCCCompiler *comp = calloc(1, sizeof(ZeroCCCompiler));
    char *prep = zero_cc_preprocess(src, NULL);
    zero_cc_tokenize_c99(prep, comp);
    free(prep);
    zero_cc_compile_c99(comp);
    if (comp->diag.had_error) {
        fprintf(stderr, "Compilation error: %s\n", comp->diag.error_msg);
        return 1;
    }
    int ret = zero_cc_execute_jit(comp, NULL);
    printf("anon brace init result: %d\n", ret);
    if (ret == 0) printf("PASS\n"); else printf("FAIL: error code %d\n", ret);
    zero_cc_compiler_free(comp);
    return ret == 0 ? 0 : 1;
}
