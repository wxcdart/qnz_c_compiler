#ifndef ZERO_CC_TYPES_SYMBOL_MGMT_H
#define ZERO_CC_TYPES_SYMBOL_MGMT_H

#include <stdbool.h>
#include <string.h>
#include <dlfcn.h>

/* High-speed FNV-1a 32-bit string hashing for local symbols */
static inline uint32_t zero_cc_local_hash(const char *str) {
    uint32_t h = 2166136261U;
    if (!str) return h;
    while (*str) {
        h ^= (uint8_t)(*str++);
        h *= 16777619U;
    }
    return h;
}

/* Unspellable compiler temporary holding the result across cleanup calls.
 * It is allocated after parsing, outside the source's local-index bounds. */
#define ZC_CLEANUP_RETURN_NAME "<cleanup return>"

/* Symbol & Scope Management: O(1) hashed lookup */
/* Find a local by name, honoring the current block-scope bound
 * (c->loc.lookup_bound): symbols at index >= bound were declared in a
 * later sibling block and must not shadow this scope's references.
 * bound < 0 means unbounded (see loc.lookup_bound in symbols.h). */
static inline ZeroCCSym* zero_cc_find_local(ZeroCCCompiler *c, const char *name) {
    if (!c || !name || !c->loc.syms || c->loc.count == 0) return NULL;
    size_t bound = (c->loc.lookup_bound >= 0) ? (size_t)c->loc.lookup_bound : c->loc.count;
    if (name[0] == '<' && strcmp(name, ZC_CLEANUP_RETURN_NAME) == 0) bound = c->loc.count;
    if (bound > c->loc.count) bound = c->loc.count;
    if (c->loc.hash_buckets && c->loc.hash_bucket_count > 0 && c->loc.hash_next) {
        uint32_t h = zero_cc_local_hash(name);
        size_t b_idx = (size_t)(h & (c->loc.hash_bucket_count - 1));
        int32_t idx = c->loc.hash_buckets[b_idx];
        while (idx >= 0) {
            if ((size_t)idx < bound && !c->loc.syms[idx].scope_ended &&
                strcmp(c->loc.syms[idx].name, name) == 0) {
                return &c->loc.syms[idx];
            }
            idx = c->loc.hash_next[idx];
        }
        return NULL;
    }
    for (size_t i = bound; i > 0; i--) {
        if (!c->loc.syms[i - 1].scope_ended && strcmp(c->loc.syms[i - 1].name, name) == 0) {
            return &c->loc.syms[i - 1];
        }
    }
    return NULL;
}

/* Hide the locals [from, to) from name lookup: their C scope has closed. */
static inline void zc_end_local_scope(ZeroCCCompiler *c, size_t from, size_t to) {
    for (size_t i = from; i < to && i < c->loc.count; i++) c->loc.syms[i].scope_ended = true;
}

/* A parsed body is walked again, by passes that bound lookup themselves. */
static inline void zc_reopen_local_scopes(ZeroCCCompiler *c) {
    for (size_t i = 0; i < c->loc.count; i++) c->loc.syms[i].scope_ended = false;
}

/* Find a thread‑local variable by name. Returns the opaque handle used by the TLS backend, or NULL if not found. */
static inline void *zero_cc_find_tls(ZeroCCCompiler *c, const char *name) {
    for (size_t i = 0; i < c->thread_local_count; i++) {
        if (strcmp(c->thread_locals[i].name, name) == 0) {
            return &c->thread_locals[i];
        }
    }
    return NULL;
}

static inline void zero_cc_local_hash_rehash(ZeroCCCompiler *c, size_t new_bucket_count) {
    int32_t *new_buckets = (int32_t *)malloc(new_bucket_count * sizeof(int32_t));
    if (!new_buckets) return;
    for (size_t b = 0; b < new_bucket_count; b++) new_buckets[b] = -1;

    for (size_t i = 0; i < c->loc.count; i++) {
        uint32_t h = zero_cc_local_hash(c->loc.syms[i].name);
        size_t b_idx = (size_t)(h & (new_bucket_count - 1));
        c->loc.hash_next[i] = new_buckets[b_idx];
        new_buckets[b_idx] = (int32_t)i;
    }

    if (c->loc.hash_buckets) free(c->loc.hash_buckets);
    c->loc.hash_buckets = new_buckets;
    c->loc.hash_bucket_count = new_bucket_count;
}

