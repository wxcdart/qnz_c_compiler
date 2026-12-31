#ifndef ZERO_CC_MATMUL_NEST_H
#define ZERO_CC_MATMUL_NEST_H

#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/ir/addr_mat.h"
#include "zero_cc/ir/ir_emit_inline.h"

/* A complete no-argument leaf, not a rewrite of individual instructions.
 * Rows, columns and reduction length are all positive signed int constants.
 * Bound the accepted objects and byte steps independently of host size_t. */
enum { ZC_MATMUL_MAX_DIM = 512, ZC_MATMUL_DOUBLE_BYTES = 8 };

typedef struct {
    const ZeroCCSym *index;
    const ZeroCCASTNode *body;
    int extent;
} ZcMatmulLoop;

typedef struct {
    const ZeroCCGlobalVar *a, *b, *out;
    int rows, cols, depth;
} ZcMatmulNest;

static bool matmul_name(const ZeroCCASTNode *n, const ZeroCCSym *s) {
    return n && n->tag == NODE_IDENT && n->s.str && !strcmp(n->s.str, s->name);
}

static bool matmul_i32(ZeroCCCompiler *c, ZeroCCASTNode *n) {
    const TypeInfo *t = n ? ast_node_get_typeinfo(c, n) : NULL;
    return n && n->tag == NODE_INT && t && t->kind == TYPE_KIND_INT &&
        !(t->modifiers & TYPE_MOD_UNSIGNED);
}

static const ZeroCCSym *matmul_local(ZeroCCCompiler *c, const ZeroCCASTNode *decl,
                                     ZeroTypeTag tag, size_t bytes) {
    if (!decl || decl->tag != NODE_DECL || decl->right || !decl->s.str) return NULL;
    const ZeroCCSym *s = zero_cc_find_local(c, decl->s.str);
    if (!s || s->is_param || s->is_extern || s->is_static_local || s->addr_taken ||
        s->is_const || s->is_atomic || s->is_volatile || s->is_vla || s->is_vla_struct ||
        s->type.is_const || s->type.is_volatile || s->type.is_atomic || s->type.is_long_double ||
        s->type.is_float128 || s->type.is_decimal || s->type.tag != tag || s->type.size != bytes)
        return NULL;
    return s;
}

/* Unwrap one ordinary compound statement. Its caller checks the entire
 * enclosed list, including whether any statement follows the accepted body. */
static const ZeroCCASTNode *matmul_stmt(ZeroCCASTArena *a, ASTRef r) {
    const ZeroCCASTNode *n = zero_cc_ast_get(a, r);
    if (!n || n->next) return NULL;
    return n->tag == NODE_BLOCK ? zero_cc_ast_get(a, n->left) : n;
}

static bool matmul_loop(ZeroCCCompiler *c, ZeroCCASTArena *a,
                        const ZeroCCASTNode *n, ZcMatmulLoop *out) {
    if (!n || n->tag != NODE_FOR) return false;
    const ZeroCCASTNode *decl = zero_cc_ast_get(a, n->left);
    const ZeroCCSym *s = matmul_local(c, decl, TYPE_INT32, 4);
    if (!s || decl->next) return false;
    ZeroCCASTNode *init = zero_cc_ast_get(a, decl->left);
    const ZeroCCASTNode *test = zero_cc_ast_get(a, n->right);
    const ZeroCCASTNode *step = zero_cc_ast_get(a, n->aux.step);
    if (!matmul_i32(c, init) || init->int_val != 0 || !test || test->tag != NODE_BINOP ||
        test->aux.op != TK_LT || !matmul_name(zero_cc_ast_get(a, test->left), s) ||
        !step || step->tag != NODE_UNOP || step->aux.op != TK_INC ||
        !matmul_name(zero_cc_ast_get(a, step->left), s)) return false;
    ZeroCCASTNode *bound = zero_cc_ast_get(a, test->right);
    if (!matmul_i32(c, bound) || bound->int_val <= 0 || bound->int_val > ZC_MATMUL_MAX_DIM)
        return false;
    *out = (ZcMatmulLoop){s, matmul_stmt(a, n->aux.alt), (int)bound->int_val};
    return out->body != NULL;
}

