#ifndef ZERO_CC_DRIVER_RV32_PREFIX_H
#define ZERO_CC_DRIVER_RV32_PREFIX_H

/* Included by main.c after the driver headers: when a hosted RV32 link uses
 * a musl prefix in place of a sysroot. */

static bool zc_rv32_prefix_allowed(const CompileOptions *opts, ZeroCCISA isa) {
    if (isa != ISA_RISCV32 || opts->is_shared || opts->sysroot_dir || opts->no_zerocc_rt ||
        opts->linker_script) return false;
    /* Sanitizer runtimes live in the full zero_rt, which overlaps musl. */
    return !(opts->sanitize_address || opts->sanitize_leak || opts->sanitize_overflow ||
             opts->sanitize_report || opts->sanitize_null || opts->sanitize_bool ||
             opts->sanitize_vla_bound || opts->sanitize_ptr_overflow);
}

static void zc_take_rv32_prefix(CompileOptions *opts, const char *prefix) {
    opts->use_sysroot = 1;
    opts->rv32_musl_prefix = true;
    opts->sysroot_dir = prefix;
    if (opts->verbose) fprintf(stderr, "zerocc: using RV32 musl prefix (%s)\n", prefix);
}

/* RV32 with no system linker and no sysroot: the built-in linker would see
 * only zero_rt, so most of libc would be undefined.  A hosted program links
 * the musl prefix (headers, crt1, libc, libm) the system-link path uses. */
static bool use_rv32_musl_prefix(CompileOptions *opts, ZeroCCISA isa) {
    static char prefix[PATH_MAX];
    if (!zc_rv32_prefix_allowed(opts, isa) || opts->no_fpu) return false;
    ZcRv32Musl found = zc_rv32_musl_prefix(prefix, sizeof prefix, false);
    if (found == ZC_RV32_MUSL_WRONG_ABI)
        fprintf(stderr, "zerocc: warning: not linking %s: it is not a hard-float (ilp32d) "
                "build; rerun tools/toolchain/setup_musl_cross.sh --arch riscv32\n", prefix);
    if (found != ZC_RV32_MUSL_OK) return false;
    zc_take_rv32_prefix(opts, prefix);
    /* The prefix's math.h keys FP_FAST_FMA off GCC's predefines. */
    add_macro_opt(opts, 'D', "__FP_FAST_FMA=1");
    add_macro_opt(opts, 'D', "__FP_FAST_FMAF=1");
    return true;
}

/* Joint 15 (15d-3): a soft-float link.  Only $ZC_RV32_MUSL can name the libc
 * (none is vendored), and it must be an ilp32 build.  Without one the request
 * stays -c/-S only. */
static void zc_setup_rv32_soft_link(CompileOptions *opts, ZeroCCISA isa) {
    if (!opts->no_fpu || !zc_rv32_prefix_allowed(opts, isa) || opts->baremetal ||
        opts->emit_object || opts->emit_asm || opts->emit_preproc || opts->run_mode) return;
    const char *env = getenv("ZC_RV32_MUSL");
    char probe[PATH_MAX + 32];
    if (!env || !env[0] || strlen(env) >= PATH_MAX) return;
    snprintf(probe, sizeof probe, "%s/lib/libc.a", env);
    if (access(probe, R_OK) != 0) return;
    snprintf(probe, sizeof probe, "%s/lib/crt1.o", env);
    if (zc_rv32_object_float_abi(probe) != 0) return;
    zc_take_rv32_prefix(opts, env);
    opts->zerocc_link = 1;
    opts->soft_float_ok = 1;
}

#endif
