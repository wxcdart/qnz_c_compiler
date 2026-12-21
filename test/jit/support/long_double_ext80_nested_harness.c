#include <stdio.h>
#include <stdlib.h>

#include "zero_cc.h"
#include "long_double_ext80_nested_payload.h"

int main(void) {
    ZeroCCCompiler *comp = calloc(1, sizeof(*comp));
    if (!comp) return 1;
    char *prep = zero_cc_preprocess(long_double_ext80_nested_payload, NULL);
    if (!prep) {
        zero_cc_compiler_free(comp);
        return 1;
    }
    zero_cc_tokenize_c99(prep, comp);
    free(prep);
    zero_cc_compile_c99(comp);
    int ret = -1;
    if (comp->diag.had_error) {
        fprintf(stderr, "Compilation error: %s\n", comp->diag.error_msg);
    } else {
        ret = zero_cc_execute_jit(comp, NULL);
    }
    zero_cc_compiler_free(comp);
    if (ret != 0) fprintf(stderr, "ext80 nested callback JIT result: %d\n", ret);
    return ret != 0;
}