static bool matmul_plain_type(const ZeroCCType *t, ZeroTypeTag tag, size_t bytes) {
    return t && t->tag == tag && t->size == bytes && !t->is_vla && !t->is_volatile &&
        !t->is_atomic && !t->is_long_double && !t->is_float128 && !t->is_decimal;
}

static const ZeroCCGlobalVar *matmul_matrix(ZeroCCCompiler *c, ZeroCCASTArena *arena,
                                          const ZeroCCASTNode *ref, const ZcMatmulLoop *row,
                                          const ZcMatmulLoop *col) {
    if (!ref || ref->tag != NODE_INDEX || !matmul_name(zero_cc_ast_get(arena, ref->right), col->index))
        return NULL;
    const ZeroCCASTNode *r = zero_cc_ast_get(arena, ref->left);
    if (!r || r->tag != NODE_INDEX || !matmul_name(zero_cc_ast_get(arena, r->right), row->index))
        return NULL;
    const ZeroCCASTNode *base = zero_cc_ast_get(arena, r->left);
    if (!base || base->tag != NODE_IDENT || !base->s.str || zero_cc_find_local(c, base->s.str)) return NULL;
    const ZeroCCGlobalVar *g = find_global_var(c, base->s.str);
    size_t row_bytes = (size_t)col->extent * ZC_MATMUL_DOUBLE_BYTES;
    size_t bytes = (size_t)row->extent * row_bytes;
    if (!g || !g->is_static || !zc_global_binds_locally(c, g) || g->is_tls || g->is_rodata || g->alias_target[0] || g->section[0] ||
        g->is_dllimport || g->is_dllexport || g->size != bytes ||
        !matmul_plain_type(&g->type, TYPE_ARRAY, bytes) || g->type.array_len != (size_t)row->extent)
        return NULL;
    const ZeroCCType *rt = g->type.base;
    if (!matmul_plain_type(rt, TYPE_ARRAY, row_bytes) || rt->array_len != (size_t)col->extent ||
        !matmul_plain_type(rt->base, TYPE_DOUBLE, ZC_MATMUL_DOUBLE_BYTES)) return NULL;
    return g;
}

static const ZeroCCASTNode *matmul_assign(ZeroCCASTArena *a, const ZeroCCASTNode *s,
                                          ZeroCCTokType op) {
    const ZeroCCASTNode *n = s && s->tag == NODE_EXPR_STMT ? zero_cc_ast_get(a, s->left) : NULL;
    return n && n->tag == NODE_ASSIGN && n->aux.op == op ? n : NULL;
}

static bool matmul_match(ZeroCCCompiler *c, ZeroCCASTArena *a, ASTRef root, ZcMatmulNest *nest) {
    ZcMatmulLoop i, j, k;
    const ZeroCCASTNode *block = zero_cc_ast_get(a, root);
    const ZeroCCASTNode *outer = block && block->tag == NODE_BLOCK ? zero_cc_ast_get(a, block->left) : NULL;
    if (!outer || outer->next || !matmul_loop(c, a, outer, &i) || i.body->next ||
        !matmul_loop(c, a, i.body, &j)) return false;
    const ZeroCCSym *s = matmul_local(c, j.body, TYPE_DOUBLE, ZC_MATMUL_DOUBLE_BYTES);
    if (!s) return false;
    ZeroCCASTNode *zero = zero_cc_ast_get(a, j.body->left);
    const ZeroCCASTNode *dot = zero_cc_ast_get(a, j.body->next);
    if (!matmul_i32(c, zero) || zero->int_val != 0 || !matmul_loop(c, a, dot, &k) ||
        k.body->next || i.index == j.index || i.index == k.index || j.index == k.index) return false;
    const ZeroCCASTNode *sum = matmul_assign(a, k.body, TK_ADD_ASSIGN);
    const ZeroCCASTNode *mul = sum ? zero_cc_ast_get(a, sum->right) : NULL;
    if (!sum || !matmul_name(zero_cc_ast_get(a, sum->left), s) || !mul ||
        mul->tag != NODE_BINOP || mul->aux.op != TK_STAR) return false;
    const ZeroCCASTNode *write = zero_cc_ast_get(a, dot->next);
    const ZeroCCASTNode *put = write && !write->next ? matmul_assign(a, write, TK_ASSIGN) : NULL;
    if (!put || !matmul_name(zero_cc_ast_get(a, put->right), s)) return false;
    const ZeroCCGlobalVar *ga = matmul_matrix(c, a, zero_cc_ast_get(a, mul->left), &i, &k);
    const ZeroCCGlobalVar *gb = matmul_matrix(c, a, zero_cc_ast_get(a, mul->right), &k, &j);
    const ZeroCCGlobalVar *gc = matmul_matrix(c, a, zero_cc_ast_get(a, put->left), &i, &j);
    if (!ga || !gb || !gc || ga == gb || ga == gc || gb == gc ||
        gc->type.is_const || gc->type.base->is_const || gc->type.base->base->is_const) return false;
    *nest = (ZcMatmulNest){ga, gb, gc, i.extent, j.extent, k.extent};
    return true;
}

