#ifndef ZERO_CC_X86_SHRINK_WRAP_H
#define ZERO_CC_X86_SHRINK_WRAP_H

#include "zero_cc/ir/machine_emitter.h"
#include "zero_cc/ir/lowering/x86_recursive_base.h"

/* No general CFG rewrite: match a signed one-argument guard, an immediate
 * return, and a straight-line framed arm. The first operation in the framed
 * arm must reload the same argument into the only temp defined by the test.
 * It cannot observe that temp's previous value or branch back to the test.
 * Match after regalloc and leave all instruction indexes intact. */
static bool x86_shrink_wrap(ZeroCCCompiler *c, const ZeroCCFunction *fn,
                           bool is_ms_fn, uint32_t *result) {
    if (c->tgt.isa != ISA_X86_64 || c->opts.opt_level < OPT_LEVEL_O2 ||
        c->is_win64_abi || is_ms_fn || !fn || fn->is_ms_abi || fn->is_nested ||
        fn->is_interrupt || fn->is_variadic || fn->noreturn || fn->returns_struct ||
        fn->param_count != 1 || !fn->param_types || fn->param_types[0].tag != TYPE_INT32 ||
        fn->param_types[0].size != 4 || fn->param_types[0].is_volatile ||
        fn->param_types[0].is_atomic || fn->param_types[0].is_complex ||
        fn->return_type.tag != TYPE_INT64 || fn->return_type.is_complex ||
        fn->return_type.size != 8 || fn->nl_label_count || c->label_patcher.user_label_count ||
        c->dwarf.enabled || c->opts.omit_frame_pointer == 0 || c->lto_mode ||
        c->lowering.is_frameless || !c->lowering.omit_frame_pointer ||
        c->lowering.has_frame_address || c->lowering.incoming_stack_args ||
        c->lowering.has_stack_protector || c->lowering.sp_snap_off ||
        c->lowering.static_local_rt_off || c->lowering.frame_align ||
        c->opts.profile_generate || c->opts.profile_use || c->opts.sanitize_address ||
        c->opts.sanitize_overflow || c->opts.sanitize_null || c->opts.sanitize_vla_bound ||
        c->opts.sanitize_ptr_overflow || c->opts.sanitize_bool ||
        !BE(c)->conv || !BE(c)->conv->int_arg_reg_count ||
        BE(c)->conv->int_arg_regs[0] != 7 /* rdi */) return false;

    const Instr *ir = ir_get_buffer(c);
    size_t n = ir_get_count(c), i = 0;
    const Opcode ops[] = {OP_PARAM_SAVE_INT, OP_LABEL, OP_MOV, OP_SEXT32, OP_CMP,
                          OP_JCOND, OP_MOV_IMM, OP_MOV_REG, OP_JMP, OP_LABEL};
    const Instr *entry[sizeof(ops) / sizeof(ops[0])];
    for (size_t k = 0; k < sizeof(ops) / sizeof(ops[0]); ++k) {
        entry[k] = x86_base_next(ir, n, &i);
        if (!entry[k] || entry[k]->op != ops[k]) return false;
    }

    const Instr *save = entry[0], *load = entry[2], *extend = entry[3], *cmp = entry[4];
    const Instr *branch = entry[5], *value = entry[6], *ret = entry[7];
    uint32_t t = load->temp_dest;
    uint16_t end = c->lowering.epilogue_label, start = entry[1]->label_idx;
    uint16_t framed = entry[9]->label_idx;
    if (save->imm != 0 || save->imm64 <= 0 || save->imm64 > INT32_MAX ||
        !zc_temp_is_user(t) || load->temp_src1 != TEMP_NONE || load->temp_src2 != TEMP_NONE ||
        load->width || load->imm64 != -save->imm64 || extend->temp_src1 != t ||
        extend->temp_dest != t || extend->imm64 || cmp->temp_dest != TEMP_NONE ||
        cmp->temp_src1 != t || cmp->temp_src2 != TEMP_NONE || cmp->width || cmp->imm64 ||
        cmp->flags_out != REG_FLAGS || branch->flags_in != REG_FLAGS || branch->cond != CC_GE ||
        branch->temp_src1 != t || branch->temp_src2 != TEMP_NONE || branch->imm64 ||
        branch->label_idx != framed || framed == end || start == end || start == framed ||
        !zc_temp_is_user(value->temp_dest) || value->width || value->imm64 < 0 || value->imm64 > UINT32_MAX ||
        ret->width || ret->temp_src1 != value->temp_dest || ret->temp_dest != VREG_0 ||
        entry[8]->label_idx != end) return false;

    /* Only the framed arm reaches this parameter reload. Allow additional
     * consecutive labels but no second way into the guard or fast return. */
    const Instr *x = x86_base_next(ir, n, &i);
    while (x && x->op == OP_LABEL) {
        if (x->label_idx == start || x->label_idx == end || x->label_idx == framed) return false;
        x = x86_base_next(ir, n, &i);
    }
    if (!x || x->op != OP_MOV || x->temp_dest != t || x->temp_src1 != TEMP_NONE ||
        x->temp_src2 != TEMP_NONE || x->width || x->imm64 != load->imm64) return false;

    unsigned calls = 0;
    for (x = x86_base_next(ir, n, &i); x && x->op != OP_LABEL;
         x = x86_base_next(ir, n, &i)) {
        /* No op here can consume the moved comparison's flags. In particular,
         * no indirect jumps, asm, vector ops or return-address builtins. */
        switch (x->op) {
        case OP_MOV: case OP_MOV_REG: case OP_MOV_MEM: case OP_MOV_IMM:
        case OP_SEXT32: case OP_ADD: case OP_SUB:
        case OP_CALL_ARG: case OP_CALL_FPSLOT: case OP_CALL_RANGE:
            break;
        case OP_CALL:
            if (!x->imm64 || x->call_fp_regs || x->call_ret_size) return false;
            ++calls;
            break;
        case OP_JMP:
            if (x->label_idx != end) return false;
            break;
        default:
            return false;
        }
    }
    if (!calls || !x || x->label_idx != end) return false;
    while ((x = x86_base_next(ir, n, &i))) {
        if (x->op != OP_CALLEE_SAVE_STORES && x->op != OP_CALLEE_SAVE_LOADS) return false;
    }

    /* Remove just the guard and the immediate return. Keep the parameter
     * save, labels and entire slow arm with their original allocations. */
    *result = (uint32_t)value->imm64;
    for (size_t j = (size_t)(load - ir); j < (size_t)(entry[9] - ir); ++j)
        ir_get(c, j)->op = OP_DEAD;
    c->ir.cfg_version++;
    return true;
}

static void x86_emit_shrink_wrap(ZeroCCCompiler *c, uint32_t result) {
    if (c->asm_st.emit) {
        FILE *out = c->asm_st.out ? c->asm_st.out : stdout;
        size_t f = c->lowering.current_func_idx;
        fprintf(out, "\ttestl\t%%edi, %%edi\n\tjns\t.Lzc_wrapped_frame_%zu\n", f);
        if (result == 0) fprintf(out, "\txorl\t%%eax, %%eax\n");
        else fprintf(out, "\tmovl\t$%u, %%eax\n", result);
        fprintf(out, "\tret\n.Lzc_wrapped_frame_%zu:\n", f);
    } else {
        /* test edi,edi; jns over the fast return; xor eax,eax or mov imm,eax; ret. */
        const uint8_t test[] = {0x85, 0xff, 0x79, result == 0 ? 3 : 6};
        me_emit_bytes(c, test, sizeof(test));
        if (result == 0) {
            me_emit_u8(c, 0x31);
            me_emit_u8(c, 0xc0);
        } else {
            me_emit_u8(c, 0xb8);
            me_emit_u32(c, result);
        }
        me_emit_u8(c, 0xc3);
    }
}

#endif
