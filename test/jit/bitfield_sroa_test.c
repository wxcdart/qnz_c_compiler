/* Regression: local structs with bit-field members must not be
 * scalar-replaced (SROA).  Splitting a bit-field into its own slot drops
 * the read-modify-write semantics of the shared storage unit: stores
 * stop truncating to the field width and reads stop sign/zero-extending
 * (c-torture execute/921016-1, execute/20031211-2, execute/compndlit-1). */
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include "zero_cc.h"

int main(void) {
    const char *src =
        "int test_unsigned_truncation(void) {\n"
        "    struct { unsigned int f : 3; } v;\n"
        "    v.f = 131;\n"
        "    if (v.f != 3) return 1;\n"
        "    unsigned int z = v.f;\n"
        "    if (z != 3) return 2;\n"
        "    return 0;\n"
        "}\n"
        "\n"
        "int test_signed_truncation(void) {\n"
        "    int j = 1081;\n"
        "    struct { signed int m : 11; } l;\n"
        "    if ((l.m = j) == j) return 3;\n"
        "    if (l.m != -967) return 4;\n"
        "    return 0;\n"
        "}\n"
        "\n"
        "int test_neighbor_isolation(void) {\n"
        "    struct { unsigned int a : 3; unsigned int b : 5; } v;\n"
        "    v.a = 7;\n"
        "    v.b = 31;\n"
        "    v.a = 2;\n"
        "    if (v.b != 31) return 5;\n"
        "    if (v.a != 2) return 6;\n"
        "    return 0;\n"
        "}\n"
        "\n"
        "int main(void) {\n"
        "    int r = test_unsigned_truncation();\n"
        "    if (r != 0) return r;\n"
        "    r = test_signed_truncation();\n"
        "    if (r != 0) return r;\n"
        "    r = test_neighbor_isolation();\n"
        "    if (r != 0) return r;\n"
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
    printf("Bitfield SROA JIT result: %d\n", ret);
    if (ret == 0) {
        printf("PASS\n");
    } else {
        printf("FAIL: error code %d\n", ret);
    }

    zero_cc_compiler_free(comp);

    return ret == 0 ? 0 : 1;
}