static inline ZeroCCSym* zero_cc_add_local(ZeroCCCompiler *c, const char *name, ZeroCCType type) {
    if (!c->loc.syms || c->loc.count >= c->loc.capacity) {
        size_t new_cap = c->loc.capacity ? c->loc.capacity * 2 : 64;
        ZeroCCSym *new_locals = (ZeroCCSym *)realloc(c->loc.syms, new_cap * sizeof(ZeroCCSym));
        if (!new_locals) return NULL;
        c->loc.syms = new_locals;

        int32_t *new_next = (int32_t *)realloc(c->loc.hash_next, new_cap * sizeof(int32_t));
        if (!new_next) return NULL;
        c->loc.hash_next = new_next;
        c->loc.capacity = new_cap;
    }

    /* Initialize or grow hash bucket table if needed */
    if (!c->loc.hash_buckets || c->loc.hash_bucket_count == 0) {
        c->loc.hash_bucket_count = 64;
        c->loc.hash_buckets = (int32_t *)malloc(c->loc.hash_bucket_count * sizeof(int32_t));
        if (c->loc.hash_buckets) {
            for (size_t b = 0; b < c->loc.hash_bucket_count; b++) c->loc.hash_buckets[b] = -1;
        }
    } else if (c->loc.count >= (c->loc.hash_bucket_count * 3) / 4) {
        zero_cc_local_hash_rehash(c, c->loc.hash_bucket_count * 2);
    }

    zc_reject_complex_ll32(c, &type);
    zc_reject_complex_x86_f128(c, &type);
    size_t new_idx = c->loc.count++;
    ZeroCCSym *sym = &c->loc.syms[new_idx];
    /* Clear the whole slot: local_count is reset per function but the slot
     * array is persistent, so a fresh local can otherwise inherit stale
     * fields (e.g. is_static_local) from the previous function's local at
     * the same index. */
    memset(sym, 0, sizeof(*sym));
    snprintf(sym->name, sizeof(sym->name), "%s", name);
    sym->type = type;
    if (c->lex.tokens && c->lex.token_pos < c->lex.token_count) {
        sym->line = (uint32_t)c->lex.tokens[c->lex.token_pos].line;
        sym->col = (uint16_t)c->lex.tokens[c->lex.token_pos].col;
    }

    /* Link into hash table bucket */
    if (c->loc.hash_buckets && c->loc.hash_next) {
        uint32_t h = zero_cc_local_hash(name);
        size_t b_idx = (size_t)(h & (c->loc.hash_bucket_count - 1));
        c->loc.hash_next[new_idx] = c->loc.hash_buckets[b_idx];
        c->loc.hash_buckets[b_idx] = (int32_t)new_idx;
    }

    size_t alignment = type.align ? type.align : 8;
    if (alignment < 8) alignment = 8;
    if (decl_align_spec > 0) {
        if ((size_t)decl_align_spec > alignment) alignment = (size_t)decl_align_spec;
    }
    size_t alloc_sz = type.size ? type.size : alignment;
    /* VLA local (any dimension of the array chain is VLA - e.g.
     * `int a[2][N]` has the flag on the inner chunk only): reserve
     * 24 bytes so the saved-SP slot (offset-8) and stride slot
     * (offset-16) never collide with the previous local.  A struct/
     * union with VLA members (GNU) needs the same shape: the slot
     * holds the runtime-allocated object pointer. */
    {
        int vla_chain = 0;
        for (const ZeroCCType *tt = &type; tt && !vla_chain; tt = tt->base) {
            if (tt->tag == TYPE_PTR) break;
            if (tt->tag == TYPE_ARRAY && tt->is_vla) vla_chain = 1;
            else if ((tt->tag == TYPE_STRUCT || tt->tag == TYPE_UNION) && tt->is_vla_struct) vla_chain = 1;
            else if (tt->tag != TYPE_ARRAY) break;
        }
        type.is_vla = vla_chain; /* normalize: flag the outer type too */
    }
    if (type.is_vla) alloc_sz = 24; /* [0..7]=data ptr, [8..15]=saved SP, [16..23]=inner runtime stride */
    bool add_rz = c->opts.sanitize_address && (alloc_sz > 8 || type.tag == TYPE_ARRAY || type.tag == TYPE_STRUCT);
    if (add_rz) {
        c->loc.stack_frame += 16; /* left redzone */
        c->loc.stack_frame = (c->loc.stack_frame + (int32_t)alignment - 1) & ~((int32_t)alignment - 1);
    }
    c->loc.stack_frame += (int32_t)alloc_sz;
    c->loc.stack_frame = (c->loc.stack_frame + (int32_t)alignment - 1) & ~((int32_t)alignment - 1);
    sym->stack_offset = c->loc.stack_frame;
    if (add_rz) {
        c->loc.stack_frame += 16; /* right redzone */
        c->loc.stack_frame = (c->loc.stack_frame + 15) & ~15;
    }
    sym->is_param = false;
    sym->param_reg_idx = -1;
    sym->is_vla = type.is_vla;
    {
        const ZeroCCType *tt = &type;
        sym->is_vla_struct = 0;
        for (; tt; tt = tt->base) {
            if (tt->tag == TYPE_PTR) break;
            if (tt->tag == TYPE_ARRAY) { if (!tt->base) break; continue; }
            if ((tt->tag == TYPE_STRUCT || tt->tag == TYPE_UNION) && tt->is_vla_struct) sym->is_vla_struct = 1;
            break;
        }
    }
    sym->is_atomic = type.is_atomic;
    sym->is_const = type.is_const;
    sym->is_volatile = type.is_volatile;
    sym->is_restrict = type.is_restrict;
    sym->is_promoted = false;
    sym->promoted_vreg = -1;
    decl_align_spec = 0;
    return sym;
}

