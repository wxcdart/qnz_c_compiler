#ifndef ZERO_CC_TYPES_GLOBAL_VARS_H
#define ZERO_CC_TYPES_GLOBAL_VARS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "zero_cc/types/type_system.h"
#include "zero_cc/types/symbols.h"

/* Global Variable Declaration */
struct ZeroCCGlobalVar {
    char name[128];
    ZeroCCType type;
    size_t data_offset;       /* Offset in data_section (JIT/TLS: TLS block offset) */
    size_t size;              /* Size in bytes */
    bool is_static;           /* Internal linkage */
    bool has_initializer;     /* Has = expression */
    bool is_tls;              /* _Thread_local (static TLS) */
    bool is_extern;           /* Sprint 975: extern declaration, no storage in this TU */
    bool is_bss;              /* Zero-initialized, no explicit initializer -> .bss */
    bool is_rodata;           /* Sprint 636: zir rodata blob; data_offset is a .rodata offset */
    bool asm_referenced;      /* Already-emitted compiler assembly names this object */
    char alias_target[128];   /* GNU __attribute__((alias("tgt"))): storage lives at tgt */
    char section[64];         /* __attribute__((section("name"))): named ELF section (AOT -c); empty = default */
    size_t named_sec_off;    /* offset of this object within its named section (AOT -c emission) */
    int is_weak;              /* GNU __attribute__((weak)): STB_WEAK binding at AOT -c */
    uint8_t visibility;       /* ZcSymVisibility (ELF STV_*) */
    bool visibility_explicit; /* true when set via __attribute__((visibility(...))) */
    bool is_dllimport;        /* Windows PE/COFF __declspec(dllimport) */
    bool is_dllexport;        /* Windows PE/COFF __declspec(dllexport) */
    /* LTO (Link-Time Optimization, -flto) state */
    int owner_tu;             /* Owning translation unit index */
    bool lto_is_const_val;    /* Cross-TU constant global scalar propagation */
    int64_t lto_const_val;    /* Constant scalar value */
    bool lto_eliminated;      /* Eliminated by dead-global pruning */
    char init_fn_target[128]; /* Target function name if initialized to a function address (Sprint 225) */
};

/* Global variable storage (M2: dynamic table - grows on demand, no fixed cap) */
#define ZERO_CC_GLOBALS_INITIAL_CAPACITY 64
#define ZERO_CC_BSS_THRESHOLD 256  /* Size above which zero-init globals go to .bss */

/* Name -> index hash (FNV-1a, open addressing).  Without it, add_global_var's
 * dedup and find_global_var both do O(N) strcmp scans - O(N^2) for the
 * 100k-global limits tests (compile/limits-externalid.c hung). */
static inline uint32_t zero_cc_gname_hash_str(const char *s) {
    uint32_t h = 2166136261u;
    while (*s) { h ^= (unsigned char)*s; h *= 16777619u; s++; }
    return h;
}

static inline void zero_cc_gname_hash_reset(ZeroCCCompiler *c) {
    if (!c) return;
    if (c->syms.g_name_hash) { free(c->syms.g_name_hash); c->syms.g_name_hash = NULL; }
    if (c->syms.g_name_hash_sig) { free(c->syms.g_name_hash_sig); c->syms.g_name_hash_sig = NULL; }
    c->syms.g_name_hash_cap = 0;
}

