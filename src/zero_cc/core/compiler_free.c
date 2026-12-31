/* ==========================================================================
 * zero_cc_compiler_free — full teardown of a ZeroCCCompiler instance.
 *
 * The compile API is one-directional (calloc -> preprocess -> tokenize ->
 * compile) with no matching destroy; this closes that gap so embedders and
 * the multi-compile test harnesses can release every per-instance
 * allocation (LeakSanitizer-clean under `make asan-semantic`).
 *
 * Lifetime contract:
 *  - Call AFTER you no longer need the compiled code (JIT execution and
 *    AOT section reads both use the object's buffers).
 *  - `asm_out` is caller-owned and is NOT closed here.
 *  - `isa_backend`/`tls_backend` are const pointers to static backends.
 *  - Pointers into the global type pool (every `ZeroCCType.base`,
 *    member base records, function parameter/return types) stay valid
 *    after zero_cc_compile_c99 returns - DWARF emission reads them -
 *    and are released here (Sprint 537), by the next compilation's
 *    start-of-compile free, or by LTO cleanup in LTO mode.
 * ========================================================================== */
#include "zero_cc/lexer/lexer.h"   /* first: establishes the scan.h statics before next.h's calls */
#include "zero_cc/types/symbols.h" /* pulls parser.h (ZeroCCASTArena + arena prototypes) via expr.h */
#include "zero_cc/lexer/tokenize.h"
#include "zero_cc/opt/opt_pgo.h"

/* NOTE: struct/union member arrays are recorded per-compilation by
 * zero_cc_free_all_struct_arrays (compile_unit.h teardown) while the
 * type pool is still alive, and released below.
 *
 * fn_params arrays (function-pointer prototypes carried inside the
 * function table's by-value-copied ZeroCCTypes) are pool-resident:
 * zero_cc_type_pool_alloc_fn_params allocates them behind a pool node,
 * so the zero_cc_type_pool_free() below releases them with the rest
 * of the pool.  Nothing here touches them directly. */

