/*
 * driver_sysroot.h - bundled sysroot discovery (dev-plan task 7.3).
 *
 * A zerocc release (or a `make sysroot` build tree) carries a sysroot next
 * to the binary so a compile + link needs nothing from the host:
 *
 *     <prefix>/bin/zerocc
 *     <prefix>/lib/zero_rt*.a                 (existing runtime archives)
 *     <prefix>/sysroot/<arch>/include/        musl headers
 *     <prefix>/sysroot/<arch>/lib/            crt1.o crti.o crtn.o libc.a libm.a
 *                                             libzerort.a (compiler-support
 *                                             subset of zero_rt for that ISA)
 *
 * <arch> is one of x86_64, aarch64, aarch32, riscv64, riscv32.  The driver
 * resolves the sysroot relative to /proc/self/exe ($ORIGIN/../sysroot), the
 * same way it already finds zero_rt and (for riscv32) the musl-cross prefix.
 *
 * Lookup order (first valid wins):
 *   1. --sysroot=<dir>      explicit; <dir>/<arch> or <dir> itself
 *   2. $ZC_SYSROOT          same shapes
 *   3. <exe_dir>/../sysroot the bundled one
 * A candidate is valid only if include/stdio.h and lib/libc.a are readable
 * (lib/crt1.o is checked at link time, so header-only compiles work for an
 * ISA whose crt objects are not built yet).
 */
#ifndef ZERO_CC_DRIVER_DRIVER_SYSROOT_H
#define ZERO_CC_DRIVER_DRIVER_SYSROOT_H

#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <stdlib.h>
#include <unistd.h>
#include <limits.h>
#include <sys/stat.h>

#include "zero_cc/types/types.h"

static const char *zc_sysroot_arch_name(ZeroCCISA isa) {
    switch (isa) {
    case ISA_AARCH64: return "aarch64";
    case ISA_AARCH32: return "aarch32";
    case ISA_RISCV64: return "riscv64";
    case ISA_RISCV32: return "riscv32";
    default:          return "x86_64";
    }
}

static bool zc_sysroot_valid(const char *dir) {
    char p[PATH_MAX + 64];
    static const char *need[] = { "include/stdio.h", "lib/libc.a", NULL };
    for (int i = 0; need[i]; i++) {
        if (snprintf(p, sizeof p, "%s/%s", dir, need[i]) >= (int)sizeof p) return false;
        if (access(p, R_OK) != 0) return false;
    }
    return true;
}

/* Try <root>/<arch>, then <root> itself. */
static bool zc_sysroot_try_root(const char *root, ZeroCCISA isa, char *out, size_t out_len) {
    char cand[PATH_MAX];
    if (!root || !root[0]) return false;
    if (snprintf(cand, sizeof cand, "%s/%s", root, zc_sysroot_arch_name(isa)) < (int)sizeof cand &&
        zc_sysroot_valid(cand)) {
        snprintf(out, out_len, "%s", cand);
        return true;
    }
    if (zc_sysroot_valid(root)) {
        snprintf(out, out_len, "%s", root);
        return true;
    }
    return false;
}