static inline Arena *zero_cc_get_fn_arena(ZeroCCCompiler *c) {
    if (!c->syms.fn_arena) {
        c->syms.fn_arena = arena_create(4096);
    }
    return c->syms.fn_arena;
}

/* Incrementally extend the function-name hash to cover entries
 * [fn_hash_upto, function_count).  The functions table is append-only, so
 * each entry is hashed exactly once; same-named entries (prototype +
 * definition) chain through fn_hash_next.  A capacity overrun rehashes the
 * covered range (rare - capacity doubles). */
static inline void zero_cc_fn_hash_extend(ZeroCCCompiler *c) {
    if (c->syms.fn_hash_upto >= c->syms.function_count) return;
    if (!c->syms.fn_hash) {
        if (!c->syms.fn_hash_next) {
            c->syms.fn_hash_next = (int32_t *)malloc(ZERO_CC_MAX_FUNCTIONS * sizeof(int32_t));
            if (!c->syms.fn_hash_next) { c->syms.fn_hash_upto = c->syms.function_count; return; }
        }
        size_t cap = 256;
        while (cap < c->syms.function_count * 2) cap *= 2;
        c->syms.fn_hash_cap = cap;
        c->syms.fn_hash = (int32_t *)calloc(cap, sizeof(int32_t));
        if (!c->syms.fn_hash) { c->syms.fn_hash_upto = c->syms.function_count; return; }
        for (size_t i = 0; i < cap; i++) c->syms.fn_hash[i] = -1;
    }
    if (c->syms.function_count * 2 > c->syms.fn_hash_cap) {
        size_t ncap = c->syms.fn_hash_cap * 2;
        while (ncap < c->syms.function_count * 2) ncap *= 2;
        int32_t *nh = (int32_t *)calloc(ncap, sizeof(int32_t));
        if (!nh) { c->syms.fn_hash_upto = c->syms.function_count; return; }
        for (size_t i = 0; i < ncap; i++) nh[i] = -1;
        free(c->syms.fn_hash);
        c->syms.fn_hash = nh;
        c->syms.fn_hash_cap = ncap;
        c->syms.fn_hash_upto = 0;
    }
    uint64_t mask = c->syms.fn_hash_cap - 1;
    for (size_t i = c->syms.fn_hash_upto; i < c->syms.function_count; i++) {
        const char *nm = c->syms.functions[i].name;
        if (!nm || !nm[0]) continue;
        c->syms.fn_hash_next[i] = -1;
        size_t b = (size_t)(zero_cc_hash64(nm) & mask);
        size_t same_b = (size_t)-1;
        bool claimed = false;
        for (size_t probe = 0; probe <= c->syms.fn_hash_cap; probe++) {
            int32_t cur = c->syms.fn_hash[b];
            if (cur < 0) {
                /* First empty slot: claim it unless the name is already
                 * chained elsewhere in this probe sequence. */
                if (same_b == (size_t)-1) c->syms.fn_hash[b] = (int32_t)i;
                claimed = true;
                break;
            }
            if (same_b == (size_t)-1 &&
                strcmp(c->syms.functions[cur].name, nm) == 0) {
                same_b = b;
            }
            b = (b + 1) & mask;
        }
        (void)claimed;
        if (same_b != (size_t)-1) {
            /* Same name already hashed (prototype + definition): join its
             * slot chain (newest first); the entry owns no slot of its own. */
            c->syms.fn_hash_next[i] = c->syms.fn_hash[same_b];
            c->syms.fn_hash[same_b] = (int32_t)i;
        }
    }
    c->syms.fn_hash_upto = c->syms.function_count;
}

