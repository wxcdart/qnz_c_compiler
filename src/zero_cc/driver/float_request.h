#ifndef ZERO_CC_DRIVER_FLOAT_REQUEST_H
#define ZERO_CC_DRIVER_FLOAT_REQUEST_H

#include <ctype.h>

#include "zero_cc/core/preprocessor.h"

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
    if (strcmp(arg, "-marm") == 0 || strcmp(arg, "-mthumb") == 0) opts->mode_arg = arg;
    else if (strncmp(arg, "-march=", 7) == 0) opts->march_arg = arg;
    else if (strncmp(arg, "-mcpu=", 6) == 0) opts->mcpu_arg = arg;
    else if (strncmp(arg, "-mabi=", 6) == 0) opts->mabi_arg = arg;
    else if (strncmp(arg, "-mfloat-abi=", 12) == 0) opts->mfloat_arg = arg;
    else if (strcmp(arg, "-msoft-float") == 0) opts->mfloat_arg = arg;
    else if (strncmp(arg, "-mfpu=", 6) == 0) opts->mfpu_arg = arg;
    else return false;
    return true;
}

/* Width of the FP registers -march names: 64 (D or G, and the default), 32
 * (F only) or 0. */
static __attribute__((unused)) int zc_rv_march_flen(const char *arg) {
    if (!arg) return 64;
    const char *m = arg + 7;
    if (m[0] != 'r' || m[1] != 'v' || !isdigit((unsigned char)m[2]) ||
        !isdigit((unsigned char)m[3]))
        return 64;
    int flen = 0;
    for (m += 4; *m && *m != '_' && *m != '+' && !isdigit((unsigned char)*m); m++) {
        if (*m == 'd' || *m == 'g') return 64;
        if (*m == 'f') flen = 32;
    }
    return flen;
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

/* RV32 -march naming neither M nor G. */
static bool zc_rv32_march_lacks_m(const char *arg) {
    if (!arg || strncmp(arg + 7, "rv32", 4) != 0) return false;
    for (const char *m = arg + 11; *m && *m != '_' && *m != '+' && !isdigit((unsigned char)*m); m++)
        if (*m == 'm' || *m == 'g') return false;
    return true;
}

/* RISC-V C API float macros: flen describes the -march hardware, the
 * float_abi macro the convention ZeroCC emits (soft whenever no_fpu). */
static __attribute__((unused)) void zc_add_riscv_float_defines(
    ZeroCCDefines *d, const CompileOptions *opts, ZeroCCISA isa) {
    if (isa != ISA_RISCV32 && isa != ISA_RISCV64) return;
    const char *names[4];
    const char *values[4] = {"1", "1", "1", "1"};
    size_t n = 0;
    int flen = zc_rv_march_flen(opts->march_arg);
    names[n++] = opts->no_fpu ? "__riscv_float_abi_soft" : "__riscv_float_abi_double";
    if (flen) {
        values[n] = flen == 64 ? "64" : "32";
        names[n++] = "__riscv_flen";
        names[n++] = "__riscv_fdiv";
        names[n++] = "__riscv_fsqrt";
    }
    for (size_t k = 0; k < n; k++) {
        d->defs[d->count].name = strdup(names[k]);
        d->defs[d->count].value = strdup(values[k]);
        d->undef[d->count++] = 0;
    }
}

/* ARMv6-M objects are Thumb code; __ARM_ARCH_6M__ is set with the ARM set. */
static __attribute__((unused)) void zc_add_v6m_defines(ZeroCCDefines *d,
                                                      const CompileOptions *opts) {
    if (!opts->v6m) return;
    d->defs[d->count].name = strdup("__thumb__");
    d->defs[d->count].value = strdup("1");
    d->undef[d->count++] = 0;
}

/* Sets opts->no_fpu to the flag that rules out an FPU, or leaves it NULL.
 * Returns -1, with a diagnostic, for a core ZeroCC cannot generate. */
static __attribute__((unused)) int zc_resolve_float_request(CompileOptions *opts, ZeroCCISA isa) {
    const char *t = opts->target_arch;
    if (isa == ISA_AARCH32) {
        /* No Thumb-2: ARMv6-M and ARMv8-M Baseline. */
        static const char *const baseline[] = {"cortex-m0", "cortex-m0plus", "cortex-m1",
            "armv6-m", "armv6s-m", "armv6m", "thumbv6m", "cortex-m23", "armv8-m.base",
            "thumbv8m.base", NULL};
        static const char *const mprofile[] = {"cortex-m3", "cortex-m4", "cortex-m7",
            "cortex-m33", "cortex-m35p", "cortex-m52", "cortex-m55", "cortex-m85",
            "armv7-m", "armv7m", "armv7e-m", "armv7em", "armv8-m.main", "armv8.1-m.main",
            "thumbv7m", "thumbv7em", "thumbv8m.main", NULL};
        /* No double-precision FPU: none at all, or single precision only. */
        static const char *const nofpu[] = {"cortex-m3", "cortex-m4", "cortex-m33",
            "cortex-m35p", "armv7-m", "armv7m", "thumbv7m", NULL};
        const char *core = zc_names_any(opts->mcpu_arg, baseline) ? opts->mcpu_arg
                         : zc_names_any(opts->march_arg, baseline) ? opts->march_arg
                         : zc_names_any(t, baseline) ? t : NULL;
        if (core) {
            /* Cortex-M has no Linux, so -ffreestanding means bare metal. */
            if (opts->freestanding) opts->baremetal = 1;
            /* Only freestanding integer objects have a lowering so far. */
            const char *fa = opts->mfloat_arg;
            if (opts->run_mode || opts->emit_asm || !opts->baremetal ||
                opts->pic_flag || opts->is_shared || (fa && strstr(fa, "=hard"))) {
                fprintf(stderr, "zerocc: error: '%s' (ARMv6-M or ARMv8-M Baseline) supports only "
                                "bare-metal soft float: -ffreestanding or a board target, without -S, "
                                "PIC or hard float\n", core);
                return -1;
            }
            opts->v6m = 1;
            opts->zerocc_link = 1; /* the bare-metal image is linked here */
            opts->is_thumb = 0;
            opts->no_fpu = core;
            /* Base AAPCS only, as for the FPU-less cores below. */
            opts->soft_float_ok = !(fa && strstr(fa, "=softfp"));
            return 0;
        }
        const char *m = zc_names_any(opts->mcpu_arg, mprofile) ? opts->mcpu_arg
                      : zc_names_any(opts->march_arg, mprofile) ? opts->march_arg
                      : zc_names_any(t, mprofile) ? t : NULL;
        if (m) {
            if (opts->mode_arg && strcmp(opts->mode_arg, "-marm") == 0) {
                fprintf(stderr, "zerocc: error: '%s' is a Thumb-only core; remove -marm\n", m);
                return -1;
            }
            opts->is_thumb = 1;
            if (opts->freestanding && !(t && strstr(t, "linux"))) opts->baremetal = 1;
        }
        const char *f = opts->mfloat_arg, *u = opts->mfpu_arg;
        if (f && (strcmp(f, "-msoft-float") == 0 || strcmp(f, "-mfloat-abi=soft") == 0))
            opts->no_fpu = f;
        /* softfp passes FP values in integer registers. Only the hard-float
         * convention is generated, so FP use must stop here too. */
        else if (f && strcmp(f, "-mfloat-abi=softfp") == 0) opts->no_fpu = f;
        else if (u && (strcmp(u, "-mfpu=none") == 0 || strstr(u, "-sp-"))) opts->no_fpu = u;
        else if (opts->mcpu_arg && strstr(opts->mcpu_arg, "+nofp")) opts->no_fpu = opts->mcpu_arg;
        else if (opts->march_arg && strstr(opts->march_arg, "+nofp")) opts->no_fpu = opts->march_arg;
        else if (zc_names_any(opts->mcpu_arg, nofpu)) opts->no_fpu = opts->mcpu_arg;
        else if (zc_names_any(opts->march_arg, nofpu)) opts->no_fpu = opts->march_arg;
        else if (zc_names_any(t, nofpu)) opts->no_fpu = t;
        /* Soft float is base AAPCS only: neither hard nor softfp. */
        opts->soft_float_ok = opts->no_fpu && (opts->emit_object || opts->emit_asm) &&
                              !(f && (strcmp(f, "-mfloat-abi=hard") == 0 ||
                                      strcmp(f, "-mfloat-abi=softfp") == 0));
    } else if (isa == ISA_RISCV32 || isa == ISA_RISCV64) {
        const char *a = opts->mabi_arg;
        if (zc_rv_march_lacks_d(opts->march_arg)) opts->no_fpu = opts->march_arg;
        else if (a && (strncmp(a + 6, "ilp32", 5) == 0 || strncmp(a + 6, "lp64", 4) == 0) &&
                 a[strlen(a) - 1] != 'd')
            opts->no_fpu = a;
        opts->soft_float_ok = opts->emit_object || opts->emit_asm; /* links: rv32_prefix.h */
        opts->no_muldiv = isa == ISA_RISCV32 && zc_rv32_march_lacks_m(opts->march_arg);
    }
    return 0;
}

#endif
