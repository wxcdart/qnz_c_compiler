#ifndef ZERO_CC_X86_RECURSIVE_BASE_H
#define ZERO_CC_X86_RECURSIVE_BASE_H

#include "zero_cc/ir/machine_emitter.h"

static const Instr *x86_base_next(const Instr *ir, size_t n, size_t *i) {
    while (*i < n && (ir[*i].op == OP_NOP || ir[*i].op == OP_DEAD)) ++*i;
    return *i < n ? &ir[(*i)++] : NULL;
}

/* Match a side-effect-free entry, a single private i32 argument slot, and
 * a signed test whose fallthrough returns the unchanged argument widened to
 * i64. Prove the fallthrough through the common exit, not just the initial
 * compare. Only a narrow two-self-call, straight-line slow block qualifies.
 * The old entry and shared exit remain intact for the slow case. */
static bool x86_recursive_base_guard(ZeroCCCompiler *c, const ZeroCCFunction *fn,
                                     bool is_ms_fn, int32_t *bound) {
    if (c->tgt.isa != ISA_X86_64 || c->opts.opt_level < OPT_LEVEL_O2 ||
        is_ms_fn || c->is_win64_abi || !fn || fn->is_ms_abi ||
        fn->is_nested || fn->is_interrupt || fn->is_variadic || fn->noreturn ||
        fn->param_count != 1 || !fn->param_types || fn->returns_struct ||
        fn->param_types[0].tag != TYPE_INT32 || fn->param_types[0].size != 4 ||
        fn->param_types[0].is_volatile || fn->param_types[0].is_atomic ||
        fn->return_type.tag != TYPE_INT64 || fn->return_type.size != 8 ||
        fn->nl_label_count || c->label_patcher.user_label_count ||
        c->dwarf.enabled || c->opts.omit_frame_pointer == 0 ||
        c->lowering.is_frameless || !c->lowering.omit_frame_pointer ||
        c->lowering.has_frame_address || c->lowering.incoming_stack_args ||
        c->lowering.has_stack_protector || c->lowering.sp_snap_off ||
        c->lowering.static_local_rt_off || c->lowering.frame_align ||
        c->opts.profile_generate || c->opts.sanitize_address || c->opts.sanitize_overflow ||
        c->opts.sanitize_null || c->opts.sanitize_vla_bound || c->opts.sanitize_ptr_overflow ||
        c->opts.sanitize_bool || !BE(c)->conv || !BE(c)->conv->int_arg_reg_count ||
        BE(c)->conv->int_arg_regs[0] != 7 /* rdi */) return false;

    const Instr *ir = ir_get_buffer(c);
    size_t n = ir_get_count(c), i = 0;
    const Opcode entry_ops[] = {
        OP_PARAM_SAVE_INT, OP_LABEL, OP_MOV, OP_SEXT32, OP_CMP, OP_JCOND,
        OP_MOV, OP_SEXT32, OP_MOV_REG, OP_JMP, OP_LABEL,
    };
    const Instr *entry[sizeof(entry_ops) / sizeof(entry_ops[0])];
    for (size_t k = 0; k < sizeof(entry_ops) / sizeof(entry_ops[0]); ++k) {
        entry[k] = x86_base_next(ir, n, &i);
        if (!entry[k] || entry[k]->op != entry_ops[k]) return false;
    }
    const Instr *save = entry[0], *first = entry[2], *sx = entry[3], *cmp = entry[4];
    const Instr *branch = entry[5], *load = entry[6], *extend = entry[7], *move = entry[8];
    uint16_t slow = entry[10]->label_idx, join = entry[9]->label_idx;
    uint16_t end = c->lowering.epilogue_label;
    if (save->imm != 0 || save->imm64 <= 0 || save->imm64 > INT32_MAX ||
        first->temp_src1 != TEMP_NONE || first->width || first->imm64 != -save->imm64 ||
        sx->temp_src1 != first->temp_dest || sx->imm64 ||
        cmp->temp_src1 != sx->temp_dest || cmp->temp_src2 != TEMP_NONE ||
        cmp->width || cmp->imm64 < INT32_MIN || cmp->imm64 > INT32_MAX ||
        cmp->flags_out != REG_FLAGS || branch->flags_in != REG_FLAGS || branch->cond != CC_GE ||
        load->temp_src1 != TEMP_NONE || load->width || load->imm64 != -save->imm64 ||
        extend->temp_src1 != load->temp_dest || extend->imm64 ||
        move->temp_src1 != extend->temp_dest || move->width ||
        branch->label_idx != slow || slow == join || slow == end || join == end ||
        entry[1]->label_idx == slow || entry[1]->label_idx == join || entry[1]->label_idx == end)
        return false;

    const Instr *x;
    unsigned calls = 0;
    while ((x = x86_base_next(ir, n, &i)) && x->op != OP_LABEL) {
        switch (x->op) {
        case OP_MOV: case OP_MOV_REG: case OP_MOV_MEM: case OP_MOV_IMM:
        case OP_SEXT32: case OP_ADD: case OP_SUB:
            break;
        case OP_CALL:
            if (!x->imm64 || x->temp_dest != 1 || x->call_fp_regs || x->call_ret_size ||
                strcmp((const char *)(intptr_t)x->imm64, zero_cc_fn_emit_symbol(fn)) != 0)
                return false;
            ++calls;
            break;
        default:
            return false;
        }
    }
    if (calls != 2 || !x || x->label_idx != join) return false;
    x = x86_base_next(ir, n, &i);
    if (!x || x->op != OP_MOV_REG || x->temp_dest != VREG_0 ||
        x->temp_src1 != move->temp_dest || x->width) return false;
    x = x86_base_next(ir, n, &i);
    if (x && x->op == OP_JMP) {
        if (x->label_idx != end) return false;
        x = x86_base_next(ir, n, &i);
    }
    if (!x || x->op != OP_LABEL || x->label_idx != end) return false;
    while ((x = x86_base_next(ir, n, &i))) {
        if (x->op != OP_CALLEE_SAVE_STORES && x->op != OP_CALLEE_SAVE_LOADS) return false;
    }
    *bound = (int32_t)cmp->imm64;
    return true;
}

static void x86_emit_recursive_base(ZeroCCCompiler *c, int32_t bound) {
    if (c->asm_st.emit) {
        FILE *out = c->asm_st.out ? c->asm_st.out : stdout;
        size_t f = c->lowering.current_func_idx;
        fprintf(out, "\tcmpl\t$%d, %%edi\n\tjge\t.Lzc_rec_frame_%zu\n"
                     "\tmovslq\t%%edi, %%rax\n\tret\n.Lzc_rec_frame_%zu:\n", bound, f, f);
    } else {
        /* cmp imm,edi; jge +4; movsxd rax,edi; ret. Only caller-saved
         * rax and flags change on the fast edge; no stack slot is touched. */
        if (bound >= INT8_MIN && bound <= INT8_MAX) {
            me_emit_u8(c, 0x83);
            me_emit_u8(c, 0xff);
            me_emit_u8(c, (uint8_t)bound);
        } else {
            me_emit_u8(c, 0x81);
            me_emit_u8(c, 0xff);
            me_emit_u32(c, (uint32_t)bound);
        }
        const uint8_t tail[] = {0x7d, 4, 0x48, 0x63, 0xc7, 0xc3};
        me_emit_bytes(c, tail, sizeof(tail));
    }
}

#endif