static inline ZeroCCFunction* zero_cc_find_function(ZeroCCCompiler *c, const char *name) {
    /* Prefer a DEFINITION over an earlier prototype/extern entry with the
     * same name (Sprint 41).  A function declared before its body (the
     * universal header pattern) registers two entries; the first-match
     * return bound call relocations and function pointers to the prototype
     * stub (text_offset 0, is_prototype), which the JIT then resolved via
     * dlsym() - a wrong target for internal functions. */
    if (!c || !name) return NULL;
    zero_cc_fn_hash_extend(c);
    if (c->syms.fn_hash && c->syms.fn_hash_cap > 0) {
        uint64_t mask = c->syms.fn_hash_cap - 1;
        size_t b = (size_t)(zero_cc_hash64(name) & mask);
        /* Probe the linear sequence: entries displaced by collisions live
         * past the home bucket; an empty slot ends the search. */
        for (size_t probe = 0; probe <= c->syms.fn_hash_cap; probe++) {
            int32_t idx = c->syms.fn_hash[b];
            if (idx < 0) return NULL;
            if (strcmp(c->syms.functions[idx].name, name) != 0) {
                b = (b + 1) & mask;
                continue;
            }
            /* Same-name chain (newest -> oldest); keep the oldest
             * prototype and oldest definition, matching the historical
             * first-match scan semantics. */
            ZeroCCFunction *proto = NULL, *def = NULL;
            size_t guard = 0;
            while (idx >= 0 && guard++ < ZERO_CC_MAX_FUNCTIONS) {
                if (!c->syms.functions[idx].lto_eliminated) {
                    if (c->syms.functions[idx].is_prototype) proto = &c->syms.functions[idx];
                    else def = &c->syms.functions[idx];
                }
                idx = (idx < ZERO_CC_MAX_FUNCTIONS) ? c->syms.fn_hash_next[idx] : -1;
            }
            return def ? def : proto;
        }
        return NULL;
    }
    ZeroCCFunction *proto = NULL;
    for (size_t i = 0; i < c->syms.function_count; i++) {
        if (!c->syms.functions[i].lto_eliminated && strcmp(c->syms.functions[i].name, name) == 0) {
            if (c->syms.functions[i].is_prototype) {
                if (!proto) proto = &c->syms.functions[i];
            } else {
                return &c->syms.functions[i];
            }
        }
    }
    return proto;
}

/* -fno-builtin-<name> lookup (c-torture execute/builtins): true when the
 * builtin recognition for `name` is disabled. */
static inline bool zero_cc_no_builtin(const ZeroCCCompiler *c, const char *name) {
    if (!c || !name) return false;
    if (c->opts.no_builtin_all) return true;
    for (int i = 0; i < c->opts.no_builtin_count; i++) {
        if (strcmp(c->opts.no_builtin_names[i], name) == 0) return true;
    }
    return false;
}

/* Resolve a CALL target name that may be either a source name or a
 * nested function's mangled emission symbol. Nested functions are block-
 * scoped and may share source names in different enclosing functions, so
 * they are emitted under a unique fn->nested_sym_name; call sites lower
 * the mangled name into the IR (see zero_cc_resolve_callee in
 * lowering/call.c) and the emitters must map it back to the function
 * to classify the call as internal (direct offset) rather than external
 * (dlsym/PLT). */
