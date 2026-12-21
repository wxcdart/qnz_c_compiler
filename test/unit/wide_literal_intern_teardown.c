#include <stdio.h>
#include <stdlib.h>

#include "zero_cc.h"

int main(void) {
#if defined(__x86_64__) && !defined(_WIN32)
    static const char src[] =
        "int main(void) { volatile long double x = 0x1p-16445L; "
        "return x == 0.0L || x != 0x1p-16445L; }";
    for (int i = 0; i < 2; ++i) {
        ZeroCCCompiler *comp = calloc(1, sizeof(*comp));
        if (!comp) return 1;
        zero_cc_tokenize_c99(src, comp);
        zero_cc_compile_c99(comp);
        int rc = 1;
        if (comp->diag.had_error) {
            fprintf(stderr, "wide literal compile failed: %s\n", comp->diag.error_msg);
        } else if (comp->quad_consts && comp->quad_const_count) {
            rc = zero_cc_execute_jit(comp, NULL);
        }
        zero_cc_compiler_free(comp);
        if (rc) return 1;
    }
#endif
    return 0;
}