static void matmul_backedge(ZeroCCCompiler *c, int ptr, int end, uint16_t label) {
    int more = zc_alloc_temp(c);
    ir_emit_cmp(c, ptr, end);
    ir_emit_cond_set(c, more, CC_NE);
    ir_emit_jne(c, more, label);
}

/* Each dereferenced address is inside its own declared matrix. Reduction
 * and stores are still i/j/k ascending. ap and bp are seeded per result;
 * only ap's one-past-row address is compared, never dereferenced. The final
 * transient bp increment is numeric address arithmetic with no later use. */
static void matmul_emit(ZeroCCCompiler *c, const ZcMatmulNest *n) {
    uint16_t row = c->ir.next_label++, col = c->ir.next_label++, dot = c->ir.next_label++;
    int arow = zc_alloc_temp(c), aend = zc_alloc_temp(c), astop = zc_alloc_temp(c);
    int bcol = zc_alloc_temp(c);
    int cptr = zc_alloc_temp(c), cend = zc_alloc_temp(c);
    int ap = zc_alloc_temp(c), bp = zc_alloc_temp(c);
    int cell = zc_alloc_temp(c), da = zc_alloc_temp(c), db = zc_alloc_temp(c), total = zc_alloc_temp(c);
    int sum = zc_alloc_temp(c), x = zc_alloc_temp(c), y = zc_alloc_temp(c), prod = zc_alloc_temp(c);
    ir_emit_global_addr(c, arow, n->a);
    ir_emit_global_addr(c, cptr, n->out);
    ir_emit_mov_imm(c, cell, ZC_MATMUL_DOUBLE_BYTES);
    ir_emit_mov_imm(c, da, n->depth * ZC_MATMUL_DOUBLE_BYTES);
    ir_emit_mov_imm(c, db, n->cols * ZC_MATMUL_DOUBLE_BYTES);
    ir_emit_mov_imm(c, total, n->rows * n->depth * ZC_MATMUL_DOUBLE_BYTES);
    ir_emit_add(c, astop, arow, total);
    ir_emit_label(c, row);
    ir_emit_add(c, aend, arow, da);
    ir_emit_add(c, cend, cptr, db);
    ir_emit_global_addr(c, bcol, n->b);
    ir_emit_label(c, col);
    ir_emit_mov_reg(c, ap, arow);
    ir_emit_mov_reg(c, bp, bcol);
    ir_emit_fmov_imm(c, sum, zc_rodata_double_offset(c, 0.0));
    ir_emit_label(c, dot);
    ir_emit_vloadsd(c, x, ap);
    ir_emit_vloadsd(c, y, bp);
    ir_emit_fmul(c, prod, x, y);
    ir_emit_add(c, ap, ap, cell);
    ir_emit_add(c, bp, bp, db);
    ir_emit_fadd(c, sum, sum, prod);
    matmul_backedge(c, ap, aend, dot);
    ir_emit_vstoresd(c, cptr, sum);
    ir_emit_add(c, cptr, cptr, cell);
    ir_emit_add(c, bcol, bcol, cell);
    matmul_backedge(c, cptr, cend, col);
    ir_emit_mov_reg(c, arow, aend);
    matmul_backedge(c, arow, astop, row);
}

/* Packed path is used only with every SSE exception masked. Interleaving
 * the two k chains can otherwise trap before stores made by the scalar
 * column-first execution. MXCSR bits 7..12 are the six exception masks;
 * the guard does not test or change rounding, DAZ, FTZ or sticky flags. */