/* GNU `__asm("sym")` label on a function declarator: apply it to every
 * record with that name (prototype AND definition entries) so call
 * sites, address-of, and the definition emission all use the same
 * symbol. The first label wins; a conflicting label on a later
 * declaration is ignored (GCC diagnostics it; we stay lenient).
 * Synthetic trampoline stubs keep their mangled names. */
static inline void zero_cc_fn_set_asm_name(ZeroCCCompiler *c, const char *fn_name,
                                           const char *asm_name) {
    if (!c || !fn_name || !asm_name || !asm_name[0]) return;
    for (size_t i = 0; i < c->syms.function_count; i++) {
        ZeroCCFunction *fn = &c->syms.functions[i];
        if (fn->is_tramp_stub || strcmp(fn->name, fn_name) != 0) continue;
        if (fn->asm_name[0] && strcmp(fn->asm_name, asm_name) != 0) continue;
        snprintf(fn->asm_name, sizeof(fn->asm_name), "%s", asm_name);
    }
}

static inline ZeroCCFunction* zero_cc_find_function_by_symbol(ZeroCCCompiler *c, const char *name) {
    ZeroCCFunction *fn = zero_cc_find_function(c, name);
    if (fn || !name) return fn;
    if (strncmp(name, "__zf", 4) == 0) {
        for (size_t i = 0; i < c->syms.function_count; i++) {
            const ZeroCCFunction *f = &c->syms.functions[i];
            if (!f->lto_eliminated && f->is_nested && f->nested_sym_name[0] &&
                strcmp(f->nested_sym_name, name) == 0) {
                return (ZeroCCFunction *)f;
            }
        }
    }
    /* `__asm`-renamed internal functions: calls are emitted under the
     * renamed symbol and must map back to the record so the emitter
     * classifies them as internal (direct offset), not external dlsym.
     * A source name may collide with another function's asm label, so
     * prefer a record whose plain name matches over an asm-name match. */
    ZeroCCFunction *asm_match = NULL;
    for (size_t i = 0; i < c->syms.function_count; i++) {
        const ZeroCCFunction *f = &c->syms.functions[i];
        if (!f->lto_eliminated && f->asm_name[0] && strcmp(f->asm_name, name) == 0) {
            asm_match = (ZeroCCFunction *)f;
            break;
        }
    }
    return asm_match;
}

/* libc atexit interception for JIT code. The handler table has one definition
 * (jit/jit_atexit.c), so registration and the run at JIT exit always agree,
 * whichever translation unit includes this header. */
#define ZERO_CC_MAX_JIT_ATEXIT 64
int zero_cc_jit_atexit(void (*fn)(void));
void zero_cc_jit_atexit_run(void);

/* Dynamic Symbol Lookup for JIT Mode */
static inline void* zero_cc_resolve_symbol(const char *name) {
#ifdef __linux__
    if (strcmp(name, "stderr") == 0) return (void*)&stderr;
    if (strcmp(name, "stdout") == 0) return (void*)&stdout;
    if (strcmp(name, "stdin") == 0) return (void*)&stdin;
    if (strcmp(name, "atexit") == 0) return (void*)&zero_cc_jit_atexit;
    if (strcmp(name, "link_error") == 0) {
        extern void abort(void);
        return (void*)&abort;
    }
    if (strcmp(name, "__asan_init") == 0) {
        extern void __asan_init(void);
        return (void*)&__asan_init;
    }
    if (strcmp(name, "__asan_poison_stack_var") == 0) {
        extern void __asan_poison_stack_var(void const volatile*, size_t, size_t);
        return (void*)&__asan_poison_stack_var;
    }
    if (strcmp(name, "__asan_unpoison_stack_frame") == 0) {
        extern void __asan_unpoison_stack_frame(void const volatile*, size_t);
        return (void*)&__asan_unpoison_stack_frame;
    }
    if (strcmp(name, "__asan_report_error") == 0) {
        extern void __asan_report_error(void*, size_t, int, int);
        return (void*)&__asan_report_error;
    }
    if (strcmp(name, "__asan_check_memory_access") == 0) {
        extern void __asan_check_memory_access(void const volatile*, size_t, int);
        return (void*)&__asan_check_memory_access;
    }
    void *sym = dlsym(RTLD_DEFAULT, name);
    if (!sym) {
        static void *libm_handle = NULL;
        static int libm_tried = 0;
        if (!libm_tried) {
            libm_tried = 1;
            libm_handle = dlopen("libm.so.6", RTLD_LAZY | RTLD_GLOBAL);
        }
        if (libm_handle) {
            sym = dlsym(libm_handle, name);
        }
    }
    if (!sym) {
        /* libgcc runtime helpers (e.g. __divdc3 complex division, which
         * GCC itself calls at -O0): not in the default global scope, so
         * dlopen libgcc_s explicitly. */
        static void *libgcc_handle = NULL;
        static int libgcc_tried = 0;
        if (!libgcc_tried) {
            libgcc_tried = 1;
            libgcc_handle = dlopen("libgcc_s.so.1", RTLD_LAZY | RTLD_GLOBAL);
        }
        if (libgcc_handle) {
            sym = dlsym(libgcc_handle, name);
        }
    }
    return sym;
#else
    (void)name;
    return NULL;
#endif
}