static inline void zero_cc_gname_hash_insert(ZeroCCCompiler *c, const char *name, size_t idx, size_t count) {
    if (!c) return;
    uint32_t h = zero_cc_gname_hash_str(name);
    if (c->syms.g_name_hash_cap == 0 || count * 10 > c->syms.g_name_hash_cap * 7) {
        size_t ncap = c->syms.g_name_hash_cap ? c->syms.g_name_hash_cap * 2 : 1024;
        while (count * 10 > ncap * 7) ncap *= 2;
        size_t *nh = (size_t *)calloc(ncap, sizeof(size_t));
        uint32_t *ns = (uint32_t *)calloc(ncap, sizeof(uint32_t));
        if (!nh || !ns) { free(nh); free(ns); return; }
        for (size_t i = 0; i < c->syms.g_name_hash_cap; i++) {
            if (c->syms.g_name_hash[i]) {
                size_t ti = c->syms.g_name_hash[i] - 1;
                uint32_t th = zero_cc_gname_hash_str(c->syms.global_vars[ti].name);
                size_t t = th % ncap;
                while (nh[t]) t = (t + 1) % ncap;
                nh[t] = c->syms.g_name_hash[i];
                ns[t] = th;
            }
        }
        free(c->syms.g_name_hash);
        free(c->syms.g_name_hash_sig);
        c->syms.g_name_hash = nh;
        c->syms.g_name_hash_sig = ns;
        c->syms.g_name_hash_cap = ncap;
    }
    size_t t = h % c->syms.g_name_hash_cap;
    while (c->syms.g_name_hash[t]) t = (t + 1) % c->syms.g_name_hash_cap;
    c->syms.g_name_hash[t] = idx + 1;
    c->syms.g_name_hash_sig[t] = h;
}

static inline size_t zero_cc_gname_hash_find(const ZeroCCCompiler *c, const char *name) {
    if (!c || c->syms.g_name_hash_cap == 0 || !c->syms.g_name_hash) return (size_t)-1;
    uint32_t h = zero_cc_gname_hash_str(name);
    size_t t = h % c->syms.g_name_hash_cap;
    while (c->syms.g_name_hash[t]) {
        if (c->syms.g_name_hash_sig[t] == h &&
            strcmp(c->syms.global_vars[c->syms.g_name_hash[t] - 1].name, name) == 0) {
            return c->syms.g_name_hash[t] - 1;
        }
        t = (t + 1) % c->syms.g_name_hash_cap;
    }
    return (size_t)-1;
}

/* Reset global variable state at compilation start (table kept for reuse) */
static inline void reset_global_vars(ZeroCCCompiler *c) {
    if (!c) return;
    c->syms.global_var_count = 0;
    zero_cc_gname_hash_reset(c);
}

/* Ensure capacity for `c->syms.global_var_count + extra` entries (multi-TU driver
 * re-appends snapshot entries after each per-TU compile wipe). */
static inline int zero_cc_global_vars_reserve(ZeroCCCompiler *c, size_t extra) {
    if (!c) return -1;
    if (c->syms.global_var_count + extra <= c->syms.global_var_capacity) return 0;
    size_t new_cap = c->syms.global_var_capacity ? c->syms.global_var_capacity : ZERO_CC_GLOBALS_INITIAL_CAPACITY;
    while (new_cap < c->syms.global_var_count + extra) new_cap *= 2;
    ZeroCCGlobalVar *grown = (ZeroCCGlobalVar *)realloc(c->syms.global_vars, new_cap * sizeof(ZeroCCGlobalVar));
    if (!grown) return -1;
    c->syms.global_vars = grown;
    c->syms.global_var_capacity = new_cap;
    return 0;
}

/* Joint 6.1 remainder (Sprint 1526): visibility declaration merging.
 * An explicit attribute beats an implicit/-fvisibility default in either
 * declaration order; conflicting explicit values keep the first and warn,
 * matching GCC. Extern objects register in the function table
 * (is_object), so a definition must consult those entries too. */
static inline void zc_vis_conflict_warn(const char *name) {
    fprintf(stderr,
            "warning: redeclaration of '%s' with different visibility "
            "(old visibility preserved)\n", name);
}

/* First explicit visibility among function-table entries for name, or -1. */
static inline int zc_vis_fn_explicit(const ZeroCCCompiler *c, const char *name) {
    for (size_t i = 0; i < c->syms.function_count; i++) {
        const ZeroCCFunction *fn = &c->syms.functions[i];
        if (fn->visibility_explicit && !fn->is_static &&
            strcmp(fn->name, name) == 0)
            return fn->visibility;
    }
    return -1;
}