static int matmul_masked(ZeroCCCompiler *c) {
    c->loc.stack_frame = ((c->loc.stack_frame + 7) & ~7) + 8;
    int addr = zc_alloc_temp(c), csr = zc_alloc_temp(c), mask = zc_alloc_temp(c), packed = zc_alloc_temp(c);
    ir_emit_lea(c, addr, BE(c)->fp_reg, -c->loc.stack_frame);
    ir_emit(c, (Instr){.op = OP_X86_STMXCSR, .temp_dest = TEMP_NONE,
                       .temp_src1 = addr, .temp_src2 = TEMP_NONE,
                       .flags_in = 0xFF, .flags_out = 0xFF});
    ir_emit_load_32(c, csr, addr);
    ir_emit_mov_imm(c, mask, 0x1f80);
    ir_emit_and(c, csr, csr, mask);
    ir_emit_cmp(c, csr, mask);
    ir_emit_cond_set(c, packed, CC_EQ);
    return packed;
}

static void matmul_packed_alu(ZeroCCCompiler *c, Opcode op, int acc, int rhs) {
    ir_emit(c, (Instr){.op = op, .temp_dest = acc, .temp_src1 = acc, .temp_src2 = rhs,
                       .flags_in = 0xFF, .flags_out = 0xFF});
}

static void matmul_aarch64_ld1(ZeroCCCompiler *c, int dst, int addr, bool replicate) {
    ir_emit(c, (Instr){.op = OP_AARCH64_LD1_F64X2, .temp_dest = dst, .temp_src1 = addr,
                       .temp_src2 = TEMP_NONE, .imm = replicate,
                       .flags_in = 0xFF, .flags_out = 0xFF});
}

/* Sample FPCR before the first output. IDE and IXE/UFE/OFE/DZE/IOE
 * can expose store order via a synchronous trap. FEAT_AFP modes
 * (NEP/AH/FIZ) are conservatively kept on the ordinary scalar nest.
 * Leave FPCR and FPSR untouched. */
static void matmul_aarch64_guard(ZeroCCCompiler *c, uint16_t scalar) {
    int fpcr = zc_alloc_temp(c), mask = zc_alloc_temp(c);
    ir_emit(c, (Instr){.op = OP_AARCH64_READ_FPCR, .temp_dest = fpcr,
                       .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE,
                       .flags_in = 0xFF, .flags_out = 0xFF});
    ir_emit_mov_imm(c, mask, 0x9f07);
    ir_emit_and(c, fpcr, fpcr, mask);
    ir_emit_jne(c, fpcr, scalar);
}

static void matmul_x86_copy_pair(ZeroCCCompiler *c, int dst, int src) {
    ir_emit(c, (Instr){.op = OP_VMOVAPD, .temp_dest = dst, .temp_src1 = src,
                       .temp_src2 = TEMP_NONE, .flags_in = 0xFF, .flags_out = 0xFF});
}

/* Two independent SSE2 pairs share the same A broadcast and k backedge.
 * Caller proves at least four columns remain. Use existing unaligned
 * vector accesses with byte displacement 16 for the second pair. */
static void matmul_x86_four_dot(ZeroCCCompiler *c, int ap, int bp, int aend,
                                int cptr, int zaddr, int cell, int stride, uint16_t dot) {
    int lo = zc_alloc_temp(c), hi = zc_alloc_temp(c);
    int x = zc_alloc_temp(c), xhi = zc_alloc_temp(c), y = zc_alloc_temp(c);
    ir_emit_vload(c, lo, zaddr);
    matmul_x86_copy_pair(c, hi, lo);
    ir_emit_label(c, dot);
    ir_emit_vloadsd(c, x, ap);
    ir_emit(c, (Instr){.op = OP_X86_DUP_F64, .temp_dest = x, .temp_src1 = x,
                       .temp_src2 = TEMP_NONE, .flags_in = 0xFF, .flags_out = 0xFF});
    matmul_x86_copy_pair(c, xhi, x);
    ir_emit_vload(c, y, bp);
    matmul_packed_alu(c, OP_VMULPD, x, y);
    ir_emit(c, (Instr){.op = OP_VLOAD, .temp_dest = y, .temp_src1 = bp,
                       .temp_src2 = TEMP_NONE, .imm = 16, .imm64 = 16,
                       .flags_in = 0xFF, .flags_out = 0xFF});
    matmul_packed_alu(c, OP_VMULPD, xhi, y);
    ir_emit_add(c, ap, ap, cell);
    ir_emit_add(c, bp, bp, stride);
    matmul_packed_alu(c, OP_VADDPD, lo, x);
    matmul_packed_alu(c, OP_VADDPD, hi, xhi);
    matmul_backedge(c, ap, aend, dot);
    ir_emit_vstore(c, cptr, lo);
    ir_emit(c, (Instr){.op = OP_VSTORE, .temp_dest = TEMP_NONE, .temp_src1 = cptr,
                       .temp_src2 = hi, .imm = 16, .imm64 = 16,
                       .flags_in = 0xFF, .flags_out = 0xFF});
}

