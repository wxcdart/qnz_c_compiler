/* The environment under the program: an OS, or nothing (opts->baremetal).
 * -ffreestanding is a separate question, whether a hosted C library may be
 * assumed, and does not change the OS. */
#ifndef ZERO_CC_DRIVER_ENVIRONMENT_H
#define ZERO_CC_DRIVER_ENVIRONMENT_H

static inline void zc_add_environment_defines(ZeroCCDefines *defines, const CompileOptions *opts) {
    if (opts->baremetal) {
        defines->defs[defines->count].name = strdup("__linux__");
        defines->defs[defines->count].value = NULL;
        defines->undef[defines->count++] = 1;

        defines->defs[defines->count].name = strdup("__unix__");
        defines->defs[defines->count].value = NULL;
        defines->undef[defines->count++] = 1;

        defines->defs[defines->count].name = strdup("__BAREMETAL__");
        defines->defs[defines->count].value = strdup("1");
        defines->undef[defines->count++] = 0;
    }
    defines->defs[defines->count].name = strdup("__STDC_HOSTED__");
    defines->defs[defines->count].value = strdup(opts->baremetal || opts->freestanding ? "0" : "1");
    defines->undef[defines->count++] = 0;
}

#endif /* ZERO_CC_DRIVER_ENVIRONMENT_H */