static inline void zc_vis_fn_apply_all(ZeroCCCompiler *c, const char *name,
                                       uint8_t vis) {
    for (size_t i = 0; i < c->syms.function_count; i++) {
        ZeroCCFunction *fn = &c->syms.functions[i];
        if (!fn->is_static && strcmp(fn->name, name) == 0) {
            fn->visibility = vis;
            fn->visibility_explicit = true;
        }
    }
}

/* Add global variable, return index or -1 on allocation failure */
static inline int add_global_var(ZeroCCCompiler *c, const char *name, ZeroCCType type, size_t offset, size_t size, bool is_static, bool has_init) {
    zc_reject_complex_x86_f128(c, &type);
    if (!c) return -1;
    /* A definition following a tentative/extern declaration of the same
     * name must UPDATE that entry, not create a duplicate: find_global_var
     * returns the first match, so a stale extern entry (size 0, offset 0)
     * would shadow the real storage and `*aa` would dereference address 0
     * (c-torture execute/20000403-1). */
    size_t existing = zero_cc_gname_hash_find(c, name);
    if (existing != (size_t)-1) {
        ZeroCCGlobalVar *prev = &c->syms.global_vars[existing];
        bool same_tu = prev->owner_tu == c->tu_index;
        if (prev->has_initializer && has_init && same_tu)
            diag_report_error_at_token(c, "redefinition of '%s'", name);
        /* A tentative or extern redeclaration after an initialized definition
         * (C11 6.9.2) keeps that definition's storage and value. */
        if (!prev->has_initializer || has_init || !(same_tu || (!prev->is_static && !is_static))) {
            prev->type = type;
            prev->data_offset = offset;
            prev->size = size;
            prev->is_static = is_static;
            prev->has_initializer = has_init;
            prev->is_extern = false; /* definition supersedes extern decl */
            prev->is_bss = (!has_init && size >= ZERO_CC_BSS_THRESHOLD);
        }
        if (c->pend.section[0]) {
            strncpy(c->syms.global_vars[existing].section, c->pend.section, sizeof(c->syms.global_vars[existing].section) - 1);
            c->syms.global_vars[existing].section[sizeof(c->syms.global_vars[existing].section) - 1] = '\0';
        }
        if (c->pend.weak) c->syms.global_vars[existing].is_weak = 1;
        if (c->pend.visibility_set && !is_static) {
            ZeroCCGlobalVar *egv = &c->syms.global_vars[existing];
            int prior = egv->visibility_explicit ? egv->visibility
                                                 : zc_vis_fn_explicit(c, name);
            if (prior >= 0 && prior != c->pend.visibility) {
                zc_vis_conflict_warn(name);
                egv->visibility = (uint8_t)prior;
            } else {
                egv->visibility = c->pend.visibility;
                zc_vis_fn_apply_all(c, name, c->pend.visibility);
            }
            egv->visibility_explicit = true;
        } else if (!c->syms.global_vars[existing].visibility_explicit && !is_static) {
            int prior = zc_vis_fn_explicit(c, name);
            if (prior >= 0) {
                c->syms.global_vars[existing].visibility = (uint8_t)prior;
                c->syms.global_vars[existing].visibility_explicit = true;
            } else {
                c->syms.global_vars[existing].visibility = c->opts.default_visibility;
            }
        }
        if (c->pend.dllimport) c->syms.global_vars[existing].is_dllimport = true;
        if (c->pend.dllexport) c->syms.global_vars[existing].is_dllexport = true;
        return (int)existing;
    }
    if (c->syms.global_var_count >= c->syms.global_var_capacity) {
        size_t new_cap = c->syms.global_var_capacity ? c->syms.global_var_capacity * 2 : ZERO_CC_GLOBALS_INITIAL_CAPACITY;
        ZeroCCGlobalVar *grown = (ZeroCCGlobalVar *)realloc(c->syms.global_vars, new_cap * sizeof(ZeroCCGlobalVar));
        if (!grown) return -1; /* allocation failure only */
        c->syms.global_vars = grown;
        c->syms.global_var_capacity = new_cap;
    }
    ZeroCCGlobalVar *gv = &c->syms.global_vars[c->syms.global_var_count++];
    memset(gv, 0, sizeof(*gv));
    strncpy(gv->name, name, sizeof(gv->name) - 1);
    gv->name[sizeof(gv->name) - 1] = '\0';
    gv->type = type;
    gv->data_offset = offset;
    gv->size = size;
    gv->is_static = is_static;
    gv->has_initializer = has_init;
    gv->is_tls = false;
    gv->is_bss = (!has_init && size >= ZERO_CC_BSS_THRESHOLD);
    gv->alias_target[0] = '\0';
    gv->section[0] = '\0';
    gv->owner_tu = c->tu_index;
    if (c->pend.section[0]) {
        strncpy(gv->section, c->pend.section, sizeof(gv->section) - 1);
        gv->section[sizeof(gv->section) - 1] = '\0';
    }
    gv->is_weak = c->pend.weak;
    {
        int prior = is_static ? -1 : zc_vis_fn_explicit(c, name);
        if (c->pend.visibility_set && !is_static) {
            if (prior >= 0 && prior != c->pend.visibility) {
                zc_vis_conflict_warn(name);
                gv->visibility = (uint8_t)prior;
            } else {
                gv->visibility = c->pend.visibility;
                zc_vis_fn_apply_all(c, name, c->pend.visibility);
            }
            gv->visibility_explicit = true;
        } else if (prior >= 0) {
            gv->visibility = (uint8_t)prior;
            gv->visibility_explicit = true;
        } else {
            gv->visibility = is_static ? (uint8_t)ZC_SYM_VIS_DEFAULT
                                       : c->opts.default_visibility;
            gv->visibility_explicit = false;
        }
    }
    gv->is_dllimport = c->pend.dllimport ? true : false;
    gv->is_dllexport = c->pend.dllexport ? true : false;
    zero_cc_gname_hash_insert(c, name, c->syms.global_var_count - 1, c->syms.global_var_count);
    return (int)(c->syms.global_var_count - 1);
}