/* Use three-operand NEON FMUL to keep one shared A broadcast. Keep
 * element-size LD1/ST1 (8-byte alignment even with alignment checks).
 * LDR/STR Q would require 16-byte alignment on such targets. */
static void matmul_aarch64_four_dot(ZeroCCCompiler *c, int ap, int bp, int aend,
                                    int cptr, int zaddr, int cell, int stride, uint16_t dot) {
    int lo = zc_alloc_temp(c), hi = zc_alloc_temp(c);
    int x = zc_alloc_temp(c), ylo = zc_alloc_temp(c), yhi = zc_alloc_temp(c);
    int pair_bytes = zc_alloc_temp(c), second = zc_alloc_temp(c);
    ir_emit_mov_imm(c, pair_bytes, 16);
    matmul_aarch64_ld1(c, lo, zaddr, true);
    matmul_aarch64_ld1(c, hi, zaddr, true);
    ir_emit_label(c, dot);
    matmul_aarch64_ld1(c, x, ap, true);
    matmul_aarch64_ld1(c, ylo, bp, false);
    ir_emit_add(c, second, bp, pair_bytes);
    matmul_aarch64_ld1(c, yhi, second, false);
    ir_emit(c, (Instr){.op = OP_VMULPD, .temp_dest = ylo, .temp_src1 = x,
                       .temp_src2 = ylo, .flags_in = 0xFF, .flags_out = 0xFF});
    ir_emit(c, (Instr){.op = OP_VMULPD, .temp_dest = yhi, .temp_src1 = x,
                       .temp_src2 = yhi, .flags_in = 0xFF, .flags_out = 0xFF});
    ir_emit_add(c, ap, ap, cell);
    ir_emit_add(c, bp, bp, stride);
    matmul_packed_alu(c, OP_VADDPD, lo, ylo);
    matmul_packed_alu(c, OP_VADDPD, hi, yhi);
    matmul_backedge(c, ap, aend, dot);
    ir_emit(c, (Instr){.op = OP_AARCH64_ST1_F64X2, .temp_dest = TEMP_NONE,
                       .temp_src1 = cptr, .temp_src2 = lo,
                       .flags_in = 0xFF, .flags_out = 0xFF});
    ir_emit_add(c, second, cptr, pair_bytes);
    ir_emit(c, (Instr){.op = OP_AARCH64_ST1_F64X2, .temp_dest = TEMP_NONE,
                       .temp_src1 = second, .temp_src2 = hi,
                       .flags_in = 0xFF, .flags_out = 0xFF});
}

/* Each lane is an independent output with the original scalar operand order.
 * Both targets keep the odd-column dot scalar. AArch64 branches once to
 * the full original scalar nest if its FP environment requires it. */