/* C11 6.7.3p9: Qualifiers on an array type qualify the element type rather
 * than the array itself. Propagate any qualifiers from TYPE_ARRAY nodes down
 * to the element type recursively, while preserving pointer-level qualifiers. */
static inline ZeroCCType zero_cc_type_normalize_array_qualifiers(ZeroCCType ty) {
    if (ty.tag == TYPE_ARRAY && ty.base) {
        ZeroCCType elem = *ty.base;
        if (ty.is_const) elem.is_const = true;
        if (ty.is_volatile) elem.is_volatile = true;
        if (ty.is_restrict) elem.is_restrict = true;
        if (ty.is_atomic) elem.is_atomic = true;
        elem = zero_cc_type_normalize_array_qualifiers(elem);
        ty.base = zero_cc_type_alloc_base(&elem);
        ty.is_const = false;
        ty.is_volatile = false;
        ty.is_restrict = false;
        ty.is_atomic = false;
    } else if (ty.tag == TYPE_PTR && ty.base) {
        ZeroCCType pointee = zero_cc_type_normalize_array_qualifiers(*ty.base);
        ty.base = zero_cc_type_alloc_base(&pointee);
    }
    return ty;
}

static inline int zc_is_anon_struct_name(const char *s) {
    return !s || !s[0] || strncmp(s, "__anon_", 7) == 0;
}

/* Inner compatibility check (C11 6.2.7): requires identical qualifiers at the
 * current level and recurses into pointee / element / function signature. */