/* Find global variable by name, return pointer or NULL.  GNU
 * __attribute__((alias("tgt"))) entries are resolved transparently to the
 * target's entry so every use of the alias name (value load/store,
 * address-of, data relocs) hits the target's storage and symbol.  The
 * target must already be registered (file-scope globals are all
 * registered before function bodies lower); if it is not yet, the alias's
 * own entry is returned as a fallback. */
static inline ZeroCCGlobalVar *find_global_var(const ZeroCCCompiler *c, const char *name) {
    if (!c) return NULL;
    /* An inlined callee's parameter hides a global of the same name. */
    for (int p = 0; c->lowering.inlining.active_depth > 0 && p < c->lowering.inlining.param_count; p++)
        if (c->lowering.inlining.param_names[p] && strcmp(name, c->lowering.inlining.param_names[p]) == 0)
            return NULL;
    size_t hit = zero_cc_gname_hash_find(c, name);
    if (hit != (size_t)-1) {
        ZeroCCGlobalVar *gv = &c->syms.global_vars[hit];
        int guard = 0;
        while (gv->alias_target[0] && guard++ < 8) {
            size_t t = zero_cc_gname_hash_find(c, gv->alias_target);
            if (t == (size_t)-1) break;
            gv = &c->syms.global_vars[t];
        }
        if (!gv->lto_eliminated) return gv;
    }
    for (size_t i = 0; i < c->syms.global_var_count; i++) {
        if (!c->syms.global_vars[i].lto_eliminated && strcmp(c->syms.global_vars[i].name, name) == 0) {
            return &c->syms.global_vars[i];
        }
    }
    return NULL;
}

static inline ZeroCCGlobalVar *zero_cc_find_global_var(const ZeroCCCompiler *c, const char *name) {
    return find_global_var(c, name);
}

static inline int zero_cc_add_global_var(ZeroCCCompiler *c, const char *name, ZeroCCType type, size_t offset, size_t size, bool is_static, bool has_init) {
    zc_reject_complex_ll32(c, &type);
    return add_global_var(c, name, type, offset, size, is_static, has_init);
}

#endif /* ZERO_CC_TYPES_GLOBAL_VARS_H */
