#ifndef ZERO_CC_DRIVER_FLOAT_REQUEST_H
#define ZERO_CC_DRIVER_FLOAT_REQUEST_H

#include <ctype.h>

/* Joint 15: which flag asks for a target ZeroCC cannot do hardware float on.
 * Code generation is double-precision hard float only, so such a request
 * compiles integer code and fails on the first floating-point use. */

/* `name` inside `s`, not followed by a digit (cortex-m3 is not cortex-m33). */
static bool zc_names_core(const char *s, const char *name) {
    if (!s) return false;
    size_t n = strlen(name);
    for (const char *p = strstr(s, name); p; p = strstr(p + 1, name))
        if (!isdigit((unsigned char)p[n])) return true;
    return false;
}

static bool zc_names_any(const char *s, const char *const *names) {
    for (; *names; names++)
        if (zc_names_core(s, *names)) return true;
    return false;
}

/* Records the float-related flags; the last spelling of each one wins.
 * Returns true when ZeroCC acts on the flag. */
static bool zc_note_float_flag(CompileOptions *opts, const char *arg) {
    if (strncmp(arg, "-march=", 7) == 0) opts->march_arg = arg;
    else if (strncmp(arg, "-mcpu=", 6) == 0) opts->mcpu_arg = arg;
    else if (strncmp(arg, "-mabi=", 6) == 0) opts->mabi_arg = arg;
    else if (strncmp(arg, "-mfloat-abi=", 12) == 0) opts->mfloat_arg = arg;
    else if (strcmp(arg, "-msoft-float") == 0) opts->mfloat_arg = arg;
    else if (strncmp(arg, "-mfpu=", 6) == 0) opts->mfpu_arg = arg;
    else return false;
    return true;
}

/* RISC-V -march without the D extension (G implies it). */
static bool zc_rv_march_lacks_d(const char *arg) {
    if (!arg) return false;
    const char *m = arg + 7;
    if (m[0] != 'r' || m[1] != 'v' || !isdigit((unsigned char)m[2]) ||
        !isdigit((unsigned char)m[3]))
        return false;
    for (m += 4; *m && *m != '_' && *m != '+' && !isdigit((unsigned char)*m); m++)
        if (*m == 'd' || *m == 'g') return false;
    return true;
}

/* Sets opts->no_fpu to the flag that rules out an FPU, or leaves it NULL.
 * Returns -1, with a diagnostic, for a core ZeroCC cannot generate. */
static __attribute__((unused)) int zc_resolve_float_request(CompileOptions *opts, ZeroCCISA isa) {
    const char *t = opts->target_arch;
    if (isa == ISA_AARCH32) {
        static const char *const v6m[] = {"cortex-m0", "cortex-m0plus", "cortex-m1",
            "armv6-m", "armv6s-m", "armv6m", "thumbv6m", NULL};
        static const char *const nofpu[] = {"cortex-m3", "armv7-m", "armv7m",
            "thumbv7m", NULL};
        const char *core = zc_names_any(opts->mcpu_arg, v6m) ? opts->mcpu_arg
                         : zc_names_any(opts->march_arg, v6m) ? opts->march_arg
                         : zc_names_any(t, v6m) ? t : NULL;
        if (core) {
            fprintf(stderr, "zerocc: error: '%s' is ARMv6-M, which is not supported yet\n", core);
            return -1;
        }
        const char *f = opts->mfloat_arg;
        if (f && (strcmp(f, "-msoft-float") == 0 || strcmp(f, "-mfloat-abi=soft") == 0))
            opts->no_fpu = f;
        else if (opts->mfpu_arg && strcmp(opts->mfpu_arg, "-mfpu=none") == 0)
            opts->no_fpu = opts->mfpu_arg;
        else if (zc_names_any(opts->mcpu_arg, nofpu)) opts->no_fpu = opts->mcpu_arg;
        else if (zc_names_any(opts->march_arg, nofpu)) opts->no_fpu = opts->march_arg;
        else if (zc_names_any(t, nofpu)) opts->no_fpu = t;
    } else if (isa == ISA_RISCV32 || isa == ISA_RISCV64) {
        const char *a = opts->mabi_arg;
        if (zc_rv_march_lacks_d(opts->march_arg)) opts->no_fpu = opts->march_arg;
        else if (a && (strncmp(a + 6, "ilp32", 5) == 0 || strncmp(a + 6, "lp64", 4) == 0) &&
                 a[strlen(a) - 1] != 'd')
            opts->no_fpu = a;
    }
    return 0;
}

#endif
