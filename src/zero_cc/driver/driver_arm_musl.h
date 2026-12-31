/*
 * driver_arm_musl.h - AArch32 default (system-linker) link against musl.
 *
 * The built-in headers follow musl (64-bit off_t and time_t), so linking
 * them with the cross toolchain's glibc gave wrong stat, pread and ftello
 * results.  The cross gcc is still the linker; crt and libc come from a
 * musl prefix (a directory with lib/crt1.o, crti.o, crtn.o and libc.a).
 * Lookup order: $ZC_AARCH32_MUSL, the bundled sysroot, then
 * third_party/vendor/musl-cross/aarch32 next to the source tree.
 */
#ifndef ZERO_CC_DRIVER_ARM_MUSL_H
#define ZERO_CC_DRIVER_ARM_MUSL_H

#include "zero_cc/driver/driver_sysroot.h"

static bool zc_arm_musl_valid(const char *dir) {
    static const char *const need[] = {"crt1.o", "crti.o", "crtn.o", "libc.a"};
    char probe[PATH_MAX];
    for (size_t i = 0; i < sizeof need / sizeof need[0]; i++) {
        if (snprintf(probe, sizeof probe, "%s/lib/%s", dir, need[i]) >= (int)sizeof probe ||
            access(probe, R_OK) != 0)
            return false;
    }
    return true;
}

static bool zc_arm_musl_prefix(char *out, size_t out_len) {
    const char *env = getenv("ZC_AARCH32_MUSL");
    char cand[PATH_MAX];
    char exe[PATH_MAX];
    if (env && env[0]) {
        /* An explicit prefix is never silently replaced by another one. */
        return zc_arm_musl_valid(env) && snprintf(out, out_len, "%s", env) < (int)out_len;
    }
    if (zc_sysroot_resolve(ISA_AARCH32, NULL, true, cand, sizeof cand) && zc_arm_musl_valid(cand))
        return snprintf(out, out_len, "%s", cand) < (int)out_len;
    if (!zc_exe_dir(exe, sizeof exe) ||
        snprintf(cand, sizeof cand, "%s/../../third_party/vendor/musl-cross/aarch32", exe) >=
            (int)sizeof cand)
        return false;
    return zc_arm_musl_valid(cand) && snprintf(out, out_len, "%s", cand) < (int)out_len;
}

/* Writes the AArch32 static link command, or prints why it cannot. */
static bool zc_arm_musl_link_cmd(char *cmd, size_t cmd_len, const char *linker,
                                 const char *abi_flags, const char *output,
                                 const char *objs, const char *extra_objs,
                                 const char *rt_arg, const char *lib_args,
                                 const char *gc_args) {
    char p[PATH_MAX];
    if (!zc_arm_musl_prefix(p, sizeof p)) {
        fprintf(stderr,
                "Error: AArch32 musl prefix not found (need lib/crt1.o, crti.o, crtn.o "
                "and libc.a).  Set ZC_AARCH32_MUSL to one, run `make sysroot-cross`, or run "
                "tools/toolchain/setup_musl_cross.sh --arch aarch32 --ccbin "
                "arm-linux-gnueabihf-gcc --host arm-linux-musleabihf.\n");
        return false;
    }
    int n = snprintf(cmd, cmd_len,
                     "%s %s -static -no-pie -nostdlib -Wl,--defsym=link_error=0 -o %s "
                     "%s/lib/crt1.o %s/lib/crti.o %s%s -L%s/lib%s "
                     "-Wl,--start-group %s/lib/libc.a%s -lgcc -Wl,--end-group "
                     "%s/lib/crtn.o%s 2>&1",
                     linker, abi_flags, output, p, p, objs, extra_objs, p, lib_args,
                     p, rt_arg, p, gc_args);
    return n >= 0 && (size_t)n < cmd_len;
}

#endif /* ZERO_CC_DRIVER_ARM_MUSL_H */