static void matmul_emit_packed(ZeroCCCompiler *c, const ZcMatmulNest *n, bool x86) {
    const bool four = n->cols >= 4;
    const bool pair_tail = four && (n->cols & 2);
    uint16_t row = c->ir.next_label++, col = c->ir.next_label++, dot = c->ir.next_label++;
    uint16_t scalar = c->ir.next_label++, sd = c->ir.next_label++, next = c->ir.next_label++;
    uint16_t tail = pair_tail ? c->ir.next_label++ : 0;
    uint16_t fallback = 0, done = 0;
    int packed = 0;
    if (x86) packed = matmul_masked(c);
    else {
        fallback = c->ir.next_label++;
        done = c->ir.next_label++;
        matmul_aarch64_guard(c, fallback);
    }
    int arow = zc_alloc_temp(c), aend = zc_alloc_temp(c), astop = zc_alloc_temp(c);
    int bcol = zc_alloc_temp(c), cptr = zc_alloc_temp(c), cend = zc_alloc_temp(c);
    int ap = zc_alloc_temp(c), bp = zc_alloc_temp(c);
    int cell = zc_alloc_temp(c), pair = zc_alloc_temp(c), stride = zc_alloc_temp(c);
    int limit = zc_alloc_temp(c), zaddr = zc_alloc_temp(c);
    int four_step = pair_tail ? zc_alloc_temp(c) : pair;
    int four_end = pair_tail ? zc_alloc_temp(c) : TEMP_NONE;
    size_t zoff;
    if (x86) {
        const unsigned char zeros[16] = {0};
        zoff = c->out.rodata_section.length;
        zero_cc_buf_put_bytes(&c->out.rodata_section, zeros, sizeof zeros);
    } else {
        zoff = zc_rodata_double_offset(c, 0.0);
    }
    ir_emit_lea_rip(c, zaddr, (int64_t)zoff);
    ir_emit_global_addr(c, arow, n->a);
    ir_emit_global_addr(c, cptr, n->out);
    ir_emit_mov_imm(c, cell, 8);
    ir_emit_mov_imm(c, pair, four && !pair_tail ? 32 : 16);
    if (pair_tail) ir_emit_mov_imm(c, four_step, 32);
    ir_emit_mov_imm(c, stride, n->cols * 8);
    ir_emit_mov_imm(c, limit, n->rows * n->depth * 8);
    ir_emit_add(c, astop, arow, limit);
    ir_emit_label(c, row);
    ir_emit_mov_imm(c, limit, n->depth * 8);
    ir_emit_add(c, aend, arow, limit);
    ir_emit_add(c, cend, cptr, stride);
    if (pair_tail) {
        ir_emit_mov_imm(c, limit, (n->cols & ~3) * 8);
        ir_emit_add(c, four_end, cptr, limit);
    }
    ir_emit_global_addr(c, bcol, n->b);
    ir_emit_label(c, col);
    ir_emit_mov_reg(c, ap, arow);
    ir_emit_mov_reg(c, bp, bcol);
    if (x86) ir_emit_je(c, packed, scalar);
    if (n->cols & 1) {
        int one_past = zc_alloc_temp(c), last = zc_alloc_temp(c);
        ir_emit_add(c, one_past, cptr, cell);
        ir_emit_cmp(c, one_past, cend);
        ir_emit_cond_set(c, last, CC_EQ);
        ir_emit_jne(c, last, scalar);
    }
    uint16_t tail_dot = pair_tail ? c->ir.next_label++ : 0;
    if (four) {
        if (pair_tail) {
            int at_tail = zc_alloc_temp(c);
            ir_emit_cmp(c, cptr, four_end);
            ir_emit_cond_set(c, at_tail, CC_EQ);
            ir_emit_jne(c, at_tail, tail);
        }
        if (x86) matmul_x86_four_dot(c, ap, bp, aend, cptr, zaddr, cell, stride, dot);
        else matmul_aarch64_four_dot(c, ap, bp, aend, cptr, zaddr, cell, stride, dot);
        ir_emit_add(c, cptr, cptr, four_step);
        ir_emit_add(c, bcol, bcol, four_step);
        if (pair_tail) {
            ir_emit_jmp(c, next);
            ir_emit_label(c, tail);
        }
    }
    if (!four || pair_tail) {
        int sum = zc_alloc_temp(c), x = zc_alloc_temp(c), y = zc_alloc_temp(c);
        if (x86) ir_emit_vload(c, sum, zaddr);
        else matmul_aarch64_ld1(c, sum, zaddr, true);
        ir_emit_label(c, four ? tail_dot : dot);
        if (x86) {
            ir_emit_vloadsd(c, x, ap);
            ir_emit(c, (Instr){.op = OP_X86_DUP_F64, .temp_dest = x, .temp_src1 = x,
                               .temp_src2 = TEMP_NONE, .flags_in = 0xFF, .flags_out = 0xFF});
            ir_emit_vload(c, y, bp);
        } else {
            matmul_aarch64_ld1(c, x, ap, true);
            matmul_aarch64_ld1(c, y, bp, false);
        }
        matmul_packed_alu(c, OP_VMULPD, x, y);
        ir_emit_add(c, ap, ap, cell);
        ir_emit_add(c, bp, bp, stride);
        matmul_packed_alu(c, OP_VADDPD, sum, x);
        matmul_backedge(c, ap, aend, four ? tail_dot : dot);
        if (x86) ir_emit_vstore(c, cptr, sum);
        else ir_emit(c, (Instr){.op = OP_AARCH64_ST1_F64X2, .temp_dest = TEMP_NONE,
                                .temp_src1 = cptr, .temp_src2 = sum,
                                .flags_in = 0xFF, .flags_out = 0xFF});
        ir_emit_add(c, cptr, cptr, pair);
        ir_emit_add(c, bcol, bcol, pair);
    }
    if (x86 || (n->cols & 1)) {
        ir_emit_jmp(c, next);
        ir_emit_label(c, scalar);
        int sx = zc_alloc_temp(c), sy = zc_alloc_temp(c), prod = zc_alloc_temp(c), ss = zc_alloc_temp(c);
        ir_emit_fmov_imm(c, ss, (int64_t)zoff);
        ir_emit_label(c, sd);
        ir_emit_vloadsd(c, sx, ap);
        ir_emit_vloadsd(c, sy, bp);
        ir_emit_fmul(c, prod, sx, sy);
        ir_emit_add(c, ap, ap, cell);
        ir_emit_add(c, bp, bp, stride);
        ir_emit_fadd(c, ss, ss, prod);
        matmul_backedge(c, ap, aend, sd);
        ir_emit_vstoresd(c, cptr, ss);
        ir_emit_add(c, cptr, cptr, cell);
        ir_emit_add(c, bcol, bcol, cell);
        ir_emit_label(c, next);
    } else if (pair_tail) {
        ir_emit_label(c, next);
    }
    matmul_backedge(c, cptr, cend, col);
    ir_emit_mov_reg(c, arow, aend);
    matmul_backedge(c, arow, astop, row);
    if (!x86) {
        ir_emit_jmp(c, done);
        ir_emit_label(c, fallback);
        matmul_emit(c, n);
        ir_emit_label(c, done);
    }
}

