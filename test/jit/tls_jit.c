#include <stdio.h>
#include <stdlib.h>
#include "zero_cc.h"

int main(void) {
    const char *src =
        "int foo(void) { _Thread_local int tls_var = 5; return tls_var; }\n"
        "int main(void) { return foo(); }\n";
    ZeroCCCompiler *comp = calloc(1, sizeof(ZeroCCCompiler));
    char *prep = zero_cc_preprocess(src, NULL);
    zero_cc_tokenize_c99(prep, comp);
    free(prep);
    zero_cc_compile_c99(comp);
    if (comp->diag.had_error) {
        fprintf(stderr, "Compile error: %s\n", comp->diag.error_msg);
        return 1;
    }
    int result = zero_cc_execute_jit(comp, NULL);
    printf("TLS JIT result: %d (expected 5)\n", result);
    zero_cc_compiler_free(comp);
    return result == 5 ? 0 : 1;
}