/* Directory of the running binary (no trailing slash). */
static bool zc_exe_dir(char *out, size_t out_len) {
    char self[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", self, sizeof self - 1);
    if (n <= 0) return false;
    self[n] = 0;
    char *slash = strrchr(self, '/');
    if (!slash) return false;
    *slash = '\0';
    snprintf(out, out_len, "%s", self);
    return true;
}

/* Path of the bundled sysroot root (<exe_dir>/../sysroot), valid or not. */
static bool zc_bundled_sysroot_root(char *out, size_t out_len) {
    char exe[PATH_MAX];
    if (!zc_exe_dir(exe, sizeof exe)) return false;
    return snprintf(out, out_len, "%s/../sysroot", exe) < (int)out_len;
}

/* Resolve the sysroot for `isa`.  `explicit_dir` is --sysroot (or NULL).
 * Only the bundled location is tried when `bundled_only` is set. */
static bool zc_sysroot_resolve(ZeroCCISA isa, const char *explicit_dir,
                               bool bundled_only, char *out, size_t out_len) {
    if (!bundled_only) {
        if (explicit_dir && explicit_dir[0])
            return zc_sysroot_try_root(explicit_dir, isa, out, out_len);
        const char *env = getenv("ZC_SYSROOT");
        if (env && env[0] && zc_sysroot_try_root(env, isa, out, out_len)) return true;
    }
    char root[PATH_MAX + 16];
    if (!zc_bundled_sysroot_root(root, sizeof root)) return false;
    return zc_sysroot_try_root(root, isa, out, out_len);
}

/* ZeroCC passes RV32 floating-point values in FP registers (ilp32d), so the
 * libc it links must too: a soft-float one links and returns wrong results. */
/* The RISC-V ELF32 float ABI bits (0 soft, 2 single, 4 double), or -1. */
static int zc_rv32_object_float_abi(const char *path) {
    unsigned char h[40];
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    size_t n = fread(h, 1, sizeof h, f);
    fclose(f);
    if (n != sizeof h || h[0] != 0x7f || h[1] != 'E' || h[2] != 'L' || h[3] != 'F' ||
        h[4] != 1 || h[18] != 243 || h[19] != 0) return -1;
    return h[36] & 0x6;
}

static bool zc_rv32_object_is_hard_double(const char *path) {
    return zc_rv32_object_float_abi(path) == 0x4;
}

typedef enum {
    ZC_RV32_MUSL_MISSING,
    ZC_RV32_MUSL_WRONG_ABI, /* `out` names the rejected prefix */
    ZC_RV32_MUSL_OK
} ZcRv32Musl;

/* RV32 musl-cross prefix (Sprint 157): the Debian riscv64 cross gcc ships no
 * rv32 musl, so a hosted RV32 link names an explicit one.  Discovery:
 * (1) $ZC_RV32_MUSL, a prefix dir containing lib/; (2) a bundled sysroot that
 * also carries libgcc.a; (3) the in-tree vendored prefix
 * <exe_dir>/../../third_party/vendor/musl-cross/riscv32.  lib/crt1.o and
 * lib/libgcc.a are machine-generated setup outputs (untracked since Sprint
 * 324), so a fresh clone runs setup_musl_cross.sh once.  The system linker
 * needs libgcc.a; the built-in linker does not. */
static ZcRv32Musl zc_rv32_musl_prefix(char *out, size_t out_len, bool need_libgcc) {
    const char *env = getenv("ZC_RV32_MUSL");
    char cand[PATH_MAX];
    char probe[PATH_MAX + 32];
    if (env && env[0]) {
        if (snprintf(cand, sizeof cand, "%s", env) >= (int)sizeof cand) return ZC_RV32_MUSL_MISSING;
    } else {
        char exe[PATH_MAX];
        if (zc_sysroot_resolve(ISA_RISCV32, NULL, true, cand, sizeof cand)) {
            snprintf(probe, sizeof probe, "%s/lib/libgcc.a", cand);
            bool has_gcc = access(probe, R_OK) == 0;
            snprintf(probe, sizeof probe, "%s/lib/crt1.o", cand);
            if (has_gcc && zc_rv32_object_is_hard_double(probe)) {
                snprintf(out, out_len, "%s", cand);
                return ZC_RV32_MUSL_OK;
            }
        }
        if (!zc_exe_dir(exe, sizeof exe) ||
            snprintf(cand, sizeof cand, "%s/../../third_party/vendor/musl-cross/riscv32",
                     exe) >= (int)sizeof cand) return ZC_RV32_MUSL_MISSING;
    }
    snprintf(probe, sizeof probe, "%s/lib/libc.a", cand);
    if (access(probe, R_OK) != 0) return ZC_RV32_MUSL_MISSING;
    if (need_libgcc) {
        snprintf(probe, sizeof probe, "%s/lib/libgcc.a", cand);
        if (access(probe, R_OK) != 0) return ZC_RV32_MUSL_MISSING;
    }
    snprintf(probe, sizeof probe, "%s/lib/crt1.o", cand);
    if (access(probe, R_OK) != 0) return ZC_RV32_MUSL_MISSING;
    snprintf(out, out_len, "%s", cand);
    return zc_rv32_object_is_hard_double(probe) ? ZC_RV32_MUSL_OK : ZC_RV32_MUSL_WRONG_ABI;
}

/* Identify our packaged Linux/musl root without guessing from libc.a.
 * The inode check also covers symlinks to an older, unmarked local bundle. */
static bool zc_sysroot_is_linux_musl(const char *root) {
    char path[PATH_MAX + 64], bundle[PATH_MAX + 16];
    struct stat selected, candidate;
    if (snprintf(path, sizeof path, "%s/ZEROCC_SYSROOT", root) < (int)sizeof path &&
        stat(path, &candidate) == 0 && S_ISREG(candidate.st_mode)) {
        FILE *marker = fopen(path, "r");
        if (marker) {
            char contract[32];
            bool musl = fgets(contract, sizeof contract, marker) &&
                        strcmp(contract, "linux-musl\n") == 0 && fgetc(marker) == EOF &&
                        !ferror(marker);
            fclose(marker);
            if (musl) return true;
        }
    }
    if (stat(root, &selected) != 0 || !zc_bundled_sysroot_root(bundle, sizeof bundle))
        return false;
    static const ZeroCCISA isas[] = {ISA_X86_64, ISA_AARCH64, ISA_AARCH32, ISA_RISCV64, ISA_RISCV32};
    for (size_t i = 0; i < sizeof isas / sizeof isas[0]; i++) {
        if (zc_sysroot_try_root(bundle, isas[i], path, sizeof path) &&
            stat(path, &candidate) == 0 && selected.st_dev == candidate.st_dev &&
            selected.st_ino == candidate.st_ino) return true;
    }
    return false;
}

static bool zc_reject_linux_sysroot(const char *target) {
    if (!target) return false;
    fprintf(stderr, "zerocc: error: Linux/musl sysroot options do not apply to %s targets\n", target);
    return true;
}

/* System linker binary name for `isa` (matches compile_and_link in main.c). */
static const char *zc_sys_linker_name(ZeroCCISA isa) {
    switch (isa) {
    case ISA_AARCH64: return "aarch64-linux-gnu-gcc";
    case ISA_AARCH32: return "arm-linux-gnueabihf-gcc";
    case ISA_RISCV64: return "riscv64-linux-gnu-gcc";
    case ISA_RISCV32: return "riscv32-linux-gnu-gcc";
    default:          return "gcc";
    }
}

/* Task 7.4: probe PATH for an executable without shelling out. */
static bool zc_find_in_path(const char *prog) {
    if (!prog || !prog[0]) return false;
    if (strchr(prog, '/')) return access(prog, X_OK) == 0;
    const char *path = getenv("PATH");
    if (!path || !path[0]) return false;
    char cand[PATH_MAX];
    const char *p = path;
    while (*p) {
        const char *colon = strchr(p, ':');
        size_t len = colon ? (size_t)(colon - p) : strlen(p);
        size_t plen = strlen(prog);
        if (len > 0 && len + 1 + plen < sizeof cand) {
            memcpy(cand, p, len);
            cand[len] = '/';
            memcpy(cand + len + 1, prog, plen + 1);
            if (access(cand, X_OK) == 0) return true;
        }
        if (!colon) break;
        p = colon + 1;
    }
    return false;
}

#endif