static bool lower_matmul_nest(ZeroCCCompiler *c, ZeroCCASTArena *a, ASTRef root,
                              const ZeroCCFunction *fn, bool is_ms_fn) {
    bool x86 = c->tgt.isa == ISA_X86_64;
    if (!fn || is_ms_fn || c->is_win64_abi || (!x86 && c->tgt.isa != ISA_AARCH64) ||
        c->opts.opt_level < OPT_LEVEL_O2 || c->opts.omit_frame_pointer == 0 || c->dwarf.enabled ||
        c->lto_mode || c->lowering.inlining.active_depth || c->opts.stack_protector ||
        c->opts.profile_generate || c->opts.profile_use || c->opts.sanitize_overflow ||
        c->opts.sanitize_address || c->opts.sanitize_null || c->opts.sanitize_ptr_overflow ||
        c->opts.sanitize_vla_bound || c->opts.sanitize_bool || fn->is_external || fn->is_prototype ||
        fn->is_inline || fn->is_nested || fn->is_interrupt || fn->is_variadic || fn->noreturn ||
        fn->returns_struct || fn->nl_label_count || fn->param_count || fn->return_type.tag != TYPE_VOID ||
        c->loc.count != 4 || c->lowering.has_frame_address || c->lowering.frame_align || ir_get_count(c) != 1)
        return false;
    const Instr *entry = ir_get(c, 0);
    if (entry->op != OP_LABEL || entry->label_idx != c->lowering.tail_call_entry_label) return false;
    ZcMatmulNest nest;
    if (!matmul_match(c, a, root, &nest)) return false;
    if (nest.cols >= 2) matmul_emit_packed(c, &nest, x86);
    else matmul_emit(c, &nest);
    return true;
}

#endif
