#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zero_cc/ir/lowering/internal.h"
#include "zero_cc/parser/vla_struct.h"
#include "zero_cc/isa/isa_backend.h"
#include "zero_cc/semantic/diagnostics.h"
#include "zero_cc/ir/lowering/assign/internal.h"

/* Sprint 378/379: pointer compound assignment scaling, split out of lower_expr_assign. Returns true when it lowered the assignment. */

bool zc_assign_ptr_compound_scale(ZeroCCCompiler *c, ZeroCCASTArena *arena, ZeroCCASTNode *node, bool is_compound, ZeroCCASTNode *left_node, int *right_temp_p, int *right_is_float_p, int right_is_128, int *res) {
    int right_temp = *right_temp_p;
    int right_is_float = *right_is_float_p;
    (void)right_is_128;
    (void)res;

        /* C11 6.5.16: pointer compound assignment (p += n / p -= n)
         * scales by sizeof(pointee), like pointer +/- arithmetic.  The
         * plain-assignment forms (p = e) get their scaling from the BINOP
         * lowering of the RHS; compound forms have a bare RHS. */
        if (is_compound && (node->aux.op == TK_ADD_ASSIGN || node->aux.op == TK_SUB_ASSIGN)) {
            TypeInfo *lvti = ast_node_get_typeinfo(c, left_node);
            if (lvti && (type_is_pointer(lvti) || lvti->kind == TYPE_KIND_ARRAY)) {
                size_t psz = type_size(lvti->kind == TYPE_KIND_ARRAY ?
                    lvti->details.array.base : lvti->details.pointer.base);
                int depth = 0;
                ZeroCCSym *row = zc_vm_row_sym(c, arena, node->left, &depth);
                if (row || psz > 1) {
                    int si = row ? zc_emit_vm_row_stride(c, row, depth) : zc_alloc_temp(c);
                    if (!row) ir_emit_mov_imm(c, si, (int32_t)psz);
                    int s = zc_alloc_temp(c);
                    ir_emit_mul(c, s, right_temp, si);
                    right_temp = s;
                }
            }
        }
    *right_temp_p = right_temp;
    *right_is_float_p = right_is_float;
    return false;
}
