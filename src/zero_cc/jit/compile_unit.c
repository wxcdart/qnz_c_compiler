#include "zero_cc/jit/compile_unit.h"

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

#include "zero_cc/core/core.h"
#include "zero_cc/types/types.h"
#include "zero_cc/semantic/decl.h"
#include "zero_cc/semantic/type.h"
#include "zero_cc/semantic/scope.h"
#include "zero_cc/semantic/diagnostics.h"
#include "zero_cc/semantic/visitor.h"
#include "zero_cc/types/global_vars.h"
#include "zero_cc/ir/ir_arena.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/ir/ir_emitter.h"
#include "zero_cc/jit/compile.h"
#include "zero_cc/parser/init_common.h"
#include "zero_cc/parser/static_assert.h"
#include "zero_cc/parser/definitions.h"
#include "zero_cc/parser/zero_cc_declarator_stack.h"
#include "zero_cc/jit/const_ptr_eval.h"

/* File-scope top-level decl helpers -> compile.c */

/* Interprocedural Dead Function & Global Data Stripping (IPO) */
typedef struct {
    ZeroCCCompiler *c;
    uint8_t *live_fn;
    size_t live_fn_cap;
    uint8_t *live_gv;
    size_t live_gv_cap;
    size_t *q;
    size_t q_head;
    size_t q_tail;
    size_t q_cap;
} ZeroCCIPOCtx;

static void zero_cc_ipo_push_fn(ZeroCCIPOCtx *ctx, size_t fi);
static void zero_cc_ipo_mark_sym(ZeroCCIPOCtx *ctx, const char *name);
static void zero_cc_ipo_mark_gv_data(ZeroCCIPOCtx *ctx, ZeroCCGlobalVar *gv);

static void zero_cc_ipo_ensure_fn_cap(ZeroCCIPOCtx *ctx, size_t needed) {
    if (needed <= ctx->live_fn_cap) return;
    size_t ncap = ctx->live_fn_cap ? ctx->live_fn_cap * 2 : 128;
    while (ncap < needed) ncap *= 2;
    uint8_t *ng = (uint8_t *)realloc(ctx->live_fn, ncap);
    if (!ng) return;
    memset(ng + ctx->live_fn_cap, 0, ncap - ctx->live_fn_cap);
    ctx->live_fn = ng;
    ctx->live_fn_cap = ncap;
}

static void zero_cc_ipo_ensure_gv_cap(ZeroCCIPOCtx *ctx, size_t needed) {
    if (needed <= ctx->live_gv_cap) return;
    size_t ncap = ctx->live_gv_cap ? ctx->live_gv_cap * 2 : 128;
    while (ncap < needed) ncap *= 2;
    uint8_t *ng = (uint8_t *)realloc(ctx->live_gv, ncap);
    if (!ng) return;
    memset(ng + ctx->live_gv_cap, 0, ncap - ctx->live_gv_cap);
    ctx->live_gv = ng;
    ctx->live_gv_cap = ncap;
}

static void zero_cc_ipo_push_fn(ZeroCCIPOCtx *ctx, size_t fi) {
    if (fi >= ctx->c->syms.function_count) return;
    zero_cc_ipo_ensure_fn_cap(ctx, fi + 1);
    if (ctx->live_fn[fi]) return;
    ctx->live_fn[fi] = 1;
    if (ctx->q_tail >= ctx->q_cap) {
        size_t ncap = ctx->q_cap ? ctx->q_cap * 2 : 64;
        ctx->q = (size_t *)realloc(ctx->q, ncap * sizeof(size_t));
        ctx->q_cap = ncap;
    }
    ctx->q[ctx->q_tail++] = fi;
}

static void zero_cc_ipo_mark_gv_data(ZeroCCIPOCtx *ctx, ZeroCCGlobalVar *gv) {
    ZeroCCCompiler *c = ctx->c;
    if (!gv) return;
    if (gv->alias_target[0]) {
        zero_cc_ipo_mark_sym(ctx, gv->alias_target);
    }
    size_t gsz = gv->size ? gv->size : gv->type.size;
    if (!gv->is_bss && gsz > 0) {
        for (size_t di = 0; di < c->out.data_reloc_count; di++) {
            const ZeroCCDataReloc *dr = &c->out.data_relocs[di];
            if (dr->data_patch_offset >= gv->data_offset &&
                dr->data_patch_offset < gv->data_offset + gsz) {
                if (dr->target_kind == 1 && dr->target_global_idx >= 0) {
                    size_t gi = (size_t)dr->target_global_idx;
                    if (gi < c->syms.global_var_count) {
                        zero_cc_ipo_ensure_gv_cap(ctx, gi + 1);
                        if (!ctx->live_gv[gi]) {
                            ctx->live_gv[gi] = 1;
                            zero_cc_ipo_mark_gv_data(ctx, &c->syms.global_vars[gi]);
                        }
                    }
                } else if ((dr->target_kind == 2 || dr->target_kind == 3) && dr->target_extern_name[0]) {
                    zero_cc_ipo_mark_sym(ctx, dr->target_extern_name);
                } else if (dr->target_kind == 5 && dr->target_global_idx >= 0) {
                    zero_cc_ipo_push_fn(ctx, (size_t)dr->target_global_idx);
                }
            }
        }
    }
}

static void zero_cc_ipo_mark_sym(ZeroCCIPOCtx *ctx, const char *name) {
    if (!ctx || !name || !name[0]) return;
    ZeroCCCompiler *c = ctx->c;
    ZeroCCFunction *fn = zero_cc_find_function(c, name);
    if (!fn) fn = zero_cc_find_function_by_symbol(c, name);
    if (fn && !fn->is_prototype && !fn->is_external && !fn->is_object && !fn->lto_eliminated) {
        zero_cc_ipo_push_fn(ctx, (size_t)(fn - c->syms.functions));
    }
    ZeroCCGlobalVar *gv = find_global_var(c, name);
    if (gv && !gv->lto_eliminated) {
        size_t gi = (size_t)(gv - c->syms.global_vars);
        if (gi < c->syms.global_var_count) {
            zero_cc_ipo_ensure_gv_cap(ctx, gi + 1);
            if (!ctx->live_gv[gi]) {
                ctx->live_gv[gi] = 1;
                zero_cc_ipo_mark_gv_data(ctx, gv);
            }
        }
    }
}

static void zero_cc_ipo_strip_dead_code(ZeroCCCompiler *c) {
    if (!c || c->lto_mode || c->opts.opt_level < OPT_LEVEL_O2) return;

    ZeroCCIPOCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.c = c;
    ctx.live_fn_cap = c->syms.function_count + 64;
    ctx.live_gv_cap = c->syms.global_var_count + 64;
    ctx.live_fn = (uint8_t *)calloc(ctx.live_fn_cap, 1);
    ctx.live_gv = (uint8_t *)calloc(ctx.live_gv_cap, 1);
    if (!ctx.live_fn || !ctx.live_gv) {
        if (ctx.live_fn) free(ctx.live_fn);
        if (ctx.live_gv) free(ctx.live_gv);
        return;
    }

    bool has_opaque = (c->asm_st.file_scope_count > 0);

    /* 1. Seed root functions */
    for (size_t fi = 0; fi < c->syms.function_count; fi++) {
        ZeroCCFunction *fn = &c->syms.functions[fi];
        if (fn->is_prototype || fn->is_external || fn->is_object || fn->lto_eliminated) continue;
        if (!fn->is_static || fn->is_addr_taken || fn->section[0] != '\0' ||
            (!fn->lto_defer && !fn->is_clone) || has_opaque) {
            zero_cc_ipo_push_fn(&ctx, fi);
        }
    }

    /* 2. Seed root global variables */
    for (size_t gi = 0; gi < c->syms.global_var_count; gi++) {
        ZeroCCGlobalVar *gv = &c->syms.global_vars[gi];
        if (gv->lto_eliminated) continue;
        if (!gv->is_static || gv->section[0] != '\0' || gv->is_tls || has_opaque) {
            zero_cc_ipo_ensure_gv_cap(&ctx, gi + 1);
            if (!ctx.live_gv[gi]) {
                ctx.live_gv[gi] = 1;
                zero_cc_ipo_mark_gv_data(&ctx, gv);
            }
        }
    }

    /* 3. Mark symbols from pre-existing relocs (from eagerly lowered functions) */
    for (size_t ri = 0; ri < c->out.reloc_count; ri++) {
        zero_cc_ipo_mark_sym(&ctx, c->out.relocs[ri].target_symbol);
    }
    if (c->ir.arena.buffer) {
        for (size_t ii = 0; ii < c->ir.arena.count; ii++) {
            const Instr *in = &c->ir.arena.buffer[ii];
            if ((in->op == OP_CALL || in->op == OP_MOV_GLOBAL || in->op == OP_TLS_LEA) &&
                in->imm64 != 0) {
                const char *sym = (const char *)(intptr_t)in->imm64;
                if ((intptr_t)sym > 0x1000) {
                    zero_cc_ipo_mark_sym(&ctx, sym);
                }
            }
        }
    }

    /* 4. Demand-driven lowering worklist */
    while (ctx.q_head < ctx.q_tail) {
        size_t fi = ctx.q[ctx.q_head++];
        ZeroCCFunction *fn = &c->syms.functions[fi];
        if ((fn->lto_defer || fn->is_clone) && !fn->lto_lowered && !fn->lto_eliminated) {
            size_t reloc_before = c->out.reloc_count;
            size_t ir_before = c->ir.arena.count;
            zero_cc_lower_deferred_fn(c, fn);
            if (c->diag.had_error) break;

            for (size_t ri = reloc_before; ri < c->out.reloc_count; ri++) {
                zero_cc_ipo_mark_sym(&ctx, c->out.relocs[ri].target_symbol);
            }
            if (c->ir.arena.buffer) {
                for (size_t ii = ir_before; ii < c->ir.arena.count; ii++) {
                    const Instr *in = &c->ir.arena.buffer[ii];
                    if ((in->op == OP_CALL || in->op == OP_MOV_GLOBAL || in->op == OP_TLS_LEA) &&
                        in->imm64 != 0) {
                        const char *sym = (const char *)(intptr_t)in->imm64;
                        if ((intptr_t)sym > 0x1000) {
                            zero_cc_ipo_mark_sym(&ctx, sym);
                        }
                    }
                }
            }
        }
    }

    /* 5. Mark unreached functions and globals as eliminated */
    for (size_t fi = 0; fi < c->syms.function_count; fi++) {
        ZeroCCFunction *fn = &c->syms.functions[fi];
        bool is_live = (fi < ctx.live_fn_cap) ? ctx.live_fn[fi] : 0;
        if (!fn->is_prototype && !fn->is_external && !fn->is_object &&
            !is_live && (fn->lto_defer || fn->is_clone) && !fn->lto_lowered) {
            fn->lto_eliminated = true;
        }
    }

    for (size_t gi = 0; gi < c->syms.global_var_count; gi++) {
        ZeroCCGlobalVar *gv = &c->syms.global_vars[gi];
        bool is_live = (gi < ctx.live_gv_cap) ? ctx.live_gv[gi] : 0;
        if (!is_live && !gv->lto_eliminated && gv->is_static) {
            gv->lto_eliminated = true;
        }
    }

    free(ctx.live_fn);
    free(ctx.live_gv);
    if (ctx.q) free(ctx.q);
}

static inline size_t zero_cc_find_decl_header_end(const ZeroCCCompiler *c, size_t dstart) {
    int paren = 0, brace = 0;
    bool is_aggregate = (c->lex.tokens[dstart].type == TK_STRUCT ||
                         c->lex.tokens[dstart].type == TK_UNION ||
                         c->lex.tokens[dstart].type == TK_ENUM);
    for (size_t p = dstart; p < c->lex.token_count; p++) {
        ZeroCCTokType tt = c->lex.tokens[p].type;
        if (tt == TK_LPAREN) paren++;
        else if (tt == TK_RPAREN) { if (paren > 0) paren--; }
        else if (tt == TK_LBRACE) {
            if (!is_aggregate && paren == 0 && brace == 0) return p;
            brace++;
        }
        else if (tt == TK_RBRACE) {
            if (brace > 0) brace--;
            if (brace == 0 && paren == 0) return p + 1;
        }
        else if (tt == TK_SEMI && paren == 0 && brace == 0) return p + 1;
    }
    return c->lex.token_count;
}

