#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

/* The libm functions behind __builtin_<name>{,f,l}: one table for the result
 * type (semantic typing), the symbol the call resolves to and the parameter
 * types it converts to (lowering).
 *
 * A signature string is the result followed by the parameters:
 *   F  the width's own floating type (double, float or long double)
 *   L  long double regardless of width     P  pointer
 *   i  int        l  long        q  long long */
typedef struct ZcBuiltinLibm {
    const char *name;
    const char *sig;
} ZcBuiltinLibm;

/* Looks up `base` (the name after __builtin_). On a hit *width is 'd', 'f'
 * or 'l'. */
static inline const ZcBuiltinLibm *zc_builtin_libm(const char *base, char *width) {
    static const ZcBuiltinLibm table[] = {
        {"acos", "FF"}, {"asin", "FF"}, {"atan", "FF"}, {"atan2", "FFF"},
        {"cos", "FF"}, {"sin", "FF"}, {"tan", "FF"},
        {"acosh", "FF"}, {"asinh", "FF"}, {"atanh", "FF"},
        {"cosh", "FF"}, {"sinh", "FF"}, {"tanh", "FF"},
        {"exp", "FF"}, {"exp2", "FF"}, {"expm1", "FF"},
        {"frexp", "FFP"}, {"ilogb", "iF"}, {"ldexp", "FFi"},
        {"log", "FF"}, {"log10", "FF"}, {"log1p", "FF"}, {"log2", "FF"},
        {"logb", "FF"}, {"modf", "FFP"}, {"scalbn", "FFi"}, {"scalbln", "FFl"},
        {"cbrt", "FF"}, {"fabs", "FF"}, {"hypot", "FFF"}, {"pow", "FFF"},
        {"sqrt", "FF"}, {"erf", "FF"}, {"erfc", "FF"}, {"lgamma", "FF"},
        {"tgamma", "FF"}, {"ceil", "FF"}, {"floor", "FF"},
        {"nearbyint", "FF"}, {"rint", "FF"}, {"lrint", "lF"}, {"llrint", "qF"},
        {"round", "FF"}, {"lround", "lF"}, {"llround", "qF"}, {"trunc", "FF"},
        {"fmod", "FFF"}, {"remainder", "FFF"}, {"remquo", "FFFP"},
        {"copysign", "FFF"}, {"nextafter", "FFF"}, {"nexttoward", "FFL"},
        {"fdim", "FFF"}, {"fmax", "FFF"}, {"fmin", "FFF"}, {"fma", "FFFF"},
    };
    if (!base) return NULL;
    size_t len = strlen(base);
    /* Exact names first: "erf" and "modf" end in a width letter. */
    for (size_t i = 0; i < sizeof table / sizeof table[0]; i++) {
        if (strcmp(base, table[i].name) == 0) {
            if (width) *width = 'd';
            return &table[i];
        }
    }
    if (len < 2 || (base[len - 1] != 'f' && base[len - 1] != 'l')) return NULL;
    for (size_t i = 0; i < sizeof table / sizeof table[0]; i++) {
        if (strlen(table[i].name) == len - 1 &&
            strncmp(base, table[i].name, len - 1) == 0) {
            if (width) *width = base[len - 1];
            return &table[i];
        }
    }
    return NULL;
}