static inline int zero_cc_types_compatible_inner(ZeroCCType a, ZeroCCType b) {
    if (a.is_const != b.is_const || a.is_volatile != b.is_volatile ||
        a.is_restrict != b.is_restrict || a.is_atomic != b.is_atomic) {
        return 0;
    }
    if (a.is_complex != b.is_complex || a.is_long_double != b.is_long_double ||
        a.is_float128 != b.is_float128 || a.is_half != b.is_half || a.is_bf16 != b.is_bf16 || a.is_decimal != b.is_decimal || a.is_func_ptr != b.is_func_ptr) {
        return 0;
    }
    if (a.is_plain_char != b.is_plain_char) return 0;
    /* A signed enum is compatible with int. */
    if (a.tag == TYPE_ENUM && b.tag == TYPE_INT32 && !b.is_fixed_enum) a.tag = TYPE_INT32;
    if (b.tag == TYPE_ENUM && a.tag == TYPE_INT32 && !a.is_fixed_enum) b.tag = TYPE_INT32;
    if (a.tag != b.tag) return 0;
    if (a.long_rank != b.long_rank && (a.tag == TYPE_INT32 || a.tag == TYPE_UINT32 || a.tag == TYPE_INT64 || a.tag == TYPE_UINT64)) return 0;
    /* Two enums stay distinct types though each matches its integer type. */
    if (a.is_fixed_enum && b.is_fixed_enum && strcmp(a.struct_name, b.struct_name)) return 0;
    switch (a.tag) {
        case TYPE_VOID:
        case TYPE_BOOL:
        case TYPE_INT8:
        case TYPE_UINT8:
        case TYPE_INT16:
        case TYPE_UINT16:
        case TYPE_INT32:
        case TYPE_UINT32:
        case TYPE_INT64:
        case TYPE_UINT64:
        case TYPE_INT128:
        case TYPE_UINT128:
        case TYPE_FLOAT:
        case TYPE_DOUBLE:
        case TYPE_NULLPTR:
            return 1;
        case TYPE_ENUM:
            if (a.struct_name[0] && b.struct_name[0]) {
                return strcmp(a.struct_name, b.struct_name) == 0;
            }
            return 0;
        case TYPE_PTR:
            if (!a.base || !b.base) return 0;
            if (a.is_func_ptr) {
                if (!zero_cc_types_compatible_inner(*a.base, *b.base)) return 0;
                if (a.base->fn_has_prototype && b.base->fn_has_prototype) {
                    if (a.base->fn_param_count != b.base->fn_param_count ||
                        a.base->fn_is_variadic != b.base->fn_is_variadic) {
                        return 0;
                    }
                    for (size_t i = 0; i < a.base->fn_param_count; i++) {
                        if (!a.base->fn_params || !b.base->fn_params) return 0;
                        ZeroCCType pa = zero_cc_type_strip_qualifiers(
                            zero_cc_type_normalize_array_qualifiers(a.base->fn_params[i]));
                        ZeroCCType pb = zero_cc_type_strip_qualifiers(
                            zero_cc_type_normalize_array_qualifiers(b.base->fn_params[i]));
                        if (!zero_cc_types_compatible_inner(pa, pb)) return 0;
                    }
                }
                return 1;
            }
            return zero_cc_types_compatible_inner(*a.base, *b.base);
        case TYPE_ARRAY:
            if (!a.base || !b.base) return 0;
            if (a.array_len > 0 && b.array_len > 0 && a.array_len != b.array_len) {
                return 0;
            }
            return zero_cc_types_compatible_inner(*a.base, *b.base);
        case TYPE_USER_0:  /* vector: same width + compatible elements */
            if (!a.base || !b.base) return 0;
            return a.size == b.size && zero_cc_types_compatible_inner(*a.base, *b.base);
        case TYPE_STRUCT:
        case TYPE_UNION:
            if (a.struct_name[0] && b.struct_name[0] &&
                strcmp(a.struct_name, b.struct_name) == 0) {
                return 1;
            }
            if (zc_is_anon_struct_name(a.struct_name) &&
                zc_is_anon_struct_name(b.struct_name)) {
                if (a.size != b.size || a.align != b.align ||
                    a.member_count != b.member_count) {
                    return 0;
                }
                if (a.member_count > 0 && (!a.members || !b.members)) return 0;
                for (size_t i = 0; i < a.member_count; i++) {
                    if (a.members[i].offset != b.members[i].offset ||
                        a.members[i].tag != b.members[i].tag ||
                        a.members[i].size != b.members[i].size) {
                        return 0;
                    }
                }
                return 1;
            }
            return 0;
        default:
            return 0;
    }
}

/* Type compatibility for _Generic selection (C11 6.5.1.1, 6.2.7).
 * The controlling expression type (first arg) has already undergone lvalue
 * conversion which strips ONLY top-level qualifiers. Nested qualifiers
 * (pointee qualifiers, array element qualifiers, inner pointer qualifiers)
 * remain intact and must match identically at every nested level. */
static inline int zero_cc_types_compatible(ZeroCCType a, ZeroCCType b) {
    a = zero_cc_type_normalize_array_qualifiers(a);
    b = zero_cc_type_normalize_array_qualifiers(b);
    a = zero_cc_type_strip_qualifiers(a);
    return zero_cc_types_compatible_inner(a, b);
}

/* GCC __builtin_types_compatible_p: top-level qualifiers stripped from BOTH types. */
static inline int zero_cc_types_compatible_builtin(ZeroCCType a, ZeroCCType b) {
    a = zero_cc_type_normalize_array_qualifiers(a);
    b = zero_cc_type_normalize_array_qualifiers(b);
    a = zero_cc_type_strip_qualifiers(a);
    b = zero_cc_type_strip_qualifiers(b);
    return zero_cc_types_compatible_inner(a, b);
}



#endif /* ZERO_CC_TYPES_SYMBOL_MGMT_H */