void zero_cc_compiler_free(ZeroCCCompiler *c) {
    if (!c) return;

    /* Tokens + per-token allocated strings */
    zero_cc_compiler_free_tokens(c);

    /* Local symbol table + hash tables (malloc'd by zero_cc_add_local) */
    free(c->loc.syms);
    free(c->loc.hash_buckets);
    free(c->loc.hash_next);
    c->loc.syms = NULL;
    c->loc.hash_buckets = NULL;
    c->loc.hash_next = NULL;
    c->loc.count = 0;
    c->loc.capacity = 0;
    c->loc.hash_bucket_count = 0;

    /* (struct member arrays are freed per-compile — see note above) */

    /* IR arenas (one-time init, per-instance) */
    ir_arena_free(&c->ir.arena);

    /* GNU __asm__ payloads (Sprint 135) */
    for (size_t i = 0; i < c->asm_st.stmt_count; i++) {
        free((void *)c->asm_st.stmts[i].template_str);
    }
    free(c->asm_st.stmts);
    c->asm_st.stmts = NULL;
    c->asm_st.stmt_count = 0;
    c->asm_st.stmt_cap = 0;

    /* File-scope inline asm (Sprint 138, Phase 4) */
    if (c->asm_st.file_scope) {
        for (size_t i = 0; i < c->asm_st.file_scope_count; i++) {
            free(c->asm_st.file_scope[i]);
        }
        free(c->asm_st.file_scope);
        c->asm_st.file_scope = NULL;
        c->asm_st.file_scope_count = 0;
        c->asm_st.file_scope_cap = 0;
    }

    free(c->asm_st.operand_temps);
    free(c->asm_st.fixed_regs);
    c->asm_st.operand_temps = NULL;
    c->asm_st.fixed_regs = NULL;
    c->asm_st.operand_count = 0;
    c->asm_st.operand_cap = 0;

    /* Per-temp TypeRef table (Sprint 118; growable since Sprint 1527 -
     * capacity header precedes the tag bytes, so release via its owner) */
    zc_temp_tags_free(c);

    /* PGO Profile */
    if (c->opts.pgo_profile) {
        zc_pgo_free_profile(c->opts.pgo_profile);
        c->opts.pgo_profile = NULL;
    }

    /* Translation-unit AST arena (inlinable function bodies / LTO deferred bodies) */
    if (c->tu_ast_arena) {
        zero_cc_ast_arena_free((ZeroCCASTArena *)c->tu_ast_arena);
        free(c->tu_ast_arena);
        c->tu_ast_arena = NULL;
    }

    /* Interned binary128, decimal BID and x87 literal payloads. */
    free(c->quad_consts);

    /* Preserved LTO Phase 1 semantic perm arena and captured function locals */
    if (c->lto_kept_perm_arena) {
        arena_destroy((Arena *)c->lto_kept_perm_arena);
        c->lto_kept_perm_arena = NULL;
    }
    for (size_t fi = 0; fi < c->syms.function_count; fi++) {
        free(c->syms.functions[fi].lto_locals);
        c->syms.functions[fi].lto_locals = NULL;
        c->syms.functions[fi].lto_local_count = 0;
        if (c->syms.functions[fi].param_dim_arena) {
            zero_cc_ast_arena_free((ZeroCCASTArena *)c->syms.functions[fi].param_dim_arena);
            free(c->syms.functions[fi].param_dim_arena);
            c->syms.functions[fi].param_dim_arena = NULL;
        }
    }

    /* Interned string pool (chunked) */
    zero_cc_free_string_pool(c);

    /* Function parameter slices arena */
    if (c->syms.fn_arena) {
        arena_destroy(c->syms.fn_arena);
        c->syms.fn_arena = NULL;
    }

    /* Register allocator + CFG cache (last-built snapshot) */
    regalloc_destroy(&c->regalloc);
    zero_cc_cfg_cache_free(&c->ir.cfg);

    /* Machine-code sections */
    zero_cc_buf_free(&c->out.text_section);
    zero_cc_buf_free(&c->out.rodata_section);
    zero_cc_buf_free(&c->out.data_section);
    zero_cc_buf_free(&c->out.tls_data_section);

    /* Function-name hash table (append-only, persists across compiles on
     * the same instance, so it is freed here rather than per-compile) */
    if (c->syms.fn_hash) {
        free(c->syms.fn_hash);
        c->syms.fn_hash = NULL;
        c->syms.fn_hash_cap = 0;
    }
    if (c->syms.fn_hash_next) {
        free(c->syms.fn_hash_next);
        c->syms.fn_hash_next = NULL;
    }
    c->syms.fn_hash_upto = 0;

    /* Struct/union member arrays: recorded per-compile by
     * zero_cc_free_all_struct_arrays (see ZeroCCCompiler.members_arrays),
     * released here as the single point of ownership. */
    if (c->syms.members_arrays) {
        for (size_t i = 0; i < c->syms.members_arrays_count; i++) {
            free(c->syms.members_arrays[i]);
        }
        free(c->syms.members_arrays);
        c->syms.members_arrays = NULL;
        c->syms.members_arrays_count = 0;
        c->syms.members_arrays_cap = 0;
    }

    /* Global variable registry and name hash */
    if (c->syms.global_vars) {
        free(c->syms.global_vars);
        c->syms.global_vars = NULL;
        c->syms.global_var_count = 0;
        c->syms.global_var_capacity = 0;
    }
    if (c->syms.g_name_hash) {
        free(c->syms.g_name_hash);
        c->syms.g_name_hash = NULL;
    }
    if (c->syms.g_name_hash_sig) {
        free(c->syms.g_name_hash_sig);
        c->syms.g_name_hash_sig = NULL;
    }
    c->syms.g_name_hash_cap = 0;

    /* Enum constants hash table */
    if (c->syms.enum_constants) {
        free(c->syms.enum_constants);
        c->syms.enum_constants = NULL;
        c->syms.enum_const_capacity = 0;
        c->syms.enum_const_count = 0;
    }

    /* C23 constexpr: local variable environment (strdup'd names + array buffers). */
    for (size_t i = 0; i < c->ctfe_local_count; i++) {
        free((void *)c->ctfe_local_names[i]);
        if (c->ctfe_local_bufs) free(c->ctfe_local_bufs[i]);
    }
    free(c->ctfe_local_names);
    free(c->ctfe_local_values_i);
    free(c->ctfe_local_values_r);
    free(c->ctfe_local_kinds);
    free(c->ctfe_local_elem_sizes);
    free(c->ctfe_local_elem_tags);
    free(c->ctfe_local_bufs);
    free(c->ctfe_scope_stack);
    c->ctfe_local_names = NULL;
    c->ctfe_local_values_i = NULL;
    c->ctfe_local_values_r = NULL;
    c->ctfe_local_kinds = NULL;
    c->ctfe_local_elem_sizes = NULL;
    c->ctfe_local_elem_tags = NULL;
    c->ctfe_local_bufs = NULL;
    c->ctfe_scope_stack = NULL;
    c->ctfe_local_count = 0;
    c->ctfe_local_cap = 0;
    c->ctfe_local_base = 0;
    c->ctfe_scope_count = 0;
    c->ctfe_scope_cap = 0;
    /* ctfe_param_values_i/r/kind are inline arrays — nothing to free. */

    /* diag_buf.entries pointed at the per-compile tmp arena, destroyed
     * inside zero_cc_compile_c99 — clear, never free. */
    c->diag.buf.entries = NULL;
    c->diag.buf.count = 0;
    c->diag.buf.capacity = 0;
    c->sem_ctx = NULL; /* stack-lifetime, destroyed per compile */
    for (int i = 0; i < c->diag.pragma.disabled_warning_count && i < 64; i++) {
        free(c->diag.pragma.disabled_warnings[i]); /* ownership was
            * transferred from the global at tokenize time */
        c->diag.pragma.disabled_warnings[i] = NULL;
    }
    c->diag.pragma.disabled_warning_count = 0;

    /* DWARF line entries */
    if (c->dwarf.lines) {
        free(c->dwarf.lines);
        c->dwarf.lines = NULL;
        c->dwarf.line_count = 0;
        c->dwarf.line_capacity = 0;
    }

    /* Global type pool (Sprint 537): member base records and every
     * ZeroCCType.base point into it, and DWARF emission reads them
     * after compilation, so the pool outlives zero_cc_compile_c99 and
     * is released here. In LTO mode the pool is shared across TUs and
     * zero_cc_lto_cleanup releases it after freeing every TU. */
    if (!c->lto_mode) {
        zero_cc_type_pool_free();
    }

    free(c);
}