/* Master Translation Unit Compiler */
void zero_cc_compile_c99(ZeroCCCompiler *c) {
    if (!c->lto_mode) {
        zero_cc_type_pool_free();
    }
    /* Fresh memo for this compilation: the perm arena below is new, so any
     * struct/union TypeInfo* cached from a previous TU (same process,
     * multi-file AOT) would dangle.  See jit/type_info.h. */
    zero_cc_t2ti_memo_reset();
    zero_cc_buf_init(&c->out.text_section, 4096);
    zero_cc_buf_init(&c->out.rodata_section, 1024);
    zero_cc_buf_init(&c->out.data_section, 1024);
    zero_cc_buf_init(&c->out.tls_data_section, 256);
    c->out.bss_size = 0;
    c->out.tls_bss_size = 0;
    c->tls_var_count = 0;
    c->syms.function_count = 0;
    reset_global_vars(c); /* Reset global variable state */
    enum_const_table_reset(c); /* Reset enum constants hash table */
    // Create permanent and temporary arenas for semantic analysis
    Arena *perm = arena_create(1024 * 1024);
    Arena *tmp = arena_create(1024 * 1024);
    if (!perm || !tmp) {
        fprintf(stderr, "zero_cc: arena allocation failed\n");
        zero_cc_type_pool_free();
        return;
    }
    c->out.reloc_count = 0;
    c->user_label_offset_count = 0;

    /* Initialize ISA backend if not already set */
    if (!c->tgt.isa_backend) {
        c->tgt.isa = zero_cc_get_native_backend()->isa;
        c->tgt.isa_backend = zero_cc_get_native_backend();
    }
    int ptr_sz = zc_target_ptr_size(c);
    type_set_target_metrics(ptr_sz, ptr_sz);

    (void)zero_cc_init_standard_types(c);
    c->thread_local_count = 0;
    /* Initialise default TLS backend */
    zero_cc_set_tls_backend(c, NULL);
    /* Initialize register allocator */
    regalloc_init(&c->regalloc);
    c->ir.next_temp_id = 0;

    /* Initialize IR arenas if not already initialized */
    if (!c->ir.arena.buffer) {
        if (!ir_arena_init(&c->ir.arena, 4096)) {
            fprintf(stderr, "Error: Failed to initialize IR arena\n");
            zero_cc_type_pool_free();
            return;
        }
    }
    /* Initialize translation-unit AST arena for inlinable functions */
    if (!c->tu_ast_arena) {
        ZeroCCASTArena *tu_arena = (ZeroCCASTArena *)malloc(sizeof(ZeroCCASTArena));
        if (tu_arena) {
            zero_cc_ast_arena_init(tu_arena, 1024);
            c->tu_ast_arena = tu_arena;
        }
    }

    /* Create shared semantic context for all functions */
    DiagBuf shared_diags;
    diag_init(&shared_diags, tmp);
    if (c->lex.tokens && c->lex.token_count > 0 && c->lex.tokens[0].filename) {
        diag_set_file(&shared_diags, c->lex.tokens[0].filename);
    }
    /* Initialize compiler's diagnostic buffer */
    diag_init(&c->diag.buf, tmp);
    if (c->lex.tokens && c->lex.token_count > 0 && c->lex.tokens[0].filename) {
        diag_set_file(&c->diag.buf, c->lex.tokens[0].filename);
    }
    SemContext shared_ctx;
    if (!sem_context_init(&shared_ctx, perm, tmp, &shared_diags, NULL, c)) {
        zero_cc_type_pool_free();
        return;
    }
    c->sem_ctx = &shared_ctx;  /* Save for lowering */
    // Save the global scope pointer (root of scope chain)
    // Register standard library functions if any

    size_t file_scope_prev_pos = (size_t)-1; /* sentinel: first iteration always has "progress" */
    /* Multi-error recovery (dev-plan §11): do not stop at the first error.
     * Continue parsing/compiling subsequent top-level declarations until the
     * error budget is spent, so a broken file reports all its faults in one
     * pass.  had_error stays set, so rc/error_msg behavior is unchanged. */
    while (c->lex.tokens[c->lex.token_pos].type != TK_EOF &&
           c->diag.buf.error_count < c->diag.buf.error_budget &&
           shared_diags.error_count < shared_diags.error_budget) {
        /* Hang guard: if the previous iteration consumed no tokens (a
         * handler that gave up without erroring, e.g. on truncated or
         * unsupported input), report and advance instead of looping
         * forever. */
        if (c->lex.token_pos == file_scope_prev_pos) {
            diag_report_error_at_token(c, "unexpected token at file scope");
            c->lex.token_pos++;
        }
        file_scope_prev_pos = c->lex.token_pos;
        /* C23 6.7.1 / C11 6.7: leading attribute tokens `[[ ... ]]` may
         * precede any file-scope declaration (e.g. `[[nodiscard]] int f(void);`).
         * Known and unknown attributes alike are accepted and ignored. */
        skip_c23_attributes(c);
        /* GNU __attribute__((section("name"))): the preprocessor rewrites it to
         * `__zc_section__("name")`.  Consume the marker here (before dispatch) so
         * the declaration parses normally, and record the section name so
         * add_global_var places the object (or the function registration,
         * Sprint 108, places the function) in the named section for AOT -c
         * output.  Both object and function section routing are supported. */
        c->pend.section[0] = '\0';
        c->pend.weak = 0;
        c->pend.constexpr_fn = 0;
        c->pend.interrupt = 0;
        c->pend.interrupt_mode[0] = '\0';
        c->pend.ms_abi = 0;
        c->pend.dllimport = 0;
        c->pend.dllexport = 0;
        {
            size_t dstart = c->lex.token_pos;
            size_t dend = zero_cc_find_decl_header_end(c, dstart);
            size_t p = dstart;
            int scan_brace = 0;
            while (p + 3 < dend) {
                if (c->lex.tokens[p].type == TK_LBRACE) scan_brace++;
                else if (c->lex.tokens[p].type == TK_RBRACE) { if (scan_brace > 0) scan_brace--; }
                if (scan_brace > 0) { p++; continue; }
                if (c->lex.tokens[p].type == TK_IDENT) {
                    const char *id = c->lex.tokens[p].allocated_str ? c->lex.tokens[p].allocated_str : c->lex.tokens[p].str_val;
                    if (id && strcmp(id, "__zc_section__") == 0 &&
                        c->lex.tokens[p + 1].type == TK_LPAREN &&
                        c->lex.tokens[p + 2].type == TK_STRING &&
                        c->lex.tokens[p + 3].type == TK_RPAREN) {
                        const char *sv = c->lex.tokens[p + 2].allocated_str ? c->lex.tokens[p + 2].allocated_str : c->lex.tokens[p + 2].str_val;
                        if (!c->pend.section[0]) {
                            strncpy(c->pend.section, sv, sizeof(c->pend.section) - 1);
                            c->pend.section[sizeof(c->pend.section) - 1] = '\0';
                        }
                        size_t after = p + 4;
                        memmove(&c->lex.tokens[p], &c->lex.tokens[after], (c->lex.token_count - after) * sizeof(c->lex.tokens[0]));
                        c->lex.token_count -= 4;
                        dend -= 4;
                        continue; /* p now holds the token formerly at p+4 */
                    }
                }
                p++;
            }
        }
        /* GNU __attribute__((weak)): the preprocessor rewrites it to a bare
         * `__zc_weak__` identifier.  Consume the marker here (before dispatch)
         * and record it so the following function/object registration marks
         * the symbol weak (AOT -c emits STB_WEAK; a strong definition in
         * another TU then wins at link time - Unity setup stubs). */
        {
            size_t dstart = c->lex.token_pos;
            size_t dend = zero_cc_find_decl_header_end(c, dstart);
            int scan_brace = 0;
            for (size_t p = dstart; p < dend; p++) {
                if (c->lex.tokens[p].type == TK_LBRACE) scan_brace++;
                else if (c->lex.tokens[p].type == TK_RBRACE) { if (scan_brace > 0) scan_brace--; }
                if (scan_brace > 0) continue;
                if (c->lex.tokens[p].type == TK_IDENT) {
                    const char *id = c->lex.tokens[p].allocated_str ? c->lex.tokens[p].allocated_str : c->lex.tokens[p].str_val;
                    if (id && strcmp(id, "__zc_weak__") == 0) {
                        c->pend.weak = 1;
                        size_t after = p + 1;
                        memmove(&c->lex.tokens[p], &c->lex.tokens[after], (c->lex.token_count - after) * sizeof(c->lex.tokens[0]));
                        c->lex.token_count--;
                        dend--;
                        break;
                    }
                }
            }
        }
        /* GNU __attribute__((interrupt(...))): the preprocessor rewrites it to
         * `__zc_interrupt__("mode")` or bare `__zc_interrupt__`. Consume marker
         * before dispatch and record it so the function is registered as an ISR. */
        {
            size_t dstart = c->lex.token_pos;
            size_t dend = zero_cc_find_decl_header_end(c, dstart);
            int scan_brace = 0;
            for (size_t p = dstart; p < dend; p++) {
                if (c->lex.tokens[p].type == TK_LBRACE) scan_brace++;
                else if (c->lex.tokens[p].type == TK_RBRACE) { if (scan_brace > 0) scan_brace--; }
                if (scan_brace > 0) continue;
                if (c->lex.tokens[p].type == TK_IDENT) {
                    const char *id = c->lex.tokens[p].allocated_str ? c->lex.tokens[p].allocated_str : c->lex.tokens[p].str_val;
                    if (id && strcmp(id, "__zc_interrupt__") == 0) {
                        c->pend.interrupt = 1;
                        if (p + 3 < dend &&
                            c->lex.tokens[p + 1].type == TK_LPAREN &&
                            (c->lex.tokens[p + 2].type == TK_STRING || c->lex.tokens[p + 2].type == TK_IDENT) &&
                            c->lex.tokens[p + 3].type == TK_RPAREN) {
                            const char *sv = c->lex.tokens[p + 2].allocated_str ? c->lex.tokens[p + 2].allocated_str : c->lex.tokens[p + 2].str_val;
                            if (sv) {
                                strncpy(c->pend.interrupt_mode, sv, sizeof(c->pend.interrupt_mode) - 1);
                                c->pend.interrupt_mode[sizeof(c->pend.interrupt_mode) - 1] = '\0';
                            }
                            size_t after = p + 4;
                            memmove(&c->lex.tokens[p], &c->lex.tokens[after], (c->lex.token_count - after) * sizeof(c->lex.tokens[0]));
                            c->lex.token_count -= 4;
                            dend -= 4;
                        } else {
                            size_t after = p + 1;
                            memmove(&c->lex.tokens[p], &c->lex.tokens[after], (c->lex.token_count - after) * sizeof(c->lex.tokens[0]));
                            c->lex.token_count--;
                            dend--;
                        }
                        break;
                    }
                    if (id && strcmp(id, "__zc_ms_abi__") == 0) {
                        c->pend.ms_abi = 1;
                        size_t after = p + 1;
                        memmove(&c->lex.tokens[p], &c->lex.tokens[after], (c->lex.token_count - after) * sizeof(c->lex.tokens[0]));
                        c->lex.token_count--;
                        dend--;
                        p--;
                        continue;
                    }
                    if (id && strcmp(id, "__zc_sysv_abi__") == 0) {
                        c->pend.ms_abi = 2;
                        size_t after = p + 1;
                        memmove(&c->lex.tokens[p], &c->lex.tokens[after], (c->lex.token_count - after) * sizeof(c->lex.tokens[0]));
                        c->lex.token_count--;
                        dend--;
                        p--;
                        continue;
                    }
                    if (id && strcmp(id, "__zc_dllimport__") == 0) {
                        c->pend.dllimport = 1;
                        size_t after = p + 1;
                        memmove(&c->lex.tokens[p], &c->lex.tokens[after], (c->lex.token_count - after) * sizeof(c->lex.tokens[0]));
                        c->lex.token_count--;
                        dend--;
                        p--;
                        continue;
                    }
                    if (id && strcmp(id, "__zc_dllexport__") == 0) {
                        c->pend.dllexport = 1;
                        size_t after = p + 1;
                        memmove(&c->lex.tokens[p], &c->lex.tokens[after], (c->lex.token_count - after) * sizeof(c->lex.tokens[0]));
                        c->lex.token_count--;
                        dend--;
                        p--;
                        continue;
                    }
                }
            }
        }
        /* C23 6.7.2.4: `constexpr`.  Three cases:
         *   - data declaration (initialized variable): behaves as `const`;
         *   - function definition/declaration: accepted, the function is
         *     marked constexpr for compile-time evaluation (CTFE);
         *   - typedef: rejected ("'constexpr' requires an initialized data
         *     declaration", gcc parity). */
        if (c->lex.tokens[c->lex.token_pos].type == TK_CONSTEXPR) {
            bool is_fn = (c->lex.tokens[c->lex.token_pos].type == TK_IDENT &&
                          c->lex.token_pos + 1 < c->lex.token_count &&
                          c->lex.tokens[c->lex.token_pos + 1].type == TK_LPAREN);
            /* Probe past specifiers to find the declarator kind. */
            size_t probe = c->lex.token_pos;
            while (probe < c->lex.token_count &&
                   (c->lex.tokens[probe].type == TK_CONSTEXPR ||
                    c->lex.tokens[probe].type == TK_STATIC ||
                    c->lex.tokens[probe].type == TK_INLINE ||
                    c->lex.tokens[probe].type == TK_REGISTER ||
                    c->lex.tokens[probe].type == TK_CONST ||
                    c->lex.tokens[probe].type == TK_VOLATILE ||
                    c->lex.tokens[probe].type == TK_EXTERN ||
                    c->lex.tokens[probe].type == TK_THREAD_LOCAL)) probe++;
            while (probe < c->lex.token_count && c->lex.tokens[probe].type == TK_ALIGNAS) {
                probe++;
                if (probe < c->lex.token_count && c->lex.tokens[probe].type == TK_LPAREN) {
                    int depth = 1; probe++;
                    while (probe < c->lex.token_count && depth > 0) {
                        if (c->lex.tokens[probe].type == TK_LPAREN) depth++;
                        else if (c->lex.tokens[probe].type == TK_RPAREN) depth--;
                        probe++;
                    }
                } else { probe++; }
            }
            while (probe < c->lex.token_count) {
                ZeroCCTokType pt = c->lex.tokens[probe].type;
                if (pt == TK_STRUCT || pt == TK_UNION || pt == TK_ENUM) {
                    probe++;
                    skip_c23_attributes_at(c, &probe);
                    if (probe < c->lex.token_count && c->lex.tokens[probe].type == TK_LBRACE) {
                        int depth = 0;
                        while (probe < c->lex.token_count) {
                            if (c->lex.tokens[probe].type == TK_LBRACE) depth++;
                            else if (c->lex.tokens[probe].type == TK_RBRACE) {
                                if (depth == 0) break;
                                depth--;
                            }
                            probe++;
                        }
                        probe++;
                    } else if (probe < c->lex.token_count && c->lex.tokens[probe].type == TK_IDENT) {
                        probe++;
                        skip_c23_attributes_at(c, &probe);
                        if (probe < c->lex.token_count && c->lex.tokens[probe].type == TK_LBRACE) {
                            int depth = 0;
                            while (probe < c->lex.token_count) {
                                if (c->lex.tokens[probe].type == TK_LBRACE) depth++;
                                else if (c->lex.tokens[probe].type == TK_RBRACE) {
                                    if (depth == 0) break;
                                    depth--;
                                }
                                probe++;
                            }
                            probe++;
                        }
                    }
                    continue;
                }
                if (is_type_specifier_at(c, probe, pt) ||
                    pt == TK_STAR || pt == TK_CONST ||
                    pt == TK_VOLATILE || pt == TK_RESTRICT) {
                    probe++;
                    continue;
                }
                break;
            }
            bool is_typedef = (probe < c->lex.token_count &&
                               c->lex.tokens[probe].type == TK_TYPEDEF);
            is_fn = (probe < c->lex.token_count &&
                     c->lex.tokens[probe].type == TK_IDENT &&
                     probe + 1 < c->lex.token_count &&
                     c->lex.tokens[probe + 1].type == TK_LPAREN);

            if (is_typedef) {
                diag_report_error_at_token(c, "'constexpr' requires an initialized data declaration");
                c->diag.had_error = 1;
                size_t p = c->lex.token_pos;
                int paren = 0, brace = 0;
                bool done = false;
                while (p < c->lex.token_count && !done) {
                    ZeroCCTokType tt = c->lex.tokens[p].type;
                    if (tt == TK_LPAREN) paren++;
                    else if (tt == TK_RPAREN) { if (paren > 0) paren--; }
                    else if (tt == TK_LBRACE) brace++;
                    else if (tt == TK_RBRACE) {
                        if (brace > 0) brace--;
                        if (brace == 0 && paren == 0) { p++; done = true; }
                    }
                    else if (tt == TK_SEMI && paren == 0 && brace == 0) { p++; done = true; }
                    if (!done) p++;
                }
                c->lex.token_pos = p;
                continue;
            }
            if (is_fn) {
                /* constexpr function: record the marker on the compiler so
                 * the function parser (zero_cc_compile_function) can pick it
                 * up and set ZeroCCFunction.is_constexpr.  Rewrite to TK_CONST
                 * so the rest of the declaration path treats it as a const
                 * qualifier (harmless for functions). */
                c->pend.constexpr_fn = 1;
                c->lex.tokens[c->lex.token_pos].type = TK_CONST;
                /* fall through to the normal function dispatch */
            } else {
                /* constexpr data declaration: behaves as const. */
                c->lex.tokens[c->lex.token_pos].type = TK_CONST;
                /* fall through to the normal dispatch */
            }
        }
        /* Empty declaration at file scope (`;`) - legal C (C99 6.7) and a
         * common byproduct of attribute macros that carry their own `;`
         * (c-torture execute/20230630-2/4: `__attribute__((...));` after a
         * struct declarator leaves `} name ; ;`). */
        if (c->lex.tokens[c->lex.token_pos].type == TK_SEMI) {
            c->lex.token_pos++;
            continue;
        }
        if (c->lex.tokens[c->lex.token_pos].type == TK_TYPEDEF ||
            zc_filescope_enum_def_at(c, c->lex.token_pos) ||
            zc_filescope_struct_def_at(c, c->lex.token_pos)) {
            /* Sprint 65: `struct S { ... } name (params)` - a function
             * returning the struct (the `;` after the body is omitted when
             * a declarator follows).  The function parser handles the
             * inline struct body as the return type. */
            if ((c->lex.tokens[c->lex.token_pos].type == TK_STRUCT || c->lex.tokens[c->lex.token_pos].type == TK_UNION) &&
                zero_cc_struct_def_is_fn(c)) {
                zero_cc_compile_function(c, &shared_ctx, perm);
                continue;
            }
            zero_cc_compile_top_level_decl(c);
            continue;
        }
        if (c->lex.tokens[c->lex.token_pos].type == TK_STATIC_ASSERT) {
            zero_cc_stmt_static_assert(c);
            continue;
        }

        /* Top-level file-scope inline assembly: __asm__ [volatile] ("template"*) ; */
        if (c->lex.tokens[c->lex.token_pos].type == TK_IDENT) {
            const char *id = c->lex.tokens[c->lex.token_pos].allocated_str ?
                             c->lex.tokens[c->lex.token_pos].allocated_str :
                             c->lex.tokens[c->lex.token_pos].str_val;
            if (id && (strcmp(id, "__asm__") == 0 || strcmp(id, "__asm") == 0 || strcmp(id, "asm") == 0)) {
                size_t probe = c->lex.token_pos + 1;
                if (probe < c->lex.token_count && (c->lex.tokens[probe].type == TK_VOLATILE ||
                    (c->lex.tokens[probe].type == TK_IDENT &&
                     (strcmp(c->lex.tokens[probe].str_val, "__volatile__") == 0 ||
                      strcmp(c->lex.tokens[probe].str_val, "volatile") == 0)))) {
                    probe++;
                }
                if (probe < c->lex.token_count && c->lex.tokens[probe].type == TK_LPAREN) {
                    c->lex.token_pos = probe + 1; /* skip __asm__ [volatile] ( */
                    /* Accumulate string literals */
                    char *asm_buf = NULL;
                    size_t asm_len = 0;
                    while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_STRING) {
                        const char *s = c->lex.tokens[c->lex.token_pos].allocated_str ?
                                        c->lex.tokens[c->lex.token_pos].allocated_str :
                                        c->lex.tokens[c->lex.token_pos].str_val;
                        if (s) {
                            size_t slen = strlen(s);
                            char *nb = (char *)realloc(asm_buf, asm_len + slen + 1);
                            if (nb) {
                                asm_buf = nb;
                                memcpy(asm_buf + asm_len, s, slen);
                                asm_len += slen;
                                asm_buf[asm_len] = '\0';
                            }
                        }
                        c->lex.token_pos++;
                    }
                    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) {
                        c->lex.token_pos++;
                    }
                    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) {
                        c->lex.token_pos++;
                    }
                    if (asm_buf) {
                        /* Record in c->asm_st.file_scope */
                        if (c->asm_st.file_scope_count >= c->asm_st.file_scope_cap) {
                            size_t ncap = c->asm_st.file_scope_cap ? c->asm_st.file_scope_cap * 2 : 8;
                            c->asm_st.file_scope = (char **)realloc(c->asm_st.file_scope, ncap * sizeof(char *));
                            c->asm_st.file_scope_cap = ncap;
                        }
                        c->asm_st.file_scope[c->asm_st.file_scope_count++] = asm_buf;
                        /* Emit to .s if open */
                        if (c->asm_st.out) {
                            fprintf(c->asm_st.out, "#APP\n\t%s\n#NO_APP\n", asm_buf);
                        } else if (!c->asm_st.emit && BE(c)->core.emit_filescope_asm_mc) {
                            BE(c)->core.emit_filescope_asm_mc(c, asm_buf);
                        } else if (!c->asm_st.emit) {
                            fprintf(stderr, "zerocc: warning: file-scope asm() is not supported by the raw binary emitter for this target; use -S with a system assembler\n");
                        }
                    }
                    continue;
                }
            }
        }

        /* Extern symbol declarations */
        if (c->lex.tokens[c->lex.token_pos].type == TK_EXTERN) {
            /* Probe ahead: if there is an '=' before ';', this is an initialized
             * definition (C99 6.9.2p2: "extern int t = 0;"), not an external
             * declaration. Let the global variable parser handle it. */
            size_t probe_eq = c->lex.token_pos + 1;
            int p_paren = 0, p_brace = 0;
            bool has_assign = false;
            while (probe_eq < c->lex.token_count && (c->lex.tokens[probe_eq].type != TK_SEMI || p_paren > 0 || p_brace > 0)) {
                if (c->lex.tokens[probe_eq].type == TK_LPAREN) p_paren++;
                else if (c->lex.tokens[probe_eq].type == TK_RPAREN) { if (p_paren > 0) p_paren--; }
                else if (c->lex.tokens[probe_eq].type == TK_LBRACE) p_brace++;
                else if (c->lex.tokens[probe_eq].type == TK_RBRACE) { if (p_brace > 0) p_brace--; }
                else if (c->lex.tokens[probe_eq].type == TK_ASSIGN && p_paren == 0 && p_brace == 0) {
                    has_assign = true;
                    break;
                }
                probe_eq++;
            }
            if (!has_assign) {
            c->lex.token_pos++; /* skip extern */
            if (c->lex.token_pos < c->lex.token_count &&
                c->lex.tokens[c->lex.token_pos].type == TK_THREAD_LOCAL) {
                c->lex.token_pos++; /* skip _Thread_local / __thread */
            }
            size_t after_extern = c->lex.token_pos;
            /* Sprint 72: a specifier run may follow `extern` (C99 6.7.1):
             * `extern inline int f(void);`, `extern __inline__ u32 f(int)
             * { ... }`, `extern const int x;`.  Skip the run so the type
             * name is found.  If the declaration turns out to be a function
             * (identifier + parens after the type), the position resets to
             * after_extern and the normal top-level path handles it (that
             * path skips the same specifier run, and the function parser
             * re-skips static/inline/_Noreturn itself). */
            {
                size_t probe = after_extern;
                for (int k = 0; k < 8 && probe < c->lex.token_count; k++) {
                    ZeroCCTokType pk = c->lex.tokens[probe].type;
                    if (pk == TK_INLINE || pk == TK_STATIC || pk == TK_CONST ||
                        pk == TK_VOLATILE || pk == TK_NORETURN || pk == TK_THREAD_LOCAL) probe++;
                    else break;
                }
                c->lex.token_pos = probe;
            }
            /* Anonymous struct/union extern: `extern struct { ... } name;` */
            bool ext_is_union = (c->lex.tokens[c->lex.token_pos].type == TK_UNION);
            /* Parse type and identifier */
            ZeroCCType ext_type = zero_cc_parse_type_name(c);
            if (c->lex.tokens[c->lex.token_pos].type == TK_LBRACE) {
                /* Consume the body so the member layout is known; the
                 * declarator name follows the closing brace. */
                ext_type = zero_cc_parse_struct_body(c, ext_is_union);
            }
            /* Trailing qualifiers between the type name and the declarator:
             * `extern int const x;` (C99 6.7.1 - specifier order is free). */
            while (c->lex.token_pos < c->lex.token_count &&
                   (c->lex.tokens[c->lex.token_pos].type == TK_CONST ||
                    c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE ||
                    c->lex.tokens[c->lex.token_pos].type == TK_RESTRICT ||
                    c->lex.tokens[c->lex.token_pos].type == TK_INLINE ||
                    c->lex.tokens[c->lex.token_pos].type == TK_NORETURN)) c->lex.token_pos++;
            /* C89 parenthesized declarator: `extern int (f) (int);` */
            zc_unparen_declarator(c);
            ZeroCCType base_ext_type = (ext_type.tag == TYPE_PTR && ext_type.base) ? *ext_type.base : ext_type;
            if (c->lex.tokens[c->lex.token_pos].type == TK_IDENT && c->lex.tokens[c->lex.token_pos + 1].type == TK_LPAREN) {
                /* Extern function declaration/prototype: let function parser handle it */
                c->lex.token_pos = after_extern;
            } else if (c->lex.tokens[c->lex.token_pos].type == TK_LPAREN &&
                       c->lex.token_pos + 1 < c->lex.token_count &&
                       c->lex.tokens[c->lex.token_pos + 1].type == TK_STAR) {
                /* Sprint 72: function-pointer variable
                 * (`extern int (*gp)(const char*);`) or array of function
                 * pointers (`extern void (*f[])(void);`).  Parse the
                 * declarator; a true function declarator
                 * (`extern void (*g(void))(void);`) resets for the function
                 * parser, otherwise the name is registered as an extern
                 * OBJECT with the declarator-applied type (no storage). */
                ZeroCCASTArena darena;
                ZeroCCDeclarator d;
                zero_cc_ast_arena_init(&darena, 256);
                if (!zero_cc_parse_declarator(c, &darena, &shared_ctx, &d, false) || !d.name ||
                    zero_cc_declarator_is_function(&d)) {
                    zero_cc_ast_arena_free(&darena);
                    c->lex.token_pos = after_extern;
                } else {
                    ZeroCCType dt = zero_cc_declarator_apply(&d, ext_type);
                    char ext_name[128];
                    snprintf(ext_name, sizeof(ext_name), "%s", d.name);
                    if (c->syms.function_count < ZERO_CC_MAX_FUNCTIONS) {
                        ZeroCCFunction *fn = &c->syms.functions[c->syms.function_count++];
                        fn->text_offset = 0; /* External, no code */
                        snprintf(fn->name, sizeof(fn->name), "%s", ext_name);
                        fn->return_type = dt;
                        fn->is_external = true;
                        fn->is_prototype = true;
                        fn->is_object = true; /* extern variable, not a function */
                        fn->is_dllimport = (c->pend.dllimport != 0);
                        fn->is_dllexport = (c->pend.dllexport != 0);
                    }
                    zero_cc_ast_arena_free(&darena);
                    /* Comma declarators share the applied type. */
                    while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_COMMA) {
                        c->lex.token_pos++;
                        while (c->lex.token_pos < c->lex.token_count &&
                               (c->lex.tokens[c->lex.token_pos].type == TK_CONST ||
                                c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE ||
                                c->lex.tokens[c->lex.token_pos].type == TK_STAR)) c->lex.token_pos++;
                        if (c->lex.token_pos >= c->lex.token_count || c->lex.tokens[c->lex.token_pos].type != TK_IDENT) {
                            while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_SEMI) c->lex.token_pos++;
                            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
                            break;
                        }
                        char ext_name2[128];
                        snprintf(ext_name2, sizeof(ext_name2), "%s", c->lex.tokens[c->lex.token_pos].str_val);
                        c->lex.token_pos++;
                        if (c->syms.function_count < ZERO_CC_MAX_FUNCTIONS) {
                            ZeroCCFunction *fn = &c->syms.functions[c->syms.function_count++];
                            fn->text_offset = 0;
                            snprintf(fn->name, sizeof(fn->name), "%s", ext_name2);
                            fn->return_type = dt;
                            fn->is_external = true;
                            fn->is_prototype = true;
                            fn->is_object = true;
                        }
                    }
                    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
                    continue;
                }
            } else if (c->lex.tokens[c->lex.token_pos].type == TK_IDENT) {
                ZeroCCType cur_ext_type = ext_type;
                while (c->lex.tokens[c->lex.token_pos].type == TK_IDENT) {
                    char ext_name[128];
                    snprintf(ext_name, sizeof(ext_name), "%s", c->lex.tokens[c->lex.token_pos].str_val);
                    c->lex.token_pos++;
                    /* Array suffixes: extern arrays need no storage, only the
                     * declaration (`extern char foo[], bar[];`,
                     * `extern struct S x[];`, `extern short d[64][64];`).
                     * The declared type must keep its array-ness (C99 6.7.9):
                     * `extern unsigned long aa[];` declares an (incomplete)
                     * ARRAY, not a pointer - otherwise `*aa` later lowers to
                     * a double load (c-torture execute/20000403-1). */
                    int64_t ext_dims[8];
                    int ext_dim_count = 0;
                    while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LBRACKET) {
                        c->lex.token_pos++;
                        int64_t ed = 0;
                        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_RBRACKET) {
                            ed = zero_cc_eval_const_expr(c);
                        }
                        while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_RBRACKET) c->lex.token_pos++;
                        if (c->lex.token_pos < c->lex.token_count) c->lex.token_pos++; /* skip ']' */
                        if (ext_dim_count < 8) ext_dims[ext_dim_count++] = ed;
                    }
                    ZeroCCType ext_decl_type = cur_ext_type;
                    for (int d = ext_dim_count - 1; d >= 0; d--) {
                        ext_decl_type = zero_cc_type_array(&ext_decl_type, ext_dims[d] > 0 ? ext_dims[d] : 1);
                    }
                    /* Register as external symbol (no code generation, just declaration) */
                    if (c->syms.function_count < ZERO_CC_MAX_FUNCTIONS) {
                        ZeroCCFunction *fn = &c->syms.functions[c->syms.function_count++];
                        fn->text_offset = 0; /* External, no code */
                        snprintf(fn->name, sizeof(fn->name), "%s", ext_name);
                        fn->return_type = ext_decl_type;
                        fn->is_external = true;
                        fn->is_prototype = true;
                        fn->is_object = true; /* extern variable, not a function */
                        fn->is_dllimport = (c->pend.dllimport != 0);
                        fn->is_dllexport = (c->pend.dllexport != 0);
                    }
                    /* GNU alias: `extern int b __attribute__((alias("a")));`
                     * - b is a synonym for a's storage.  Register a shadow
                     * entry in the global table (no storage of its own) so
                     * the lowering's find_global_var resolves b -> a and
                     * emits the target's symbol (c-torture alias-3/4). */
                    const char *alias_tgt = NULL;
                    while (zero_cc_parse_alias_attr(c, &c->lex.token_pos, &alias_tgt)) {
                        size_t avsz = ext_decl_type.size > 0 ? ext_decl_type.size : 8;
                        int gi = add_global_var(c, ext_name, ext_decl_type, 0, avsz, false, false);
                        if (gi >= 0) {
                            ZeroCCGlobalVar *agv = &c->syms.global_vars[gi];
                            snprintf(agv->alias_target, sizeof(agv->alias_target), "%s", alias_tgt);
                            ZeroCCGlobalVar *tg = find_global_var(c, alias_tgt);
                            if (tg) agv->data_offset = tg->data_offset;
                        }
                    }
                    /* GNU asm label after an extern variable declarator:
                     * `extern const T *name __asm__("prefix" "name");`
                     * - consume it so the stream ends on the comma/semicolon
                     * (c-torture compile/20031112-1: the unconsumed label
                     * used to re-enter the top-level dispatch as a bogus
                     * `__asm__(...)` function). */
                    {
                        char ext_asm_label[128];
                        (void)zero_cc_parse_asm_label(c, ext_asm_label,
                                                      sizeof(ext_asm_label));
                    }
                    if (c->lex.tokens[c->lex.token_pos].type == TK_COMMA) {
                        c->lex.token_pos++;
                        int ptr_d = 0;
                        while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_STAR) {
                            ptr_d++;
                            c->lex.token_pos++;
                            while (c->lex.token_pos < c->lex.token_count &&
                                   (c->lex.tokens[c->lex.token_pos].type == TK_CONST || c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE)) {
                                c->lex.token_pos++;
                            }
                        }
                        cur_ext_type = base_ext_type;
                        for (int pd = 0; pd < ptr_d; pd++) {
                            cur_ext_type = zero_cc_type_ptr(&cur_ext_type);
                        }
                    } else {
                        break;
                    }
                }
                if (c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
                continue;
            } else {
                /* Syntax error: report error and skip until semicolon */
                diag_report_error_at_token(c, "expected identifier in extern declaration");
                while (c->lex.tokens[c->lex.token_pos].type != TK_EOF && c->lex.tokens[c->lex.token_pos].type != TK_SEMI) c->lex.token_pos++;
                if (c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
                continue;
            }
            }
        }

        /* C89-style implicit-int function definition: an unknown identifier
         * directly followed by '(' (`main(){ ... }`, `static f(x){ ... }`) is
         * a function with a defaulted return type, not a variable declaration.
         * Look past storage-class prefixes so both forms are detected. Let the
         * function parser handle it (it warns, per gcc's -Wimplicit-int). */
        bool bare_fn_ident = false;
        {
            size_t probe = c->lex.token_pos;
            while (probe < c->lex.token_count &&
                   (c->lex.tokens[probe].type == TK_STATIC ||
                    c->lex.tokens[probe].type == TK_INLINE ||
                    c->lex.tokens[probe].type == TK_CONST ||
                    c->lex.tokens[probe].type == TK_VOLATILE ||
                    c->lex.tokens[probe].type == TK_NORETURN)) probe++;
            /* C89 6.4.4.1: the identifier of `IDENT ( ...` is the function
             * name with an int return type - even when the identifier is a
             * struct/union/enum tag or a typedef alias (separate
             * namespaces).  The `(` must not open a function-pointer
             * declarator (`T (*f)(...)`) - that is a variable, handled by
             * the declaration path. */
            bare_fn_ident = (probe + 2 < c->lex.token_count &&
                c->lex.tokens[probe].type == TK_IDENT &&
                c->lex.tokens[probe + 1].type == TK_LPAREN &&
                c->lex.tokens[probe + 2].type != TK_STAR &&
                strcmp(c->lex.tokens[probe].str_val, "__zc_vector_size__") != 0 &&
                strcmp(c->lex.tokens[probe].str_val, "__zc_aligned__") != 0 &&
                strcmp(c->lex.tokens[probe].str_val, "__zc_packed__") != 0 &&
                strcmp(c->lex.tokens[probe].str_val, "__zc_mode__") != 0);
        }

        /* Global variable declarations */
        if (!bare_fn_ident && (
            c->lex.tokens[c->lex.token_pos].type == TK_ALIGNAS ||
            c->lex.tokens[c->lex.token_pos].type == TK_STATIC ||
            c->lex.tokens[c->lex.token_pos].type == TK_INLINE ||
            c->lex.tokens[c->lex.token_pos].type == TK_REGISTER ||
            c->lex.tokens[c->lex.token_pos].type == TK_CONST ||
            c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE ||
            c->lex.tokens[c->lex.token_pos].type == TK_EXTERN ||
            c->lex.tokens[c->lex.token_pos].type == TK_INT || c->lex.tokens[c->lex.token_pos].type == TK_CHAR ||
            c->lex.tokens[c->lex.token_pos].type == TK_VOID || c->lex.tokens[c->lex.token_pos].type == TK_FLOAT_KW ||
            c->lex.tokens[c->lex.token_pos].type == TK_DOUBLE_KW || c->lex.tokens[c->lex.token_pos].type == TK_BOOL_KW ||
            c->lex.tokens[c->lex.token_pos].type == TK_SIGNED || c->lex.tokens[c->lex.token_pos].type == TK_UNSIGNED ||
            c->lex.tokens[c->lex.token_pos].type == TK_SHORT || c->lex.tokens[c->lex.token_pos].type == TK_LONG ||
            c->lex.tokens[c->lex.token_pos].type == TK_STRUCT || c->lex.tokens[c->lex.token_pos].type == TK_UNION ||
            c->lex.tokens[c->lex.token_pos].type == TK_ENUM ||
            c->lex.tokens[c->lex.token_pos].type == TK_STAR ||
            c->lex.tokens[c->lex.token_pos].type == TK_ATOMIC ||
            c->lex.tokens[c->lex.token_pos].type == TK_TYPEOF || c->lex.tokens[c->lex.token_pos].type == TK_TYPEOF_UNQUAL ||
            c->lex.tokens[c->lex.token_pos].type == TK_IDENT)) {
            /* Save position before parsing - needed to back up for function definitions */
            size_t global_start = c->lex.token_pos;
            /* Check for static / inline / register keywords
             * (`register` at file scope is accepted and ignored -
             * c-torture execute/pr51447: `register void *ptr asm ("rbx");`) */
            bool is_static = false;
            bool is_thread_local = false;
            bool gq_const = false, gq_volatile = false;
            while (c->lex.token_pos < c->lex.token_count && (c->lex.tokens[c->lex.token_pos].type == TK_STATIC ||
                   c->lex.tokens[c->lex.token_pos].type == TK_INLINE ||
                   c->lex.tokens[c->lex.token_pos].type == TK_REGISTER ||
                   c->lex.tokens[c->lex.token_pos].type == TK_CONST ||
                   c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE ||
                   c->lex.tokens[c->lex.token_pos].type == TK_EXTERN ||
                   c->lex.tokens[c->lex.token_pos].type == TK_THREAD_LOCAL)) {
                if (c->lex.tokens[c->lex.token_pos].type == TK_STATIC) {
                    is_static = true;
                }
                if (c->lex.tokens[c->lex.token_pos].type == TK_THREAD_LOCAL) {
                    is_thread_local = true;
                }
                if (c->lex.tokens[c->lex.token_pos].type == TK_CONST) gq_const = true;
                if (c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE) gq_volatile = true;
                c->lex.token_pos++;
            }
            if (is_thread_local) {
                zero_cc_decl_thread_local(c, &shared_ctx, perm, is_static);
                continue;
            }
            /* C11 `_Alignas(N)` / GNU aligned(N) leading a global:
             * `__attribute__((aligned(8))) unsigned long long ll;` or
             * `_Alignas(16) int x;` - consume the marker/keyword now
             * (otherwise it is read as the type name) and remember the
             * value; it is applied to the base type once parsed. The
             * C11 form (a real TK_ALIGNAS token) aligns without padding
             * the scalar's size (C11 6.7.5); the GNU attribute pads. */
            size_t global_align = 0;
            bool global_align_c11 = false;
            {
                size_t probe = 0;
                while (c->lex.token_pos < c->lex.token_count &&
                       (c->lex.tokens[c->lex.token_pos].type == TK_ALIGNAS ||
                        (c->lex.tokens[c->lex.token_pos].type == TK_IDENT &&
                         strcmp(c->lex.tokens[c->lex.token_pos].str_val, "__zc_aligned__") == 0))) {
                    if (c->lex.tokens[c->lex.token_pos].type == TK_ALIGNAS) global_align_c11 = true;
                    if (!zero_cc_parse_aligned_attr(c, &c->lex.token_pos, &probe)) break;
                    if (probe > global_align) global_align = probe;
                }
            }
            if (global_align > 0 &&
                (c->lex.tokens[c->lex.token_pos].type != TK_INT && c->lex.tokens[c->lex.token_pos].type != TK_CHAR &&
                 c->lex.tokens[c->lex.token_pos].type != TK_SHORT && c->lex.tokens[c->lex.token_pos].type != TK_LONG &&
                 c->lex.tokens[c->lex.token_pos].type != TK_SIGNED && c->lex.tokens[c->lex.token_pos].type != TK_UNSIGNED &&
                 c->lex.tokens[c->lex.token_pos].type != TK_FLOAT_KW && c->lex.tokens[c->lex.token_pos].type != TK_DOUBLE_KW &&
                 c->lex.tokens[c->lex.token_pos].type != TK_STRUCT && c->lex.tokens[c->lex.token_pos].type != TK_UNION &&
                 c->lex.tokens[c->lex.token_pos].type != TK_ENUM && c->lex.tokens[c->lex.token_pos].type != TK_IDENT &&
                 c->lex.tokens[c->lex.token_pos].type != TK_TYPEOF && c->lex.tokens[c->lex.token_pos].type != TK_TYPEOF_UNQUAL)) {
                /* Marker not followed by a type: skip past it to recover. */
                while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_SEMI) c->lex.token_pos++;
                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
                continue;
            }
            /* Tag-only forward declaration: `struct A;` / `union B;` /
             * `enum C;`.  Legal C, ubiquitous in shared headers; nothing to
             * register (the tag is created by the later definition). */
            if ((c->lex.tokens[c->lex.token_pos].type == TK_STRUCT ||
                 c->lex.tokens[c->lex.token_pos].type == TK_UNION ||
                 c->lex.tokens[c->lex.token_pos].type == TK_ENUM) &&
                c->lex.token_pos + 2 < c->lex.token_count &&
                c->lex.tokens[c->lex.token_pos + 1].type == TK_IDENT &&
                c->lex.tokens[c->lex.token_pos + 2].type == TK_SEMI) {
                c->lex.token_pos += 3;
                continue;
            }
            /* C89 implicit-int VARIABLE declaration: an unknown identifier
             * directly followed by `,` / `=` / `;` is a variable name, not
             * a type (`a, b, c;`, `two52 = 4.5, w6 = -1.6;` - gcc
             * -Wimplicit-int).  Default the base type to int and let the
             * declarator loop read the name(s); the identifier is NOT
             * consumed. */
            ZeroCCType gtype;
            if (c->lex.tokens[c->lex.token_pos].type == TK_STAR) {
                /* `*t29;` - implicit-int pointer variable: the declarator
                 * loop consumes the star and the name. */
                gtype = zero_cc_type_int();
            } else if (c->lex.tokens[c->lex.token_pos].type == TK_IDENT &&
                !zero_cc_find_typedef(c, c->lex.tokens[c->lex.token_pos].str_val) &&
                !zero_cc_find_struct(c, c->lex.tokens[c->lex.token_pos].str_val) &&
                !zero_cc_find_enum(c, c->lex.tokens[c->lex.token_pos].str_val) &&
                !find_global_var(c, c->lex.tokens[c->lex.token_pos].str_val)) {
                size_t nxt = c->lex.token_pos + 1;
                bool impl_int_var = (nxt < c->lex.token_count &&
                    (c->lex.tokens[nxt].type == TK_COMMA ||
                     c->lex.tokens[nxt].type == TK_ASSIGN ||
                     c->lex.tokens[nxt].type == TK_SEMI));
                if (!impl_int_var && nxt < c->lex.token_count &&
                    c->lex.tokens[nxt].type == TK_LBRACKET) {
                    /* `static a[];` - array declarator after the implicit
                     * int base; probe to the matching ']' and require the
                     * declaration to continue (`,`) or end (`;`). */
                    size_t d2 = nxt;
                    int bd = 0;
                    while (d2 < c->lex.token_count) {
                        if (c->lex.tokens[d2].type == TK_LBRACKET) bd++;
                        else if (c->lex.tokens[d2].type == TK_RBRACKET) { bd--; if (bd == 0) break; }
                        d2++;
                    }
                    if (d2 < c->lex.token_count && c->lex.tokens[d2].type == TK_RBRACKET &&
                        d2 + 1 < c->lex.token_count &&
                        (c->lex.tokens[d2 + 1].type == TK_SEMI ||
                         c->lex.tokens[d2 + 1].type == TK_COMMA ||
                         c->lex.tokens[d2 + 1].type == TK_ASSIGN)) {
                        impl_int_var = true;
                    }
                }
                if (impl_int_var) {
                    gtype = zero_cc_type_int();
                } else {
                    gtype = zero_cc_parse_type_name(c);
                }
            } else {
                gtype = zero_cc_parse_type_name(c);
            }
            /* Trailing qualifiers after the type name: `unsigned long long
             * const data[64]`, `void volatile f();` (C99 6.7.1). */
            while (c->lex.token_pos < c->lex.token_count &&
                   (c->lex.tokens[c->lex.token_pos].type == TK_CONST ||
                    c->lex.tokens[c->lex.token_pos].type == TK_VOLATILE ||
                    c->lex.tokens[c->lex.token_pos].type == TK_RESTRICT ||
                    c->lex.tokens[c->lex.token_pos].type == TK_STATIC ||
                    c->lex.tokens[c->lex.token_pos].type == TK_INLINE ||
                    c->lex.tokens[c->lex.token_pos].type == TK_EXTERN ||
                    c->lex.tokens[c->lex.token_pos].type == TK_NORETURN)) {
                if (c->lex.tokens[c->lex.token_pos].type == TK_STATIC) is_static = true;
                c->lex.token_pos++;
            }
            if (global_align > 0) {
                if (gtype.tag == TYPE_STRUCT || gtype.tag == TYPE_UNION) {
                    ZeroCCType *st = zero_cc_find_struct(c, gtype.struct_name);
                    if (!st) st = zero_cc_find_typedef(c, gtype.struct_name);
                    if (st && global_align > st->align) {
                        st->align = global_align;
                        if (st->size < global_align) st->size = global_align;
                        if ((st->size % global_align) != 0) {
                            st->size = (st->size + global_align - 1) / global_align * global_align;
                        }
                        gtype = *st;
                    }
                } else if (global_align > gtype.align) {
                    gtype.align = global_align;
                    if (!global_align_c11) {
                        /* GNU aligned(N) attribute pads the type; C11
                         * _Alignas does not change sizeof. */
                        if (gtype.size < global_align) gtype.size = global_align;
                        if ((gtype.size % global_align) != 0) {
                            gtype.size = (gtype.size + global_align - 1) / global_align * global_align;
                        }
                    }
                }
            }
            /* Pointer declarators: int *p;  char **pp; */
            int ptr_depth = 0;
            uint8_t ptr_quals[16];
            memset(ptr_quals, 0, sizeof(ptr_quals));
            while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_STAR) {
                int pidx = ptr_depth;
                ptr_depth++;
                c->lex.token_pos++;
                uint8_t pq = zc_consume_qualifiers(c, &c->lex.token_pos);
                if (pidx < 16) ptr_quals[pidx] = pq;
                /* GNU aligned(N) marker between pointer chunks:
                 * `int *__attribute__((aligned(16))) *p;` */
                {
                    size_t probe = 0;
                    while (zero_cc_parse_aligned_attr(c, &c->lex.token_pos, &probe)) { /* skip */ }
                }
            }
            /* Keep the pre-pointer base so comma declarators with their own
             * star chains (`int a, *b, **c;`) can re-derive their type.
             * zero_cc_parse_type_name may have already consumed declarator
             * stars (recorded in c->expr.type_ptr_depth), so unwrap exactly
             * those layers to get the pure base type. */
            int consumed_ptrs = c->expr.type_ptr_depth;
            ZeroCCType gtype_base = gtype;
            for (int k = 0; k < consumed_ptrs &&
                             gtype_base.tag == TYPE_PTR && gtype_base.base; k++) {
                gtype_base = *gtype_base.base;
            }
            /* A leading `const`/`volatile` consumed above qualifies the
             * BASE type, not the pointer: `const char *ss` = pointer to
             * const char (C99 6.7.3).  Walk to the innermost node so the
             * change propagates through the allocated base chain. */
            if (gq_const || gq_volatile) {
                ZeroCCType *gb = &gtype;
                while (gb->tag == TYPE_PTR && gb->base) gb = gb->base;
                if (gq_const) { gb->is_const = true; gtype_base.is_const = true; }
                if (gq_volatile) { gb->is_volatile = true; gtype_base.is_volatile = true; }
            }
            for (int pd = 0; pd < ptr_depth; pd++) {
                gtype = zero_cc_type_ptr(&gtype);
                if (pd < 16) zc_apply_qual_mask(&gtype, ptr_quals[pd]);
            }
            /* Unwrap pure parenthesized pointer/identifier declarators with no
             * function or array suffixes inside the parentheses, e.g.
             * `int (* (* ... (* q4_var ) ... )) = 0;` (c-torture
             * compile/limits-declparen.c with 1,000 nested `(* ... )` levels). */
            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) {
                size_t p = c->lex.token_pos;
                int paren_d = 0;
                int extra_stars = 0;
                while (p < c->lex.token_count) {
                    ZeroCCTokType pt = c->lex.tokens[p].type;
                    if (pt == TK_LPAREN) { paren_d++; p++; }
                    else if (pt == TK_STAR) { extra_stars++; p++; }
                    else if (pt == TK_CONST || pt == TK_VOLATILE || pt == TK_RESTRICT) { p++; }
                    else break;
                }
                if (paren_d > 0 && p < c->lex.token_count && c->lex.tokens[p].type == TK_IDENT) {
                    size_t id_pos = p;
                    p++;
                    int close_d = 0;
                    while (p < c->lex.token_count && c->lex.tokens[p].type == TK_RPAREN && close_d < paren_d) {
                        close_d++;
                        p++;
                    }
                    if (close_d == paren_d && p < c->lex.token_count &&
                        (c->lex.tokens[p].type == TK_ASSIGN ||
                         c->lex.tokens[p].type == TK_COMMA ||
                         c->lex.tokens[p].type == TK_SEMI ||
                         c->lex.tokens[p].type == TK_LBRACKET)) {
                        int wrap_stars = extra_stars > 16 ? 16 : extra_stars;
                        for (int s = 0; s < wrap_stars; s++) {
                            gtype = zero_cc_type_ptr(&gtype);
                        }
                        ptr_depth += wrap_stars;
                        c->lex.tokens[p - 1] = c->lex.tokens[id_pos];
                        c->lex.token_pos = p - 1;
                    }
                }
            }
            /* Parenthesized pointer declarator: `int (*fp)(void);` — a global
             * function-pointer (or pointer) variable — or a function with a
             * parenthesized declarator such as `void (*getnop(void))(void);`
             * (function returning a function pointer).  The plain
             * `IDENT (params)` shapes below cannot parse the leading `(`. */
            bool pdecl_handoff_fn = false;
            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LPAREN &&
                c->lex.token_pos + 1 < c->lex.token_count && c->lex.tokens[c->lex.token_pos + 1].type == TK_STAR) {
                do {
                    ZeroCCASTArena darena;
                    ZeroCCDeclarator d;
                    zero_cc_ast_arena_init(&darena, 256);
                    if (!zero_cc_parse_declarator(c, &darena, &shared_ctx, &d, false) || !d.name ||
                        zero_cc_declarator_is_function(&d)) {
                        /* A function declarator (definition or prototype):
                         * back up and let the function parser handle it. */
                        zero_cc_ast_arena_free(&darena);
                        c->lex.token_pos = global_start;
                        pdecl_handoff_fn = true;
                        break;
                    }
                    ZeroCCType decl_type = zero_cc_declarator_apply(&d, gtype);
                    /* Unsized array declarator (`double (*a[])(double) = {&f};`):
                     * the bound is inferred from a brace initializer - count
                     * top-level elements. Element width for a function-pointer
                     * array is 8 (a pointer). */
                    bool pdecl_unsized = zero_cc_declarator_has_array(&d);
                    int64_t pdecl_arr_len = 1;
                    if (pdecl_unsized) {
                        pdecl_arr_len = 0;
                        for (int i = 0; i < d.top; i++) {
                            if (d.stack[i].kind == ZERO_CC_DECL_CHUNK_ARRAY && d.stack[i].array_len > 0) {
                                pdecl_arr_len = (int64_t)d.stack[i].array_len;
                            }
                        }
                    }
                    size_t elem_w = 8;
                    size_t vsize = decl_type.size > 0 ? decl_type.size : 8;
                    if (pdecl_unsized && pdecl_arr_len <= 0) {
                        /* Infer below from the brace list; default 1 slot so a
                         * missing initializer still reserves 8 bytes. */
                        vsize = 8;
                    }
                    size_t valign = decl_type.align > 0 ? decl_type.align : 8;
                    if (valign < 8) valign = 8;
                    size_t vpad = (valign - (c->out.data_section.length % valign)) % valign;
                    for (size_t i = 0; i < vpad; i++) zero_cc_emit_u8(&c->out.data_section, 0);
                    size_t voff = c->out.data_section.length;
                    bool vinit = false;
                    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_ASSIGN) {
                        c->lex.token_pos++; /* = */
                        vinit = true;
                        bool brace_init = (c->lex.token_pos < c->lex.token_count &&
                                           c->lex.tokens[c->lex.token_pos].type == TK_LBRACE);
                        if (brace_init && pdecl_unsized && pdecl_arr_len <= 0) {
                            /* Count top-level elements of the brace list
                             * (trailing comma does not add one). */
                            size_t q = c->lex.token_pos + 1;
                            int64_t cnt = 0;
                            int depth = 0;
                            bool trailing = false;
                            while (q < c->lex.token_count) {
                                ZeroCCTokType qt = c->lex.tokens[q].type;
                                if (qt == TK_LBRACE) {
                                    depth++;
                                    if (depth == 1) trailing = false;
                                } else if (qt == TK_RBRACE) {
                                    if (depth == 0) break;
                                    depth--;
                                } else if (depth == 0) {
                                    if (qt == TK_COMMA) { cnt++; trailing = true; }
                                    else trailing = false;
                                }
                                q++;
                            }
                            if (cnt > 0 && trailing) { /* trailing comma */ }
                            else cnt++; /* elements = commas + 1 */
                            pdecl_arr_len = (cnt > 0) ? cnt : 1;
                            vsize = (size_t)pdecl_arr_len * elem_w;
                        }
                        if (brace_init) {
                            /* `{&f, &g}` / `{0}`: one 8-byte slot per element,
                             * each a function address (data reloc, kind 3). */
                            c->lex.token_pos++; /* '{' */
                            size_t slots = pdecl_arr_len > 0 ? (size_t)pdecl_arr_len : 1;
                            for (size_t slot = 0; slot < slots; slot++) {
                                size_t slot_off = voff + slot * elem_w;
                                zero_cc_emit_u64(&c->out.data_section, 0);
                                if (c->lex.token_pos >= c->lex.token_count ||
                                    c->lex.tokens[c->lex.token_pos].type == TK_RBRACE) break;
                                bool is_addr = (c->lex.tokens[c->lex.token_pos].type == TK_AMP);
                                if (is_addr) c->lex.token_pos++;
                                if (c->lex.token_pos < c->lex.token_count &&
                                    c->lex.tokens[c->lex.token_pos].type == TK_IDENT &&
                                    zero_cc_find_function(c, c->lex.tokens[c->lex.token_pos].str_val) &&
                                    c->out.data_reloc_count < ZERO_CC_MAX_DATA_RELOCS) {
                                    char fn_name[128];
                                    snprintf(fn_name, sizeof(fn_name), "%s", c->lex.tokens[c->lex.token_pos].str_val);
                                    c->lex.token_pos++;
                                    ZeroCCDataReloc *dr = &c->out.data_relocs[c->out.data_reloc_count++];
                                    dr->data_patch_offset = slot_off;
                                    dr->target_kind = 3; /* function symbol */
                                    dr->rodata_offset = 0;
                                    dr->target_data_offset = 0;
                                    dr->target_global_idx = -1;
                                    snprintf(dr->target_extern_name, sizeof(dr->target_extern_name), "%s", fn_name);
                                } else {
                                    /* Skip any other constant element. */
                                    int64_t iv = 0;
                                    if (c->lex.tokens[c->lex.token_pos].type == TK_NUM) {
                                        iv = c->lex.tokens[c->lex.token_pos].num_val;
                                        c->lex.token_pos++;
                                    } else {
                                        while (c->lex.token_pos < c->lex.token_count &&
                                               c->lex.tokens[c->lex.token_pos].type != TK_COMMA &&
                                               c->lex.tokens[c->lex.token_pos].type != TK_RBRACE) c->lex.token_pos++;
                                    }
                                    for (size_t b = 0; b < elem_w; b++)
                                        zero_cc_emit_u8(&c->out.data_section, (uint8_t)((uint64_t)iv >> (8 * b)));
                                }
                                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_COMMA) c->lex.token_pos++;
                            }
                            if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RBRACE) c->lex.token_pos++;
                        } else if (c->lex.tokens[c->lex.token_pos].type == TK_AMP &&
                                   c->lex.token_pos + 1 < c->lex.token_count &&
                                   c->lex.tokens[c->lex.token_pos + 1].type == TK_IDENT &&
                                   zero_cc_find_function(c, c->lex.tokens[c->lex.token_pos + 1].str_val) &&
                                   c->out.data_reloc_count < ZERO_CC_MAX_DATA_RELOCS) {
                            /* `int (*fp)(void) = &foo;`: address of a function. */
                            c->lex.token_pos++; /* '&' */
                            char fn_name[128];
                            snprintf(fn_name, sizeof(fn_name), "%s", c->lex.tokens[c->lex.token_pos].str_val);
                            c->lex.token_pos++;
                            zero_cc_emit_u64(&c->out.data_section, 0);
                            ZeroCCDataReloc *dr = &c->out.data_relocs[c->out.data_reloc_count++];
                            dr->data_patch_offset = voff;
                            dr->target_kind = 3; /* function symbol */
                            dr->rodata_offset = 0;
                            dr->target_data_offset = 0;
                            dr->target_global_idx = -1;
                            snprintf(dr->target_extern_name, sizeof(dr->target_extern_name), "%s", fn_name);
                        } else if (c->lex.tokens[c->lex.token_pos].type == TK_AMP &&
                                   c->lex.token_pos + 1 < c->lex.token_count &&
                                   c->lex.tokens[c->lex.token_pos + 1].type == TK_IDENT &&
                                   find_global_var(c, c->lex.tokens[c->lex.token_pos + 1].str_val) &&
                                   c->out.data_reloc_count < ZERO_CC_MAX_DATA_RELOCS) {
                            /* `char (*p)[3] = &ca[0];` - address of a global
                             * (array) object, optionally subscripted:
                             * `&g` / `&g[N]` -> kind-1 data reloc with an
                             * element-scaled addend (c-torture execute/
                             * strlen-6). */
                            c->lex.token_pos++; /* '&' */
                            char gv_name[128];
                            snprintf(gv_name, sizeof(gv_name), "%s", c->lex.tokens[c->lex.token_pos].str_val);
                            c->lex.token_pos++;
                            ZeroCCGlobalVar *gv = find_global_var(c, gv_name);
                            int64_t addend = 0;
                            if (c->lex.token_pos < c->lex.token_count &&
                                c->lex.tokens[c->lex.token_pos].type == TK_LBRACKET) {
                                ZeroCCType gtt = gv ? gv->type : zero_cc_type_int();
                                int64_t gesz = (gtt.tag == TYPE_ARRAY && gtt.base &&
                                                gtt.base->size > 0) ?
                                    (int64_t)gtt.base->size : (int64_t)(gtt.size > 0 ? gtt.size : 8);
                                c->lex.token_pos++; /* '[' */
                                int64_t n = 0;
                                if (c->lex.token_pos < c->lex.token_count &&
                                    c->lex.tokens[c->lex.token_pos].type == TK_NUM) {
                                    n = c->lex.tokens[c->lex.token_pos].num_val;
                                    c->lex.token_pos++;
                                }
                                if (c->lex.token_pos < c->lex.token_count &&
                                    c->lex.tokens[c->lex.token_pos].type == TK_RBRACKET) c->lex.token_pos++;
                                addend = n * gesz;
                            }
                            ZeroCCDataReloc *dr = &c->out.data_relocs[c->out.data_reloc_count++];
                            dr->data_patch_offset = voff;
                            dr->target_kind = 1; /* .data global target */
                            dr->rodata_offset = 0;
                            /* Absolute data offset: the global's own
                             * placement PLUS the element addend (the
                             * patchers compute extra = target -
                             * gv->data_offset; a bare addend of 0 would
                             * become a NEGATIVE extra for any global not
                             * at data offset 0). */
                            dr->target_data_offset = (gv ? gv->data_offset : 0) +
                                                     (size_t)(addend > 0 ? addend : 0);
                            dr->target_global_idx = gv ? (int)(gv - c->syms.global_vars) : -1;
                            zero_cc_emit_u64(&c->out.data_section, 0);
                        } else if (c->lex.tokens[c->lex.token_pos].type == TK_IDENT &&
                                   zero_cc_find_function(c, c->lex.tokens[c->lex.token_pos].str_val) &&
                                   c->out.data_reloc_count < ZERO_CC_MAX_DATA_RELOCS) {
                            /* `int (*fp)(void) = foo;`: function designator
                             * decays to its address (data reloc, kind 3). */
                            char fn_name[128];
                            snprintf(fn_name, sizeof(fn_name), "%s", c->lex.tokens[c->lex.token_pos].str_val);
                            c->lex.token_pos++;
                            zero_cc_emit_u64(&c->out.data_section, 0);
                            ZeroCCDataReloc *dr = &c->out.data_relocs[c->out.data_reloc_count++];
                            dr->data_patch_offset = voff;
                            dr->target_kind = 3; /* function symbol */
                            dr->rodata_offset = 0;
                            dr->target_data_offset = 0;
                            dr->target_global_idx = -1;
                            snprintf(dr->target_extern_name, sizeof(dr->target_extern_name), "%s", fn_name);
                        } else {
                            int64_t iv = zero_cc_eval_const_expr(c);
                            for (size_t b = 0; b < elem_w; b++)
                                zero_cc_emit_u8(&c->out.data_section, (uint8_t)((uint64_t)iv >> (8 * b)));
                        }
                    } else {
                        zero_cc_emit_u64(&c->out.data_section, 0);
                    }
                    /* Record the inferred bound in the registered type so
                     * `a[0]` etc. see the right element size/extent. */
                    if (pdecl_unsized && pdecl_arr_len > 0 && decl_type.tag == TYPE_ARRAY) {
                        decl_type.array_len = (size_t)pdecl_arr_len;
                        decl_type.size = (size_t)pdecl_arr_len * (decl_type.base ? decl_type.base->size : 8);
                    }
                    if (add_global_var(c, d.name, decl_type, voff, vsize, is_static, vinit) < 0) {
                        diag_report_error_at_token(c, "out of memory registering global variable");
                    }
                    if (c->opts.sanitize_address) {
                        for (size_t rzi = 0; rzi < 32; rzi++) zero_cc_emit_u8(&c->out.data_section, 0);
                    }
                    zero_cc_ast_arena_free(&darena);
                    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_COMMA) {
                        c->lex.token_pos++; /* next declarator with the same base type */
                        continue;
                    }
                    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
                    break;
                } while (1);
                if (!pdecl_handoff_fn) continue;
                /* Function handoff: fall through to the function parser. */
            }
            /* Expect identifier (skipped on function handoff); `true`/
             * `false` count as names for a function declaration (C: they
             * are identifiers unless <stdbool.h> is included). */
            /* C89 parenthesized declarator: `int (f) (int);` /
             * `int (f) (int x) { }` (sprintf-lib.c) - strip the redundant
             * outer parens before the declarator-position checks. */
            if (!pdecl_handoff_fn) zc_unparen_declarator(c);
            if (!pdecl_handoff_fn &&
                (c->lex.tokens[c->lex.token_pos].type == TK_IDENT ||
                 (c->lex.tokens[c->lex.token_pos].type == TK_TRUE &&
                  c->opts.std_dialect != ZC_STD_C23 && c->opts.std_dialect != ZC_STD_GNU23) ||
                 (c->lex.tokens[c->lex.token_pos].type == TK_FALSE &&
                  c->opts.std_dialect != ZC_STD_C23 && c->opts.std_dialect != ZC_STD_GNU23))) {
                /* Check if this is a function (followed by '(') or variable */
                if (c->lex.tokens[c->lex.token_pos + 1].type == TK_LPAREN) {
                    /* This is a function definition, back up to start and let function parser handle it */
                    c->lex.token_pos = global_start;
                } else if (gtype.is_func) {
                    /* C99 6.7: A declaration with a function-type typedef declares a function.
                     * e.g. `typedef void f(); f g;` declares function `g`. */
                    do {
                        char fn_name[128];
                        snprintf(fn_name, sizeof(fn_name), "%s", c->lex.tokens[c->lex.token_pos].str_val);
                        c->lex.token_pos++;
                        ZeroCCType ret_t = gtype;
                        ret_t.is_func = false;
                        if (!zero_cc_find_function(c, fn_name) && c->syms.function_count < ZERO_CC_MAX_FUNCTIONS) {
                            ZeroCCFunction *fn = &c->syms.functions[c->syms.function_count++];
                            snprintf(fn->name, sizeof(fn->name), "%s", fn_name);
                            fn->text_offset = 0;
                            fn->return_type = ret_t;
                            fn->returns_struct = (ret_t.tag == TYPE_STRUCT || ret_t.tag == TYPE_UNION ||
                                                  (ret_t.tag == TYPE_USER_0 && zero_cc_type_is_vector(&ret_t)));
                            fn->is_object = false;
                        }
                        TypeInfo *ret_ti = zero_cc_type_to_typeinfo(perm, ret_t);
                        TypeInfo *fn_ti = type_function(perm, ret_ti, NULL, 0, false);
                        scope_put_symbol(shared_ctx.current_scope, fn_name, SYMBOL_FUNC, fn_ti);
                        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_COMMA) {
                            c->lex.token_pos++;
                            continue;
                        }
                        break;
                    } while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_IDENT);
                    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
                    continue;
                } else {
                    /* This is a variable declaration (may declare several names: int a, b = 3;) */
                    if (gtype.tag == TYPE_VOID) {
                        diag_report_error_at_token(c, "variable declared with void type");
                        while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_SEMI) c->lex.token_pos++;
                        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
                        continue;
                    }
                    size_t elem_size = gtype.size > 0 ? gtype.size : 8;
                    size_t elem_align = gtype.align > 0 ? gtype.align : 8;
                    if (elem_align < 8) elem_align = 8;
                    do {
                        char var_name[128];
                        snprintf(var_name, sizeof(var_name), "%s", c->lex.tokens[c->lex.token_pos].str_val);
                        c->lex.token_pos++;

                        /* Optional array suffix: name[N] */
                        int64_t array_len = 1;
                        int64_t dims[8]; int dim_count = 0; /* per-dimension sizes (C99 6.7.9) */
                        bool array_unsized = false;
                        bool has_array_suffix = false;
                        bool is_char_array = (ptr_depth == 0 &&
                                              (gtype.tag == TYPE_INT8 || gtype.tag == TYPE_UINT8));
                        bool is_wchar_array = (ptr_depth == 0 &&
                                               (gtype.tag == TYPE_INT32 || gtype.tag == TYPE_UINT32));
                        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LBRACKET) {
                            has_array_suffix = true;
                            /* Multi-dimensional: T name[d1][d2]... (C99 6.7.9).
                             * An unsized dimension may be the FIRST one
                             * (`char ca[][4] = {{...},{...}}`, C99 6.7.5.3) -
                             * its bound is inferred from the initializer; do
                             * NOT stop parsing the remaining dimensions. */
                            while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LBRACKET) {
                                c->lex.token_pos++;
                                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RBRACKET) {
                                    /* Unsized: T name[] = { ... } (C99 6.7.9) - the
                                     * size is implied by the initializer. */
                                    c->lex.token_pos++;
                                    array_unsized = true;
                                    if (dim_count < 8) dims[dim_count++] = 0; /* patched after counting */
                                    continue;
                                }
                                int64_t dim = zero_cc_eval_const_expr(c);
                                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RBRACKET) c->lex.token_pos++;
                                if (dim < 0) dim = 0;
                                array_len *= dim;
                                if (dim_count < 8) dims[dim_count++] = dim;
                            }
                        }
                        /* GNU aligned(N) trailing the declarator:
                         * `unsigned char buf[N] __attribute__((aligned(16)));` */
                        {
                            size_t probe = 0;
                            while (zero_cc_parse_aligned_attr(c, &c->lex.token_pos, &probe)) {
                                if (probe > gtype.align) {
                                    gtype.align = probe;
                                    if (gtype.size < probe) gtype.size = probe;
                                    if ((gtype.size % probe) != 0) {
                                        gtype.size = (gtype.size + probe - 1) / probe * probe;
                                    }
                                }
                            }
                        }
                        /* GNU asm label: `int X2 asm ("x" "." "0") = 4;` -
                         * symbol-name specifier after the declarator.
                         * Accepted and ignored (storage keeps the C name). */
                        {
                            char gasm[64] = {0};
                            (void)zero_cc_parse_asm_label(c, gasm, sizeof(gasm));
                        }
                        if (array_unsized &&
                            c->lex.token_pos + 1 < c->lex.token_count &&
                            c->lex.tokens[c->lex.token_pos].type == TK_ASSIGN &&
                            c->lex.tokens[c->lex.token_pos + 1].type == TK_LBRACE) {
                            /* Count top-level elements of the brace list. A
                             * trailing comma (`{ a, b, }`) does not add an
                             * element - drop it from the count (c-torture
                             * strlen-5: `char ca[][4] = {{...}, {...}, };`
                             * inferred [3] instead of [2]). When the
                             * unsized bound is not the innermost one
                             * (`char ca[][4]`), top-level scalar elements
                             * fill the known inner dimensions, so divide by
                             * their product. */
                            size_t q = c->lex.token_pos + 2;
                            int64_t commas = 0;
                            int depth = 1;
                            bool empty = true;
                            bool trailing_comma = false;
                            bool top_level_baced = false;
                            while (q < c->lex.token_count && depth > 0) {
                                ZeroCCTokType qt = c->lex.tokens[q].type;
                                if (qt == TK_LBRACE) {
                                    if (depth == 1) {
                                        top_level_baced = true;
                                        trailing_comma = false; /* a new element follows */
                                    }
                                    depth++;
                                } else if (qt == TK_RBRACE) {
                                    depth--;
                                    if (depth == 0) break;
                                } else if (depth == 1) {
                                    empty = false;
                                    if (qt == TK_COMMA) {
                                        commas++;
                                        trailing_comma = true;
                                    } else {
                                        trailing_comma = false;
                                    }
                                }
                                q++;
                            }
                            if (commas > 0 && trailing_comma) commas--;
                            int64_t count = empty ? 1 : (commas + 1);
                            /* C99 6.7.8p12: a top-level `[N]` designator forces the
                             * inferred bound to at least N+1 (`int a[] = {[3] = 7}`
                             * is a 4-element array, not the 2 that element counting
                             * gives). A top-level designator names an element of the
                             * OUTERMOST dimension, so apply only when the unsized
                             * dimension is the first one; in `T a[2][] = {...}` it
                             * names a known outer row. */
                            if (dim_count > 0 && dims[0] == 0) {
                                int64_t dmax = zc_designator_max_index(c, c->lex.token_pos + 1);
                                if (dmax >= 0 && (size_t)(dmax + 1) > (size_t)count) count = dmax + 1;
                            }
                            if (!top_level_baced) {
                                /* Flat initializer: elements fill the known
                                 * (non-inferred) dimensions. */
                                int64_t known = 1;
                                for (int di = 0; di < dim_count; di++) {
                                    if (dims[di] > 0) known *= dims[di];
                                }
                                if (known > 1) count = (count + known - 1) / known;
                            }
                            /* If the inferred bound is not the innermost
                             * (`char ca[][4]`), top-level elements are rows:
                             * multiply back the known inner dimensions so
                             * `array_len * elem_size` covers the object. */
                            int64_t inner = 1;
                            bool seen_unsized = false;
                            for (int di = 0; di < dim_count; di++) {
                                if (dims[di] == 0) {
                                    seen_unsized = true;
                                    continue;
                                }
                                if (seen_unsized) inner *= dims[di];
                            }
                            array_len = count * inner;
                            /* Record the inferred bound in the dims slot so
                             * the per-dimension type rebuild below is right
                             * (the unsized slot currently holds 0). */
                            for (int di = 0; di < dim_count; di++) {
                                if (dims[di] == 0) dims[di] = count;
                            }
                        }
                        size_t size = (size_t)array_len * elem_size;

                        /* Align to alignment boundary */
                        size_t padding = (elem_align - (c->out.data_section.length % elem_align)) % elem_align;
                        for (size_t i = 0; i < padding; i++) {
                            zero_cc_emit_u8(&c->out.data_section, 0);
                        }
                        size_t var_offset = c->out.data_section.length;
                        bool has_initializer = false;

                        /* Write one scalar (int bits or IEEE float bits) of the
                         * given width into the data section. */
                        #define CV_WRITE_SCALAR(width, is_f, fval, ival) do { \
                            uint64_t _bits; \
                            if (is_f) { double _d = (fval); memcpy(&_bits, &_d, sizeof(_bits)); } \
                            else { _bits = (uint64_t)(ival); } \
                            zero_cc_emit_scalar_bytes(&c->out.data_section, (width), _bits); \
                        } while (0)

                        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_ASSIGN) {
                            c->lex.token_pos++; /* skip = */
                            has_initializer = true;
                            ZeroCCTokType it = c->lex.tokens[c->lex.token_pos].type;
                            bool outer_paren_init = false; /* `((T) x)` wrapper */
                            bool is_addr_of_clit = (it == TK_AMP);
                            size_t clit_lparen = is_addr_of_clit ? (c->lex.token_pos + 1) : c->lex.token_pos;
                            bool is_clit = false;
                            ZeroCCType clit_type = {0};
                            size_t clit_brace_pos = 0;
                            if (clit_lparen < c->lex.token_count && c->lex.tokens[clit_lparen].type == TK_LPAREN &&
                                clit_lparen + 1 < c->lex.token_count &&
                                zero_cc_tok_is_type_start(c, clit_lparen + 1)) {
                                size_t type_pos = clit_lparen + 1;
                                clit_type = zero_cc_parse_type_name_at_pos(c, &type_pos);
                                if (type_pos < c->lex.token_count && c->lex.tokens[type_pos].type == TK_RPAREN &&
                                    type_pos + 1 < c->lex.token_count && c->lex.tokens[type_pos + 1].type == TK_LBRACE) {
                                    is_clit = true;
                                    clit_brace_pos = type_pos + 1;
                                }
                            }

                            if (is_clit && !is_addr_of_clit && gtype.tag != TYPE_PTR && (gtype.tag == TYPE_STRUCT || gtype.tag == TYPE_UNION)) {
                                c->lex.token_pos = clit_brace_pos;
                                it = TK_LBRACE;
                            }
                            /* C99 6.7.2.3 complex scalar initializer:
                             * `__complex__ double ag = 1.0 + 1.0i;` -
                             * evaluate the constant expression as (re, im)
                             * and emit the two halves (real first).  Must
                             * precede the scalar float/integer branches,
                             * which would mis-evaluate the `1.0i` operand. */
                            if (gtype.is_complex && it != TK_LBRACE && it != TK_AMP) {
                                double cre = 0.0, cim = 0.0;
                                if (zero_cc_eval_const_expr_complex(c, &cre, &cim)) {
                                    uint64_t rbits, ibits;
                                    memcpy(&rbits, &cre, sizeof(rbits));
                                    memcpy(&ibits, &cim, sizeof(ibits));
                                    size_t half = 8;
                                    if (gtype.base && gtype.base->size == 4) {
                                        float fr = (float)cre, fi = (float)cim;
                                        memcpy(&rbits, &fr, 4);
                                        memcpy(&ibits, &fi, 4);
                                        half = 4;
                                    }
                                    zero_cc_emit_scalar_bytes(&c->out.data_section, half, rbits);
                                    zero_cc_emit_scalar_bytes(&c->out.data_section, half, ibits);
                                    for (size_t i = 2 * half; i < size; i++) {
                                        zero_cc_emit_u8(&c->out.data_section, 0);
                                    }
                                } else {
                                    for (size_t i = 0; i < size; i++) {
                                        zero_cc_emit_u8(&c->out.data_section, 0);
                                    }
                                }
                                has_initializer = true;
                                goto zc_ptr_init_done;
                            }
                            /* Sprint 65: cast-prefixed pointer initializer
                             * `static struct Ustr *s1 = ((struct Ustr *) "");` /
                             * `struct c *cptr = (void *)&val;` - drop the
                             * `(type)` prefix (optionally double-parenthesized)
                             * so the existing STRING / AMP / constant branches
                             * below apply (c-torture pr44038).
                             * POINTER TARGETS ONLY: for a scalar target the
                             * cast is a VALUE conversion (`(unsigned short)-4`
                             * = 0xFFFC, pr39240) and must reach the float/int
                             * constant evaluators intact. */
                            if (it == TK_LPAREN && !is_clit &&
                                (gtype.tag == TYPE_PTR || ptr_depth > 0) &&
                                c->lex.token_pos + 2 < c->lex.token_count) {
                                size_t tp = c->lex.token_pos + 1;
                                if (tp < c->lex.token_count && c->lex.tokens[tp].type == TK_LPAREN) {
                                    tp++;
                                    outer_paren_init = true; /* `((T) x)` */
                                }
                                if (tp < c->lex.token_count && zero_cc_tok_is_type_start(c, tp)) {
                                    zero_cc_parse_type_name_at_pos(c, &tp);
/* Declarator stars inside the cast: `(struct T *) x` */
                                    while (tp < c->lex.token_count && c->lex.tokens[tp].type == TK_STAR) tp++;
                                    while (tp < c->lex.token_count && c->lex.tokens[tp].type == TK_RPAREN) tp++;
                                    /* `(T *) &(expr) ...` is a constant pointer
                                     * expression - the paren-pointer branch
                                     * below evaluates it (cast included). */
                                    if (!(tp < c->lex.token_count &&
                                          c->lex.tokens[tp].type == TK_AMP &&
                                          tp + 1 < c->lex.token_count &&
                                          c->lex.tokens[tp + 1].type == TK_LPAREN)) {
                                        c->lex.token_pos = tp;
                                        it = (tp < c->lex.token_count) ? c->lex.tokens[tp].type : TK_EOF;
                                    }
                                }
                            }
                            if (it == TK_LPAREN && !is_clit &&
                                c->lex.token_pos + 1 < c->lex.token_count) {
                                /* Look at the first token inside the outer
                                 * paren (skipping one nested `(` for
                                 * `((T *) &(...))` forms). */
                                size_t ip = c->lex.token_pos + 1;
                                if (ip < c->lex.token_count && c->lex.tokens[ip].type == TK_LPAREN) ip++;
                                if (ip < c->lex.token_count &&
                                    (c->lex.tokens[ip].type == TK_AMP ||
                                     zero_cc_tok_is_type_start(c, ip))) {
                                /* `(&(x[...]) - 8)` / `(&"str"[1] - &"str"[0])` /
                                 * `((char *) &(...))` - constant pointer
                                 * expression (c-torture compile/20001116-1). */
                                ZCPAddr cpa;
                                int64_t cdiff = 0;
                                int pe_r = zc_try_paren_ptr_init(c, &cpa, &cdiff);
                                if (pe_r == 2) {
                                    int64_t iv = cdiff;
                                    if (elem_size <= 4) {
                                        int32_t iv32 = (int32_t)iv;
                                        for (int k = 0; k < 4; k++) zero_cc_emit_u8(&c->out.data_section, (uint8_t)((uint32_t)iv32 >> (8 * k)));
                                        for (size_t k = 4; k < elem_size; k++) zero_cc_emit_u8(&c->out.data_section, (iv32 < 0) ? 0xFF : 0);
                                    } else if (elem_size <= 8) {
                                        uint64_t uv = (uint64_t)iv;
                                        for (int k = 0; k < 8; k++) zero_cc_emit_u8(&c->out.data_section, (uint8_t)(uv >> (8 * k)));
                                    } else {
                                        for (int k = 0; k < (int)elem_size; k++) zero_cc_emit_u8(&c->out.data_section, 0);
                                    }
                                } else if (pe_r == 1) {
                                    zero_cc_emit_u64(&c->out.data_section, 0);
                                    if (c->out.data_reloc_count < ZERO_CC_MAX_DATA_RELOCS) {
                                        ZeroCCDataReloc *dr = &c->out.data_relocs[c->out.data_reloc_count++];
                                        dr->data_patch_offset = var_offset;
                                        if (cpa.kind == 0) {
                                            dr->target_kind = 0;
                                            dr->rodata_offset = cpa.ro_off;
                                            dr->target_data_offset = (size_t)cpa.off;
                                            dr->target_global_idx = -1;
                                        } else if (cpa.kind == 1) {
                                            dr->target_kind = 1;
                                            dr->rodata_offset = 0;
                                            dr->target_data_offset = (size_t)cpa.off;
                                            dr->target_global_idx = cpa.gidx;
                                        } else {
                                            dr->target_kind = 2;
                                            dr->target_data_offset = 0;
                                            dr->target_global_idx = -1;
                                            snprintf(dr->target_extern_name, sizeof(dr->target_extern_name), "%s", cpa.ext_name);
                                        }
                                    }
                                    size = 8;
                                }
                                /* Tokens consumed: jump straight to the
                                 * trailing-comma/semicolon handling so the
                                 * initializer cascade below does not re-emit. */
                                if (pe_r != 0) goto zc_ptr_init_done;
                                }
                            }
                            if (is_clit && (is_addr_of_clit || gtype.tag == TYPE_PTR)) {
                                /* Pointer initialized from compound literal: emit 8-byte pointer slot */
                                c->lex.token_pos = clit_brace_pos; /* at '{' */
                                zero_cc_emit_u64(&c->out.data_section, 0);
                                size = 8;
                                static int s_anon_clit_id = 0;
                                char anon_name[48];
                                snprintf(anon_name, sizeof(anon_name), "__clit_anon_%d", s_anon_clit_id++);

                                if (clit_type.tag == TYPE_STRUCT || clit_type.tag == TYPE_UNION) {
                                    size_t clit_sz = clit_type.size ? clit_type.size : 8;
                                    size_t clit_al = clit_type.align ? clit_type.align : 8;
                                    size_t clit_pad = (clit_al - (c->out.data_section.length % clit_al)) % clit_al;
                                    for (size_t p = 0; p < clit_pad; p++) zero_cc_emit_u8(&c->out.data_section, 0);
                                    size_t anon_offset = c->out.data_section.length;
                                    c->lex.token_pos++; /* skip '{' */
                                    uint8_t *abuf = calloc(clit_sz > 0 ? clit_sz : 1, 1);
                                    size_t next_m = 0;
                                    while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_RBRACE) {
                                        if (next_m >= clit_type.member_count) break;
                                        size_t m_off = clit_type.members[next_m].offset;
                                        size_t m_sz = clit_type.members[next_m].size ? clit_type.members[next_m].size : 8;
                                        bool m_flt = (clit_type.members[next_m].tag == TYPE_FLOAT || clit_type.members[next_m].tag == TYPE_DOUBLE);
                                        next_m++;
                                        if (m_flt) {
                                            double dv = zero_cc_eval_const_expr_float(c);
                                            uint64_t bits = 0;
                                            if (m_sz <= 4) { float fv = (float)dv; memcpy(&bits, &fv, 4); }
                                            else { memcpy(&bits, &dv, 8); }
                                            for (size_t b = 0; b < m_sz && m_off + b < clit_sz; b++) abuf[m_off + b] = (uint8_t)(bits >> (8 * b));
                                        } else {
                                            int64_t iv = zero_cc_eval_const_expr(c);
                                            for (size_t b = 0; b < m_sz && m_off + b < clit_sz; b++) abuf[m_off + b] = (uint8_t)((uint64_t)iv >> (8 * b));
                                        }
                                        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_COMMA) c->lex.token_pos++;
                                    }
                                    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RBRACE) c->lex.token_pos++;
                                    if (abuf) {
                                        zero_cc_buf_put_bytes(&c->out.data_section, abuf, clit_sz);
                                        free(abuf);
                                    }
                                    int anon_idx = add_global_var(c, anon_name, clit_type, anon_offset, clit_sz, true, true);
                                    if (c->out.data_reloc_count < ZERO_CC_MAX_DATA_RELOCS) {
                                        ZeroCCDataReloc *dr = &c->out.data_relocs[c->out.data_reloc_count++];
                                        dr->data_patch_offset = var_offset;
                                        dr->target_kind = 1;
                                        dr->target_data_offset = anon_offset;
                                        dr->target_global_idx = anon_idx;
                                    }
                                } else {
                                    /* Array compound literal */
                                    if (clit_type.tag != TYPE_ARRAY) {
                                        clit_type = zero_cc_type_array(&clit_type, 0);
                                    }
                                    size_t clit_elem_sz = (clit_type.base && clit_type.base->size > 0) ? clit_type.base->size : 4;
                                    size_t clit_elem_al = (clit_type.base && clit_type.base->align > 0) ? clit_type.base->align : 4;
                                    if (clit_type.array_len == 0) {
                                        size_t cur = c->lex.token_pos + 1;
                                        int depth = 1;
                                        size_t count = 0;
                                        while (cur < c->lex.token_count && depth > 0) {
                                            if (c->lex.tokens[cur].type == TK_LBRACE) depth++;
                                            else if (c->lex.tokens[cur].type == TK_RBRACE) depth--;
                                            else if (c->lex.tokens[cur].type == TK_COMMA && depth == 1) count++;
                                            else if (depth == 1 && count == 0 && c->lex.tokens[cur].type != TK_COMMA) count = 1;
                                            cur++;
                                        }
                                        if (count == 0) count = 1;
                                        clit_type.array_len = count;
                                    }
                                    size_t clit_sz = clit_type.array_len * clit_elem_sz;
                                    clit_type.size = clit_sz;
                                    clit_type.align = clit_elem_al;
                                    size_t clit_pad = (clit_elem_al - (c->out.data_section.length % clit_elem_al)) % clit_elem_al;
                                    for (size_t p = 0; p < clit_pad; p++) zero_cc_emit_u8(&c->out.data_section, 0);
                                    size_t anon_offset = c->out.data_section.length;
                                    c->lex.token_pos++; /* skip '{' */
                                    uint8_t *abuf = calloc(clit_sz > 0 ? clit_sz : 1, 1);
                                    size_t a_off = 0;
                                    bool clit_is_flt = clit_type.base && (clit_type.base->tag == TYPE_FLOAT || clit_type.base->tag == TYPE_DOUBLE);
                                    bool clit_is_ptr = clit_type.base && (clit_type.base->tag == TYPE_PTR);
                                    while (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type != TK_RBRACE) {
                                        if (c->lex.tokens[c->lex.token_pos].type == TK_STRING && clit_is_ptr) {
                                            const char *sv = c->lex.tokens[c->lex.token_pos].allocated_str ?
                                                c->lex.tokens[c->lex.token_pos].allocated_str : c->lex.tokens[c->lex.token_pos].str_val;
                                            size_t ro_off = c->out.rodata_section.length;
                                            zero_cc_buf_put_bytes(&c->out.rodata_section, sv, zero_cc_token_str_len(&c->lex.tokens[c->lex.token_pos]) + 1);
                                            c->lex.token_pos++;
                                            if (c->out.data_reloc_count < ZERO_CC_MAX_DATA_RELOCS) {
                                                ZeroCCDataReloc *dr = &c->out.data_relocs[c->out.data_reloc_count++];
                                                dr->data_patch_offset = anon_offset + a_off;
                                                dr->target_kind = 0;
                                                dr->rodata_offset = ro_off;
                                                dr->target_data_offset = 0;
                                                dr->target_global_idx = -1;
                                            }
                                        } else if (clit_is_flt) {
                                            double dv = zero_cc_eval_const_expr_float(c);
                                            uint64_t bits = 0;
                                            if (clit_elem_sz <= 4) { float fv = (float)dv; memcpy(&bits, &fv, 4); }
                                            else { memcpy(&bits, &dv, 8); }
                                            for (size_t b = 0; b < clit_elem_sz && a_off + b < clit_sz; b++) abuf[a_off + b] = (uint8_t)(bits >> (8 * b));
                                        } else {
                                            int64_t iv = zero_cc_eval_const_expr(c);
                                            for (size_t b = 0; b < clit_elem_sz && a_off + b < clit_sz; b++) abuf[a_off + b] = (uint8_t)((uint64_t)iv >> (8 * b));
                                        }
                                        a_off += clit_elem_sz;
                                        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_COMMA) c->lex.token_pos++;
                                    }
                                    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RBRACE) c->lex.token_pos++;
                                    if (abuf) {
                                        zero_cc_buf_put_bytes(&c->out.data_section, abuf, clit_sz);
                                        free(abuf);
                                    }
                                    int anon_idx = add_global_var(c, anon_name, clit_type, anon_offset, clit_sz, true, true);
                                    if (c->out.data_reloc_count < ZERO_CC_MAX_DATA_RELOCS) {
                                        ZeroCCDataReloc *dr = &c->out.data_relocs[c->out.data_reloc_count++];
                                        dr->data_patch_offset = var_offset;
                                        dr->target_kind = 1;
                                        dr->target_data_offset = anon_offset;
                                        dr->target_global_idx = anon_idx;
                                    }
                                }
                            } else if (it == TK_STRING && !has_array_suffix) {
                                /* Pointer to string: store rodata address via data reloc */
                                const char *sv = c->lex.tokens[c->lex.token_pos].allocated_str ?
                                    c->lex.tokens[c->lex.token_pos].allocated_str : c->lex.tokens[c->lex.token_pos].str_val;
                                size_t ro_off = c->out.rodata_section.length;
                                zero_cc_buf_put_bytes(&c->out.rodata_section, sv, zero_cc_token_str_len(&c->lex.tokens[c->lex.token_pos]) + 1);
                                c->lex.token_pos++;
                                zero_cc_emit_u64(&c->out.data_section, 0);
                                if (c->out.data_reloc_count < ZERO_CC_MAX_DATA_RELOCS) {
                                    ZeroCCDataReloc *dr = &c->out.data_relocs[c->out.data_reloc_count++];
                                    dr->data_patch_offset = var_offset;
                                    dr->target_kind = 0; /* .rodata target */
                                    dr->rodata_offset = ro_off;
                                    dr->target_data_offset = 0;
                                    dr->target_global_idx = -1;
                                }
                                size = 8;
                            } else if (it == TK_LBRACE) {
                                /* Aggregate initializer { ... } (arrays & structs,
                                 * positional, designated, nested sub-aggregates,
                                 * [i..j] ranges, elided braces): recursive walker
                                 * (Sprint 44) with the shared designator engine. */
                                /* C99 6.7.2.1p3: a trailing flexible-array
                                 * member is initialized past the struct's fixed
                                 * size - grow the object (and buffer) to cover
                                 * the FAM data run. */
                                size_t fam_extra = has_array_suffix ? 0 :
                                    zc_measure_fam_init_bytes(c, &gtype);
                                if (fam_extra > 0) size += fam_extra;
                                for (size_t i = 0; i < size; i++) zero_cc_emit_u8(&c->out.data_section, 0);
                                uint8_t *vbuf = calloc(size > 0 ? size : 1, 1);
                                if (vbuf) {
                                    ZeroCCType init_type = gtype;
                                    /* lv[] lives for the whole block: the walker
                                     * reads init_type.base (and base->base), and
                                     * those pointers index into this stack array
                                     * (a narrower scope made the reads
                                     * stack-use-after-scope - sqlite3.c globals). */
                                    ZeroCCType lv[8];
                                    if (has_array_suffix) {
                                        lv[0] = gtype;
                                        size_t nd = (dim_count < 1) ? 1 : (size_t)dim_count;
                                        if (nd > 7) nd = 7;
                                        for (size_t k = 1; k <= nd; k++) {
                                            lv[k].tag = TYPE_ARRAY;
                                            lv[k].base = &lv[k - 1];
                                            lv[k].array_len = (size_t)dims[nd - k];
                                            lv[k].size = lv[k - 1].size * (size_t)dims[nd - k];
                                            lv[k].align = lv[k - 1].align;
                                        }
                                        init_type = lv[nd];
                                        if (nd == 1) {
                                            init_type.array_len = (size_t)array_len;
                                            init_type.size = size;
                                            init_type.align = elem_align;
                                        }
                                    }
                                    size_t top_cursor = 0;
                                    zero_cc_emit_brace_init_global(c, init_type, vbuf, 0,
                                                                   size, var_offset,
                                                                   &top_cursor,
                                                                   has_array_suffix ? 0 : fam_extra);
                                    memcpy((uint8_t *)c->out.data_section.data + var_offset, vbuf, size);
                                } else {
                                    /* Allocation failed: zero-fill and skip to } */
                                    while (c->lex.token_pos < c->lex.token_count &&
                                           c->lex.tokens[c->lex.token_pos].type != TK_RBRACE) c->lex.token_pos++;
                                    if (c->lex.token_pos < c->lex.token_count) c->lex.token_pos++;
                                }
                                free(vbuf);
                            } else if (it == TK_STRING && (is_char_array || (is_wchar_array && c->lex.tokens[c->lex.token_pos].is_wide))) {
                                /* char / wchar_t array directly initialized from a string literal
                                 * (truncated to fit, NUL-terminated when there is room).
                                 * Also handles size inference for `char g[] = "..."` or `wchar_t g[] = L"..."`. */
                                bool tok_wide = c->lex.tokens[c->lex.token_pos].is_wide;
                                size_t term_sz = tok_wide ? 4 : 1;
                                const char *sv = c->lex.tokens[c->lex.token_pos].allocated_str ?
                                    c->lex.tokens[c->lex.token_pos].allocated_str : c->lex.tokens[c->lex.token_pos].str_val;
                                size_t sl = zero_cc_token_str_len(&c->lex.tokens[c->lex.token_pos]);
                                c->lex.token_pos++;
                                /* C11 6.7.9p13: a fixed-size char array smaller than the
                                 * string is truncated (excess chars + the NUL) - warn
                                 * like GCC's "initializer-string ... is too long". */
                                if (!array_unsized && sl + term_sz > size) {
                                    diag_report_warning_at_token(c,
                                        "initializer-string for array of %s is too long",
                                        tok_wide ? "wchar_t" : (gtype.tag == TYPE_UINT8 ? "unsigned char" : "char"));
                                }
                                size_t total = size;
                                if (array_unsized || (array_len == 1 && sl + term_sz > size)) total = sl + term_sz;
                                size_t copy = sl < total ? sl : total;
                                zero_cc_buf_put_bytes(&c->out.data_section, sv, copy);
                                for (size_t i = copy; i < total; i++) {
                                    zero_cc_emit_u8(&c->out.data_section, 0);
                                }
                                size = total;
                                if (elem_size > 0 && total / elem_size != (size_t)array_len) array_len = (int64_t)(total / elem_size);
                            } else if (it == TK_AMP) {
                                /* Sprint 65: full constant pointer-expression
                                 * evaluator (casts, subscripts, +/-, pointer
                                 * differences) - handles what the simpler
                                 * branches below cannot. */
                                {
                                    ZCPAddr cpa;
                                    int64_t cdiff = 0;
                                    int cpe_r = zc_eval_const_ptr_expr(c, &cpa, &cdiff);
                                    if (cpe_r == 2) {
                                        /* pointer difference -> integer constant */
                                        int64_t iv = cdiff;
                                        if (elem_size <= 4) {
                                            int32_t iv32 = (int32_t)iv;
                                            for (int k = 0; k < 4; k++) zero_cc_emit_u8(&c->out.data_section, (uint8_t)((uint32_t)iv32 >> (8 * k)));
                                            for (size_t k = 4; k < elem_size; k++) zero_cc_emit_u8(&c->out.data_section, (iv32 < 0) ? 0xFF : 0);
                                        } else if (elem_size <= 8) {
                                            uint64_t uv = (uint64_t)iv;
                                            for (int k = 0; k < 8; k++) zero_cc_emit_u8(&c->out.data_section, (uint8_t)(uv >> (8 * k)));
                                        } else {
                                            for (int k = 0; k < (int)elem_size; k++) zero_cc_emit_u8(&c->out.data_section, 0);
                                        }
                                    } else if (cpe_r == 1) {
                                        zero_cc_emit_u64(&c->out.data_section, 0);
                                        if (c->out.data_reloc_count < ZERO_CC_MAX_DATA_RELOCS) {
                                            ZeroCCDataReloc *dr = &c->out.data_relocs[c->out.data_reloc_count++];
                                            dr->data_patch_offset = var_offset;
                                            if (cpa.kind == 0) {
                                                dr->target_kind = 0;
                                                dr->rodata_offset = cpa.ro_off;
                                                dr->target_data_offset = (size_t)cpa.off;
                                                dr->target_global_idx = -1;
                                            } else if (cpa.kind == 1) {
                                                dr->target_kind = 1;
                                                dr->rodata_offset = 0;
                                                dr->target_data_offset = (size_t)cpa.off;
                                                dr->target_global_idx = cpa.gidx;
                                            } else {
                                                dr->target_kind = 2;
                                                dr->target_data_offset = 0;
                                                dr->target_global_idx = -1;
                                                snprintf(dr->target_extern_name, sizeof(dr->target_extern_name), "%s", cpa.ext_name);
                                            }
                                        }
                                        size = 8;
                                    }
                                }
                                if (size != 8 || c->lex.token_pos >= c->lex.token_count ||
                                    (c->lex.tokens[c->lex.token_pos].type != TK_SEMI &&
                                     c->lex.tokens[c->lex.token_pos].type != TK_COMMA)) {
                                /* Address-of a previously declared global:
                                 * `int *p = &x;` -> 8-byte pointer patched
                                 * at link/patch time to x's data address.
                                 * Also constant address expressions:
                                 * `int *p = (int *) &((arr + 1)->member);`
                                 * (c-torture execute/const-addr-expr-1). */
                                c->lex.token_pos++; /* & */
                                if (c->lex.token_pos < c->lex.token_count &&
                                    c->lex.tokens[c->lex.token_pos].type == TK_LPAREN) {
                                    /* `&((BASE + N)->member)` - constant
                                     * address expression.  Walk: skip '('s,
                                     * base global ident, optional `+ N`,
                                     * one `->`/`.` member step, closing ')'s. */
                                    size_t r = c->lex.token_pos;
                                    bool addr_ok = false;
                                    int64_t extra_off = 0;
                                    char ref_name[128];
                                    ref_name[0] = '\0';
                                    if (r < c->lex.token_count && c->lex.tokens[r].type == TK_LPAREN) {
                                        /* Paren groups are transparent in the scan
                                         * below, so `((B + N)->m)` / `(B + (N))`
                                         * reduce to base [+ N] [-> m].  Track the
                                         * open-paren depth: the expression ends at
                                         * the ')' that balances the outer one. */
                                        int open_depth = 0;
                                        while (r < c->lex.token_count && c->lex.tokens[r].type == TK_LPAREN) {
                                            open_depth++;
                                            r++;
                                        }
                                        if (r < c->lex.token_count && c->lex.tokens[r].type == TK_IDENT) {
                                            snprintf(ref_name, sizeof(ref_name), "%s", c->lex.tokens[r].str_val);
                                            r++;
                                            ZeroCCGlobalVar *pgv2 = find_global_var(c, ref_name);
                                            size_t elem_sz = 8;
                                            if (pgv2) {
                                                if (pgv2->type.tag == TYPE_ARRAY && pgv2->type.base &&
                                                    pgv2->type.base->size > 0)
                                                    elem_sz = pgv2->type.base->size;
                                                else if (pgv2->type.tag == TYPE_PTR && pgv2->type.base &&
                                                             pgv2->type.base->size > 0)
                                                    elem_sz = pgv2->type.base->size;
                                                else if (pgv2->size > 0) elem_sz = pgv2->size;
                                            }
                                            addr_ok = true;
                                            int depth = open_depth;
                                            while (addr_ok && r < c->lex.token_count) {
                                                ZeroCCTokType rt = c->lex.tokens[r].type;
                                                if (rt == TK_LPAREN) { depth++; r++; }
                                                else if (rt == TK_RPAREN) {
                                                    depth--;
                                                    r++;
                                                    if (depth <= 0) break; /* expression end */
                                                }
                                                else if (rt == TK_PLUS || rt == TK_MINUS) {
                                                    bool neg = (rt == TK_MINUS);
                                                    r++;
                                                    while (r < c->lex.token_count && c->lex.tokens[r].type == TK_LPAREN) r++;
                                                    if (r >= c->lex.token_count || c->lex.tokens[r].type != TK_NUM) { addr_ok = false; break; }
                                                    int64_t n = (int64_t)c->lex.tokens[r].num_val;
                                                    if (neg) n = -n;
                                                    extra_off += n * (int64_t)elem_sz;
                                                    r++;
                                                }
                                                else if (rt == TK_LBRACKET) {
                                                    /* `&arr[i]` - element offset, then
                                                     * decay to the element type. */
                                                    r++;
                                                    int64_t n = 0;
                                                    if (r < c->lex.token_count && c->lex.tokens[r].type == TK_NUM) {
                                                        n = (int64_t)c->lex.tokens[r].num_val;
                                                        r++;
                                                    }
                                                    if (r < c->lex.token_count && c->lex.tokens[r].type == TK_RBRACKET) r++;
                                                    extra_off += n * (int64_t)elem_sz;
                                                    ZeroCCGlobalVar *sgv = find_global_var(c, ref_name);
                                                    if (sgv && sgv->type.tag == TYPE_ARRAY && sgv->type.base) {
                                                        /* decay: later +/- steps scale by
                                                         * the element size (rare; best-effort) */
                                                        elem_sz = sgv->type.base->size > 0 ? sgv->type.base->size : elem_sz;
                                                    }
                                                }
                                                else if (rt == TK_ARROW || rt == TK_DOT) {
                                                    bool arrow = (rt == TK_ARROW);
                                                    r++;
                                                    while (r < c->lex.token_count && c->lex.tokens[r].type == TK_LPAREN) r++;
                                                    if (r >= c->lex.token_count || c->lex.tokens[r].type != TK_IDENT) { addr_ok = false; break; }
                                                    const char *mname = c->lex.tokens[r].str_val;
                                                    r++;
                                                    ZeroCCGlobalVar *mgv = find_global_var(c, ref_name);
                                                    if (!mgv) { addr_ok = false; break; }
                                                    ZeroCCType mt = mgv->type;
                                                    if (arrow) {
                                                        /* `arr->m` / `p->m`: decay an array or
                                                         * deref a pointer to the struct. */
                                                        if (mt.tag == TYPE_ARRAY) {
                                                            if (!mt.base) { addr_ok = false; break; }
                                                            mt = *mt.base;
                                                        } else if (mt.tag == TYPE_PTR) {
                                                            if (!mt.base) { addr_ok = false; break; }
                                                            mt = *mt.base;
                                                        } else { addr_ok = false; break; }
                                                    }
                                                    if (mt.tag != TYPE_STRUCT && mt.tag != TYPE_UNION) { addr_ok = false; break; }
                                                    bool found_m = false;
                                                    for (size_t mi = 0; mi < mt.member_count; mi++) {
                                                        if (strcmp(mt.members[mi].name, mname) == 0) {
                                                            extra_off += (int64_t)mt.members[mi].offset;
                                                            found_m = true;
                                                            break;
                                                        }
                                                    }
                                                    if (!found_m) addr_ok = false;
                                                }
                                                else { addr_ok = false; break; }
                                            }
                                        }
                                    }
                                    if (addr_ok) {
                                        c->lex.token_pos = r;
                                        ZeroCCGlobalVar *ref_gv2 = find_global_var(c, ref_name);
                                        int ref_idx2 = ref_gv2 ? (int)(ref_gv2 - c->syms.global_vars) : -1;
                                        zero_cc_emit_u64(&c->out.data_section, 0);
                                        if (ref_idx2 >= 0 && c->out.data_reloc_count < ZERO_CC_MAX_DATA_RELOCS) {
                                            ZeroCCDataReloc *dr = &c->out.data_relocs[c->out.data_reloc_count++];
                                            dr->data_patch_offset = var_offset;
                                            dr->rodata_offset = 0;
                                            dr->target_kind = 1; /* .data global target */
                                            dr->target_data_offset = ref_gv2->data_offset + (size_t)extra_off;
                                            dr->target_global_idx = ref_idx2;
                                        }
                                        size = 8;
                                    } else {
                                        while (c->lex.token_pos < c->lex.token_count &&
                                               c->lex.tokens[c->lex.token_pos].type != TK_SEMI) c->lex.token_pos++;
                                        for (size_t i = 0; i < size; i++) zero_cc_emit_u8(&c->out.data_section, 0);
                                    }
                                } else if (c->lex.token_pos < c->lex.token_count &&
                                           c->lex.tokens[c->lex.token_pos].type == TK_STRING) {
                                    /* `&"lit"[N]` (c-torture compile/20001116-1):
                                     * address of the Nth byte of a string
                                     * literal - rodata reloc + N. */
                                    const char *sv = c->lex.tokens[c->lex.token_pos].allocated_str ?
                                        c->lex.tokens[c->lex.token_pos].allocated_str : c->lex.tokens[c->lex.token_pos].str_val;
                                    size_t ro_off = c->out.rodata_section.length;
                                    zero_cc_buf_put_bytes(&c->out.rodata_section, sv,
                                                          zero_cc_token_str_len(&c->lex.tokens[c->lex.token_pos]) + 1);
                                    c->lex.token_pos++;
                                    int64_t str_off = 0;
                                    if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_LBRACKET) {
                                        c->lex.token_pos++;
                                        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_NUM) {
                                            str_off = (int64_t)c->lex.tokens[c->lex.token_pos].num_val;
                                            c->lex.token_pos++;
                                        }
                                        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RBRACKET) c->lex.token_pos++;
                                    }
                                    zero_cc_emit_u64(&c->out.data_section, 0);
                                    if (c->out.data_reloc_count < ZERO_CC_MAX_DATA_RELOCS) {
                                        ZeroCCDataReloc *dr = &c->out.data_relocs[c->out.data_reloc_count++];
                                        dr->data_patch_offset = var_offset;
                                        dr->target_kind = 0; /* .rodata target */
                                        dr->rodata_offset = ro_off;
                                        dr->target_data_offset = (size_t)str_off;
                                        dr->target_global_idx = -1;
                                    }
                                    size = 8;
                                } else if (c->lex.token_pos < c->lex.token_count &&
                                           c->lex.tokens[c->lex.token_pos].type == TK_IDENT) {
                                    char ref_name[128];
                                    snprintf(ref_name, sizeof(ref_name), "%s", c->lex.tokens[c->lex.token_pos].str_val);
                                    c->lex.token_pos++;
                                    /* `&arr[0]` (c-torture compile/pr43679):
                                     * element offset; emit base + N*elem_sz. */
                                    int64_t arr_sub_off = 0;
                                    if (c->lex.token_pos < c->lex.token_count &&
                                        c->lex.tokens[c->lex.token_pos].type == TK_LBRACKET) {
                                        ZeroCCGlobalVar *sgv0 = find_global_var(c, ref_name);
                                        ZeroCCType stt = sgv0 ? sgv0->type : zero_cc_type_int();
                                        int64_t esz = (stt.tag == TYPE_ARRAY && stt.base) ?
                                            stt.base->size : stt.size;
                                        c->lex.token_pos++;
                                        int64_t n = 0;
                                        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_NUM) {
                                            n = (int64_t)c->lex.tokens[c->lex.token_pos].num_val;
                                            c->lex.token_pos++;
                                        }
                                        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_RBRACKET) c->lex.token_pos++;
                                        arr_sub_off = n * (esz > 0 ? esz : 8);
                                    }
                                    ZeroCCGlobalVar *ref_gv = find_global_var(c, ref_name);
                                    int ref_idx = ref_gv ? (int)(ref_gv - c->syms.global_vars) : -1;
                                    ZeroCCFunction *ref_fn = NULL;
                                    if (ref_idx < 0) {
                                        /* Cross-TU: the referenced global is only
                                         * declared extern in this TU (registered in
                                         * the function table with is_external=true).
                                         * Emit a by-name (kind-2) data reloc: AOT
                                         * turns it into a .rela..data against the
                                         * UND symbol; the JIT resolves it against
                                         * the merged registry at patch time. */
                                        for (size_t fi = 0; fi < c->syms.function_count; fi++) {
                                            if (c->syms.functions[fi].is_external &&
                                                strcmp(c->syms.functions[fi].name, ref_name) == 0) {
                                                ref_fn = &c->syms.functions[fi];
                                                break;
                                            }
                                        }
                                    }
                                    zero_cc_emit_u64(&c->out.data_section, 0);
                                    if (c->out.data_reloc_count < ZERO_CC_MAX_DATA_RELOCS) {
                                        ZeroCCDataReloc *dr = &c->out.data_relocs[c->out.data_reloc_count++];
                                        dr->data_patch_offset = var_offset;
                                        dr->rodata_offset = 0;
                                        if (ref_idx >= 0) {
                                            dr->target_kind = 1; /* .data global target */
                                            dr->target_data_offset = ref_gv->data_offset + (size_t)arr_sub_off;
                                            dr->target_global_idx = ref_idx;
                                        } else if (ref_fn) {
                                            dr->target_kind = 2; /* extern object by name */
                                            dr->target_data_offset = 0;
                                            dr->target_global_idx = -1;
                                            snprintf(dr->target_extern_name,
                                                     sizeof(dr->target_extern_name),
                                                     "%s", ref_name);
                                        } else {
                                            /* Unresolvable reference: plain zero, no
                                             * reloc (pre-existing behavior). */
                                            c->out.data_reloc_count--;
                                        }
                                    }
                                    size = 8;
                                } else {
                                while (c->lex.token_pos < c->lex.token_count &&
                                       c->lex.tokens[c->lex.token_pos].type != TK_SEMI) c->lex.token_pos++;
                                for (size_t i = 0; i < size; i++) zero_cc_emit_u8(&c->out.data_section, 0);
                                }
                            }
                            } else if (it == TK_IDENT && !has_array_suffix &&
                                       (gtype.tag == TYPE_PTR || ptr_depth > 0) &&
                                       !(c->lex.token_pos + 1 < c->lex.token_count &&
                                         c->lex.tokens[c->lex.token_pos + 1].type == TK_LPAREN)) {
                                /* Bare global reference as a pointer
                                 * initializer: `int *p = arr;` (an array
                                 * decays to its address) or `int **q = f;`
                                 * (a function designator decays).
                                 * (c-torture execute/longlong, execute/
                                 * builtin-prefetch-2/5). */
                                char ref_name[128];
                                snprintf(ref_name, sizeof(ref_name), "%s", c->lex.tokens[c->lex.token_pos].str_val);
                                c->lex.token_pos++;
                                ZeroCCGlobalVar *ref_gv = find_global_var(c, ref_name);
                                int ref_idx = ref_gv ? (int)(ref_gv - c->syms.global_vars) : -1;
                                ZeroCCFunction *ref_fn = NULL;
                                if (ref_idx < 0) {
                                    for (size_t fi = 0; fi < c->syms.function_count; fi++) {
                                        if (strcmp(c->syms.functions[fi].name, ref_name) == 0) {
                                            ref_fn = &c->syms.functions[fi];
                                            break;
                                        }
                                    }
                                }
                                /* Pointer arithmetic on the base address:
                                 * `char *q = p + 4;` (memmove-2.c). Scale by
                                 * the array element / pointee size. */
                                int64_t ptr_arith_off = -1; /* < 0: none */
                                if (ref_gv && c->lex.token_pos < c->lex.token_count &&
                                    (c->lex.tokens[c->lex.token_pos].type == TK_PLUS ||
                                     c->lex.tokens[c->lex.token_pos].type == TK_MINUS)) {
                                    bool neg = (c->lex.tokens[c->lex.token_pos].type == TK_MINUS);
                                    c->lex.token_pos++;
                                    int64_t n = zero_cc_eval_const_expr(c);
                                    int64_t esz = 1;
                                    ZeroCCType tt = ref_gv->type;
                                    if (tt.tag == TYPE_ARRAY && tt.base && tt.base->size > 0)
                                        esz = (int64_t)tt.base->size;
                                    else if (tt.tag == TYPE_PTR && tt.base && tt.base->size > 0)
                                        esz = (int64_t)tt.base->size;
                                    ptr_arith_off = (neg ? -n : n) * esz;
                                }
                                zero_cc_emit_u64(&c->out.data_section, 0);
                                if (ref_idx >= 0 || ref_fn) {
                                    if (c->out.data_reloc_count < ZERO_CC_MAX_DATA_RELOCS) {
                                        ZeroCCDataReloc *dr = &c->out.data_relocs[c->out.data_reloc_count++];
                                        dr->data_patch_offset = var_offset;
                                        dr->rodata_offset = 0;
                                        dr->target_global_idx = -1;
                                        if (ref_idx >= 0) {
                                            dr->target_kind = 1; /* .data global */
                                            /* (size_t)-1 = "the target
                                             * global's own storage base"
                                             * (resolved to the final
                                             * data_offset at patch time -
                                             * the target's offset may not
                                             * be final yet, and 0 would
                                             * mean "byte 0 of .data").  A
                                             * `+ N` offset is added to the
                                             * parse-time base; the patcher
                                             * re-subtracts the final base. */
                                            dr->target_data_offset = (ptr_arith_off < 0) ? (size_t)-1 :
                                                (size_t)((uint64_t)ref_gv->data_offset + (uint64_t)ptr_arith_off);
                                            dr->target_global_idx = ref_idx;
                                        } else {
                                            dr->target_kind = 3; /* function symbol */
                                            snprintf(dr->target_extern_name,
                                                     sizeof(dr->target_extern_name),
                                                     "%s", ref_name);
                                        }
                                    }
                                }
                                size = 8;
                            } else if (it == TK_FLOAT || (gtype.is_half && elem_size == 2) ||
                                       (gtype.is_bf16 && elem_size == 2) ||
                                       (elem_size == 4 && gtype.tag == TYPE_FLOAT) ||
                                       (elem_size == 8 && gtype.tag == TYPE_DOUBLE) ||
                                       ((gtype.is_long_double || gtype.is_float128) && (it == TK_NUM || it == TK_FLOAT)) ||
                                       (gtype.is_float128 && (it == TK_LPAREN || it == TK_IDENT)) ||
                                       (gtype.is_decimal && (it == TK_NUM || it == TK_FLOAT || it == TK_LPAREN || it == TK_IDENT)) ||
                                       ((it == TK_PLUS || it == TK_MINUS) &&
                                        (gtype.tag == TYPE_FLOAT || gtype.tag == TYPE_DOUBLE || gtype.is_long_double || gtype.is_float128 || gtype.is_decimal))) {
                                /* Float/double scalar initializer: emit IEEE-754 bits.
                                 * For a 4-byte float, convert to float first so the
                                 * stored bits are the float pattern (not the low
                                 * 32 bits of the double, which are often zero). */
                                if (gtype.is_decimal && c->tgt.isa == ISA_X86_64) {
                                    /* C23 decimal global: emit the exact
                                     * BID pattern from the typed decimal
                                     * constant folder (literals and
                                     * arithmetic alike); shapes the
                                     * folder rejects fall back to the
                                     * evaluated double value, converted
                                     * exactly. */
                                    int dw = gtype.size == 16 ? 128 : gtype.size == 8 ? 64 : 32;
                                    uint64_t dlo = 0, dhi = 0;
                                    int dr = zc_dec_const_bits(c, dw, &dlo, &dhi);
                                    if (!dr) {
                                        double dvq = zero_cc_eval_const_expr_float(c);
                                        zc_dec_bits_from_double(dw, dvq, &dlo, &dhi);
                                    }
                                    size_t nb = dw == 32 ? 4 : dw == 64 ? 8 : 16;
                                    for (size_t i = 0; i < nb; i++) {
                                        uint64_t w = i < 8 ? dlo : dhi;
                                        zero_cc_emit_u8(&c->out.data_section, (uint8_t)(w >> (8 * (i & 7))));
                                    }
                                    for (size_t i = elem_size; i < size; i++) {
                                        zero_cc_emit_u8(&c->out.data_section, 0);
                                    }
                                } else if (gtype.is_float128 && c->tgt.isa == ISA_X86_64) {
                                    /* __float128 global (quad model): emit the
                                     * exact binary128 pattern from the typed
                                     * constant folder (literals and arithmetic
                                     * alike); shapes the folder rejects fall
                                     * back to the evaluated double value,
                                     * extended exactly. */
                                    uint64_t qlo = 0, qhi = 0;
                                    int qr = zc_quad_const_bits(c, &qlo, &qhi);
                                    if (!qr) {
                                        double dvq = zero_cc_eval_const_expr_float(c);
                                        zc_quad_from_double(dvq, &qlo, &qhi);
                                    }
                                    for (int i = 0; i < 8; i++) zero_cc_emit_u8(&c->out.data_section, (uint8_t)(qlo >> (8 * i)));
                                    for (int i = 0; i < 8; i++) zero_cc_emit_u8(&c->out.data_section, (uint8_t)(qhi >> (8 * i)));
                                    for (size_t i = elem_size; i < size; i++) {
                                        zero_cc_emit_u8(&c->out.data_section, 0);
                                    }
                                } else {
                                double dv = zero_cc_eval_const_expr_float(c);
                                uint64_t bits = 0;
                                if (gtype.is_half && elem_size == 2) {
                                    bits = zero_cc_double_to_half_bits(dv);
                                } else if (gtype.is_bf16 && elem_size == 2) {
                                    bits = zero_cc_double_to_bf16_bits(dv);
                                } else if (elem_size <= 4) {
                                    float fv = (float)dv;
                                    memcpy(&bits, &fv, sizeof(fv));
                                } else {
                                    memcpy(&bits, &dv, sizeof(bits));
                                }
                                zero_cc_emit_scalar_bytes(&c->out.data_section, elem_size > 8 ? 8 : elem_size, bits);
                                for (size_t i = elem_size; i < size; i++) {
                                    zero_cc_emit_u8(&c->out.data_section, 0);
                                }
                                }
                            } else {
                                /* Integer scalar initializer.  A pointer
                                 * difference expression (`s.f - &s.b`,
                                 * c-torture compile/930326-1) is not a
                                 * constant expression - try the constant
                                 * pointer evaluator first (returns 2 for a
                                 * pointer-pointer difference).  A POINTER
                                 * result (1) on a pointer global is a
                                 * constant pointer initializer the earlier
                                 * branches did not match - a cast prefix
                                 * stripped by the dispatch above leaves a
                                 * bare address expression: `char *p =
                                 * (char *)(arr + 32);` (c-torture
                                 * execute/builtins/mempcpy-2.c). */
                                int64_t init_val;
                                uint64_t init_hi = 0;
                                bool ptr_reloc_emitted = false;
                                {
                                    ZCPAddr cpa2;
                                    int64_t cdiff2 = 0;
                                    size_t cpe_save = c->lex.token_pos;
                                    int pr2 = zc_eval_const_ptr_expr(c, &cpa2, &cdiff2);
                                    if (pr2 == 2) {
                                        init_val = cdiff2;
                                    } else if (pr2 == 1 &&
                                               (gtype.tag == TYPE_PTR || ptr_depth > 0)) {
                                        zero_cc_emit_u64(&c->out.data_section, 0);
                                        if (c->out.data_reloc_count < ZERO_CC_MAX_DATA_RELOCS) {
                                            ZeroCCDataReloc *dr = &c->out.data_relocs[c->out.data_reloc_count++];
                                            dr->data_patch_offset = var_offset;
                                            if (cpa2.kind == 0) {
                                                dr->target_kind = 0;
                                                dr->rodata_offset = cpa2.ro_off;
                                                dr->target_data_offset = (size_t)cpa2.off;
                                                dr->target_global_idx = -1;
                                            } else if (cpa2.kind == 1) {
                                                dr->target_kind = 1;
                                                dr->rodata_offset = 0;
                                                dr->target_data_offset = (size_t)cpa2.off;
                                                dr->target_global_idx = cpa2.gidx;
                                            } else {
                                                dr->target_kind = 2;
                                                dr->target_data_offset = 0;
                                                dr->target_global_idx = -1;
                                                snprintf(dr->target_extern_name, sizeof(dr->target_extern_name), "%s", cpa2.ext_name);
                                            }
                                        }
                                        size = 8;
                                        ptr_reloc_emitted = true;
                                    } else {
                                        c->lex.token_pos = cpe_save;
                                        ZCConstVal cv = zero_cc_eval_const_expr_val(c);
                                        if (cv.kind == ZC_CV_PTR &&
                                            (gtype.tag == TYPE_PTR || ptr_depth > 0)) {
                                            zero_cc_emit_u64(&c->out.data_section, 0);
                                            if (cv.ptr && c->out.data_reloc_count < ZERO_CC_MAX_DATA_RELOCS) {
                                                const uint8_t *dbase = (const uint8_t *)c->out.data_section.data;
                                                const uint8_t *dend = dbase + c->out.data_section.length;
                                                ZeroCCDataReloc *dr = &c->out.data_relocs[c->out.data_reloc_count++];
                                                memset(dr, 0, sizeof(*dr));
                                                dr->data_patch_offset = var_offset;
                                                dr->target_global_idx = -1;
                                                if (dbase && cv.ptr >= dbase && cv.ptr < dend) {
                                                    size_t off = (size_t)(cv.ptr - dbase);
                                                    int gidx = -1;
                                                    for (size_t gi = 0; gi < c->syms.global_var_count; gi++) {
                                                        ZeroCCGlobalVar *gv = &c->syms.global_vars[gi];
                                                        if (off >= gv->data_offset &&
                                                            off <= gv->data_offset + gv->size) {
                                                            gidx = (int)gi;
                                                            break;
                                                        }
                                                    }
                                                    dr->target_kind = 1;
                                                    dr->target_data_offset = off;
                                                    dr->target_global_idx = gidx;
                                                } else {
                                                    size_t ro_off = c->out.rodata_section.length;
                                                    size_t slen = strlen((const char *)cv.ptr);
                                                    zero_cc_buf_put_bytes(&c->out.rodata_section, cv.ptr, slen + 1);
                                                    dr->target_kind = 0;
                                                    dr->rodata_offset = ro_off;
                                                    dr->target_data_offset = 0;
                                                }
                                            }
                                            size = 8;
                                            ptr_reloc_emitted = true;
                                            init_val = 0;
                                        } else {
                                            init_val = cv.i;
                                            /* 128-bit initializer: the constant
                                             * evaluator tracks the high half (Sprint
                                             * 109), so `X + (Y << 64)` keeps Y in
                                             * the high 64 bits instead of folding
                                             * the shift away. */
                                            if (cv.w128) init_hi = cv.hi;
                                        }
                                    }
                                }
                                if (!ptr_reloc_emitted) {
                                if (elem_size == 16 &&
                                    (gtype.tag == TYPE_INT128 || gtype.tag == TYPE_UINT128)) {
                                    /* GNU __int128 scalar: the 64-bit constant
                                     * extends to the high half - zero for
                                     * unsigned __int128, sign-extended for
                                     * signed (e.g. `__int128 v = -5;` must
                                     * store lo=0xFFFFFFFFFFFFFFFB, hi=~0, not
                                     * a zero high half). A 128-bit constant
                                     * expression supplies the high half
                                     * directly. */
                                    bool u128 = (gtype.tag == TYPE_UINT128);
                                    if (init_hi == 0 && !u128 && init_val < 0) {
                                        init_hi = ~0ULL;  /* sign extension */
                                    }
                                    zero_cc_emit_scalar_bytes(&c->out.data_section, 8, (uint64_t)init_val);
                                    zero_cc_emit_scalar_bytes(&c->out.data_section, 8, init_hi);
                                } else {
                                    zero_cc_emit_scalar_bytes(&c->out.data_section, elem_size > 8 ? 8 : elem_size, (uint64_t)init_val);
                                    for (size_t i = elem_size; i < size; i++) {
                                        zero_cc_emit_u8(&c->out.data_section, 0);
                                    }
                                }
                                }
                            }
                            /* `((T) x)` initializer: the operand's trailing
                             * outer paren is now the current token. */
                            if (outer_paren_init && c->lex.token_pos < c->lex.token_count &&
                                c->lex.tokens[c->lex.token_pos].type == TK_RPAREN) {
                                c->lex.token_pos++;
                            }
                        } else {
                            /* Zero-initialized data */
                            if (!(has_initializer || size < ZERO_CC_BSS_THRESHOLD)) {
                                /* Large zero-init global -> will be .bss, skip emission and assign BSS offset */
                                if (padding > 0 && c->out.data_section.length >= padding) {
                                    c->out.data_section.length -= padding;
                                }
                                size_t bss_pad = (elem_align - (c->out.bss_size % elem_align)) % elem_align;
                                c->out.bss_size += bss_pad;
                                var_offset = c->out.bss_size;
                                c->out.bss_size += size;
                                if (c->opts.sanitize_address) c->out.bss_size += 32;
                            } else {
                                for (size_t i = 0; i < size; i++) {
                                    zero_cc_emit_u8(&c->out.data_section, 0);
                                }
                            }
                        }
                        #undef CV_WRITE_SCALAR

                        zc_ptr_init_done:
                        if (c->opts.sanitize_address && (has_initializer || size < ZERO_CC_BSS_THRESHOLD)) {
                            for (size_t rzi = 0; rzi < 32; rzi++) zero_cc_emit_u8(&c->out.data_section, 0);
                        }
                        /* Consume trailing comma (multi-declarator) or semicolon */
                        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_COMMA) {
                            /* Register this declarator before parsing the next */
                            ZeroCCType reg_type = gtype;
                            for (int d = dim_count - 1; d >= 0; d--) {
                                int64_t dv = dims[d];
                                if (dv == 0 && array_unsized) dv = (d == 0) ? array_len : 1; /* size inferred */
                                reg_type = zero_cc_type_array(&reg_type, (ssize_t)(dv >= 0 ? dv : 0));
                            }
                            if (add_global_var(c, var_name, reg_type, var_offset, size, is_static, has_initializer) < 0) {
                                diag_report_error_at_token(c, "out of memory registering global variable");
                            }
                            c->lex.token_pos++;
                            /* C99 6.7.5.3: each declarator owns its pointer
                             * chain - `int a = 1, *b, **c;` / `long long c,
                             * *g = &c;`. Consume the next declarator's stars
                             * (and qualifiers) and re-derive its type from
                             * the shared base; previously a `*` after the
                             * comma hit the "malformed" skip and dropped the
                             * rest of the declaration (c-torture pr57281,
                             * pr57321, pr125039, 20020116-1). */
                            int nd_ptr = 0;
                            uint8_t nd_quals[16];
                            memset(nd_quals, 0, sizeof(nd_quals));
                            while (c->lex.token_pos < c->lex.token_count &&
                                   c->lex.tokens[c->lex.token_pos].type == TK_STAR) {
                                int pidx = nd_ptr;
                                nd_ptr++;
                                c->lex.token_pos++;
                                uint8_t pq = zc_consume_qualifiers(c, &c->lex.token_pos);
                                if (pidx < 16) nd_quals[pidx] = pq;
                                size_t probe = 0;
                                while (zero_cc_parse_aligned_attr(c, &c->lex.token_pos, &probe)) { /* skip */ }
                            }
                            uint8_t extra_q = zc_consume_qualifiers(c, &c->lex.token_pos);
                            ZeroCCType ng = gtype_base;
                            if (nd_ptr == 0 && extra_q) {
                                zc_apply_qual_mask(&ng, extra_q);
                            }
                            for (int nd = 0; nd < nd_ptr; nd++) {
                                ng = zero_cc_type_ptr(&ng);
                                if (nd < 16) zc_apply_qual_mask(&ng, nd_quals[nd]);
                            }
                            if (nd_ptr > 0 && extra_q) {
                                zc_apply_qual_mask(&ng, extra_q);
                            }
                            gtype = ng;
                            ptr_depth = nd_ptr;
                            elem_size = ng.size > 0 ? ng.size : 8;
                            elem_align = ng.align > 0 ? ng.align : 8;
                            if (elem_align < 8) elem_align = 8;
                            if (c->lex.token_pos >= c->lex.token_count || c->lex.tokens[c->lex.token_pos].type != TK_IDENT) {
                                /* malformed: skip to end of declaration */
                                while (c->lex.token_pos < c->lex.token_count &&
                                       c->lex.tokens[c->lex.token_pos].type != TK_SEMI) c->lex.token_pos++;
                                if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
                                break;
                            }
                            /* Function declarator in a mixed declaration:
                             * `int r, fn3 (int, const char *, int);` (c-torture
                             * compile/pr51856) - register a prototype entry.
                             * Sprint 122 Stage 4: declarator-stack parse
                             * (ctx == NULL - ZeroCCType-only). */
                            if (c->lex.token_pos + 1 < c->lex.token_count &&
                                c->lex.tokens[c->lex.token_pos + 1].type == TK_LPAREN) {
                                char fn2_name[128];
                                snprintf(fn2_name, sizeof(fn2_name), "%s", c->lex.tokens[c->lex.token_pos].str_val);
                                ZeroCCType *p2t = NULL;
                                const char **p2n = NULL;
                                size_t p2cap = 0, p2count = 0;
                                bool p2var = false, p2proto = false;
                                ZeroCCASTArena *p2arena = NULL;
                                ASTRef p2dims[ZERO_CC_MAX_PARAMS];
                                for (size_t di = 0; di < (size_t)ZERO_CC_MAX_PARAMS; di++) p2dims[di] = AST_NULL;
                                if (zero_cc_parse_fn_declarator(c, NULL,
                                    &p2t, &p2n, &p2cap, &p2count, &p2var, &p2proto,
                                    &p2arena, p2dims, NULL)) {
                                    ZeroCCFunction *fn2 = zero_cc_find_function(c, fn2_name);
                                    if (!fn2 && c->syms.function_count < ZERO_CC_MAX_FUNCTIONS) {
                                        fn2 = &c->syms.functions[c->syms.function_count++];
                                        memset(fn2, 0, sizeof(*fn2));
                                        snprintf(fn2->name, sizeof(fn2->name), "%s", fn2_name);
                                        fn2->text_offset = 0;
                                        fn2->is_prototype = true;
                                    }
                                    if (fn2) {
                                        fn2->param_count = p2count;
                                        fn2->return_type = gtype;
                                        fn2->returns_struct = (gtype.tag == TYPE_STRUCT || gtype.tag == TYPE_UNION);
                                        fn2->ret_struct_sz = gtype.size;
                                        fn2->is_variadic = p2var;
                                        fn2->has_prototype = p2proto;
                                        if (p2count > 0) {
                                             Arena *farena = zero_cc_get_fn_arena(c);
                                             fn2->param_names = (const char **)arena_alloc(farena, p2count * sizeof(const char *));
                                             fn2->param_types = (ZeroCCType *)arena_alloc(farena, p2count * sizeof(ZeroCCType));
                                             for (size_t i = 0; i < p2count; i++) {
                                                 fn2->param_types[i] = p2t[i];
                                                 fn2->param_names[i] = p2n[i];
                                             }
                                        }
                                    }
                                    if (p2arena) { zero_cc_ast_arena_free(p2arena); free(p2arena); }
                                }
                                if (p2t) free(p2t);
                                if (p2n) free(p2n);
                            }
                            continue; /* next declarator with same base type */
                        }
                        if (c->lex.token_pos < c->lex.token_count && c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
                        {
                            ZeroCCType reg_type = gtype;
                            for (int d = dim_count - 1; d >= 0; d--) {
                                int64_t dv = dims[d];
                                if (dv == 0 && array_unsized) dv = (d == 0) ? array_len : 1; /* size inferred */
                                reg_type = zero_cc_type_array(&reg_type, (ssize_t)(dv >= 0 ? dv : 0));
                            }
                            if (add_global_var(c, var_name, reg_type, var_offset, size, is_static, has_initializer) < 0) {
                                diag_report_error_at_token(c, "out of memory registering global variable");
                            }
                        }
                        break; /* done with this declaration statement */
                    } while (1);
                    continue; /* Skip function parser for variables */
                }
            } else if (!pdecl_handoff_fn) {
                /* Syntax error: report error and skip until semicolon */
                diag_report_error_at_token(c, "expected identifier in declaration");
                while (c->lex.tokens[c->lex.token_pos].type != TK_EOF && c->lex.tokens[c->lex.token_pos].type != TK_SEMI) c->lex.token_pos++;
                if (c->lex.tokens[c->lex.token_pos].type == TK_SEMI) c->lex.token_pos++;
                continue;
            }
            /* If we got here, it's a function - don't continue, let it fall through to function parser */
        }

        /* Thread‑local variable declaration via the TLS backend */
        if (c->lex.tokens[c->lex.token_pos].type == TK_THREAD_LOCAL) {
            zero_cc_decl_thread_local(c, &shared_ctx, perm, false);
            continue;
        }

        size_t prev_pos = c->lex.token_pos;
        /* Try to compile top-level declarations (typedef struct, etc.) first */
        if (zero_cc_compile_top_level_decl(c)) {
            continue;
        }
        /* Top level functions */
        zero_cc_compile_function(c, &shared_ctx, perm);
        if (c->lex.token_pos == prev_pos) {
            diag_report_error_at_token(c, "unexpected token at file scope");
            c->lex.token_pos++;
        }
    }
    /* Sprint 228: Interprocedural Dead Function & Global Data Stripping (IPO) */
    zero_cc_ipo_strip_dead_code(c);
    /* Finalize the static TLS block (.tdata/.tbss layout + per-variable
     * offsets) now that all top-level declarations are known. */
    if (c->tgt.tls_backend && c->tgt.tls_backend->finalize) {
        c->tgt.tls_backend->finalize(c);
    }
    // End of compilation
    /* Merge semantic diagnostics into compiler buffer */
    diag_merge(&c->diag.buf, &shared_diags);
    /* Sync diagnostics to compiler for backward compatibility */
    diag_sync_compiler(c);
    /* Print diagnostics to stderr */
    diag_print_stderr(&c->diag.buf);

    sem_context_destroy(&shared_ctx);
    arena_destroy(tmp);
    if (c->lto_mode && c->lto_phase == 1) {
        c->lto_kept_perm_arena = perm;
    } else {
        arena_destroy(perm);
    }
    /* Struct member arrays must go while the pool is still alive (the
     * pool nodes hold the nested anonymous-struct arrays). */
    zero_cc_free_all_struct_arrays(c);
    if (!c->lto_mode) {
        zero_cc_type_pool_free();
    }
}


