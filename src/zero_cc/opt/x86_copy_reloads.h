#ifndef ZERO_CC_X86_COPY_RELOADS_H
#define ZERO_CC_X86_COPY_RELOADS_H

/* Sprint 658: retain the four incoming arguments in caller-saved registers
 * in the closed 650/653 copy loop. This late pass only accepts the complete
 * allocated shape below: it makes no inference about unrelated stack slots,
 * extra uses, instruction-local scratch registers or other entry paths. */
enum CopyReloadStep {
    CR_SAVE_D, CR_SAVE_S, CR_SAVE_N, CR_SAVE_K, CR_ENTRY,
    CR_ZERO, CR_INIT, CR_HEAD, CR_LD_N, CR_SX_N, CR_CMP, CR_BRANCH,
    CR_LD_S, CR_IX_S, CR_READ, CR_SX_VALUE, CR_LD_K, CR_SX_K,
    CR_MUL, CR_ADD, CR_LD_D, CR_IX_D, CR_WRITE, CR_LATCH, CR_INC,
    CR_BACK, CR_EXIT, CR_EPILOGUE, CR_CSR_STORE, CR_CSR_LOAD, CR_COUNT
};

static bool copy_reload_shape(ZeroCCCompiler *c, size_t at[CR_COUNT]) {
    static const Opcode ops[CR_COUNT] = {
        OP_PARAM_SAVE_INT, OP_PARAM_SAVE_INT, OP_PARAM_SAVE_INT, OP_PARAM_SAVE_INT, OP_LABEL,
        OP_MOV_IMM, OP_MOV_REG, OP_LABEL, OP_MOV, OP_SEXT32, OP_CMP, OP_JCOND,
        OP_MOV, OP_SEXT32, OP_LOAD_32, OP_SEXT32, OP_MOV, OP_SEXT32,
        OP_MUL, OP_ADD, OP_MOV, OP_SEXT32, OP_STORE_32, OP_LABEL, OP_ADD,
        OP_JMP, OP_LABEL, OP_LABEL, OP_CALLEE_SAVE_STORES, OP_CALLEE_SAVE_LOADS,
    };
    size_t n = 0;
    for (size_t i = 0; i < ir_get_count(c); ++i) {
        Opcode op = ir_get(c, i)->op;
        if (op == OP_NOP || op == OP_DEAD) continue;
        if (n == CR_COUNT || ops[n] != op) return false;
        at[n++] = i;
    }
    return n == CR_COUNT;
}

static bool copy_reload_params(ZeroCCCompiler *c) {
    const ISACallingConvention *conv = BE(c) ? BE(c)->conv : NULL;
    size_t fn_idx = c->lowering.current_func_idx;
    if (c->is_win64_abi || c->dwarf.enabled || c->lowering.has_stack_protector ||
        c->lowering.has_frame_address || c->lowering.frame_align || c->lowering.sp_snap_off ||
        c->lowering.static_local_rt_off || c->opts.profile_generate ||
        c->opts.sanitize_address || c->opts.sanitize_overflow || c->opts.sanitize_null ||
        c->opts.sanitize_ptr_overflow || c->opts.sanitize_vla_bound || c->opts.sanitize_bool ||
        c->label_patcher.user_label_count || !conv || conv->int_arg_reg_count < 4 ||
        conv->int_arg_regs[0] != 7 || conv->int_arg_regs[1] != 6 ||
        conv->int_arg_regs[2] != 2 || conv->int_arg_regs[3] != 1 ||
        fn_idx >= c->syms.function_count) return false;
    const ZeroCCFunction *fn = &c->syms.functions[fn_idx];
    if (fn->is_ms_abi || fn->is_nested || fn->is_variadic || fn->is_interrupt || fn->nl_label_count ||
        fn->return_type.tag != TYPE_VOID || fn->param_count != 4 || !fn->param_types) return false;
    for (int k = 0; k < 4; ++k) {
        const ZeroCCType *t = &fn->param_types[k];
        if (t->tag != (k < 2 ? TYPE_PTR : TYPE_INT32) || t->size != (k < 2 ? 8u : 4u) ||
            t->is_volatile || t->is_atomic) return false;
    }
    return true;
}

static bool copy_reload_slot(ZeroCCCompiler *c, const size_t at[CR_COUNT],
                             int k, enum CopyReloadStep step) {
    const Instr *save = ir_get(c, at[k]), *load = ir_get(c, at[step]);
    int64_t offset = save->imm64;
    if (save->imm != k || offset < 8 || offset > INT32_MAX || offset % 8 ||
        load->temp_src1 != TEMP_NONE || load->temp_src2 != TEMP_NONE ||
        load->imm64 != -offset || load->width ||
        column_phys(&c->regalloc, load->temp_dest, REG_CLASS_GPR) < 0) return false;
    for (int j = 0; j < k; ++j) {
        if (ir_get(c, at[j])->imm64 == offset) return false;
    }
    return true;
}

static bool copy_reload_registers(ZeroCCCompiler *c, const size_t at[CR_COUNT]) {
    /* RAX/RCX/R8/R9 will hold n/k/s/d. The remaining exact operations
     * carry no hidden GPR clobbers (small immediate ADD, two-operand IMUL,
     * simple moves and CMP, direct jumps, indexed MOVL). Decline any
     * live/spilled operand that could touch those four registers. */
    const unsigned keep = (1u << 0) | (1u << 1) | (1u << 8) | (1u << 9);
    for (int k = CR_ZERO; k < CR_BACK; ++k) {
        if (k == CR_HEAD || k == CR_LATCH || k == CR_LD_N || k == CR_SX_N ||
            k == CR_LD_S || k == CR_LD_K || k == CR_SX_K || k == CR_LD_D) continue;
        const Instr *x = ir_get(c, at[k]);
        const uint32_t regs[] = {x->temp_dest, x->temp_src1, x->temp_src2};
        for (unsigned j = 0; j < 3; ++j) {
            if ((j == 1 && k == CR_READ) || (j == 2 && (k == CR_WRITE || k == CR_CMP ||
                 k == CR_BRANCH || k == CR_MUL)) || regs[j] == TEMP_NONE) continue;
            int r = column_phys(&c->regalloc, regs[j], REG_CLASS_GPR);
            if (r < 0 || r == X86_RSP || (keep & (1u << r))) return false;
        }
        if (k == CR_READ || k == CR_WRITE) {
            if (x->imm < 1 || x->imm > 16 || (keep & (1u << (x->imm - 1)))) return false;
        }
        if ((k == CR_ADD || k == CR_INC) && (x->temp_src2 != TEMP_NONE || x->imm64 != 1)) return false;
    }
    return true;
}

static void copy_reload_apply(ZeroCCCompiler *c) {
    size_t at[CR_COUNT];
    if (!copy_reload_params(c) || !copy_reload_shape(c, at) || !copy_reload_registers(c, at) ||
        !copy_reload_slot(c, at, CR_SAVE_D, CR_LD_D) || !copy_reload_slot(c, at, CR_SAVE_S, CR_LD_S) ||
        !copy_reload_slot(c, at, CR_SAVE_N, CR_LD_N) || !copy_reload_slot(c, at, CR_SAVE_K, CR_LD_K)) return;
    Instr *cmp = ir_get(c, at[CR_CMP]), *branch = ir_get(c, at[CR_BRANCH]);
    Instr *mul = ir_get(c, at[CR_MUL]);
    Instr *read = ir_get(c, at[CR_READ]), *write = ir_get(c, at[CR_WRITE]);
    const Instr *n = ir_get(c, at[CR_SX_N]), *k = ir_get(c, at[CR_SX_K]);
    if (cmp->temp_src2 != n->temp_dest || branch->temp_src2 != n->temp_dest ||
        mul->temp_src2 != k->temp_dest || n->imm64 || k->imm64 ||
        read->temp_src1 != ir_get(c, at[CR_LD_S])->temp_dest ||
        write->temp_src2 != ir_get(c, at[CR_LD_D])->temp_dest ||
        n->temp_src1 != ir_get(c, at[CR_LD_N])->temp_dest ||
        k->temp_src1 != ir_get(c, at[CR_LD_K])->temp_dest) return;
    size_t first;
    if (!row_single_use(c, at[CR_LD_D], at[CR_WRITE]) ||
        !row_single_use(c, at[CR_LD_S], at[CR_READ]) ||
        !row_single_use(c, at[CR_LD_N], at[CR_SX_N]) ||
        !row_single_use(c, at[CR_LD_K], at[CR_SX_K]) ||
        !row_single_use(c, at[CR_SX_K], at[CR_MUL]) ||
        cfg_temp_reaching_use_count(c, at[CR_SX_N], n->temp_dest, &first, NULL) != 2 ||
        first != at[CR_CMP]) return;

    /* The only reads of the four distinct frame slots are removed; no
     * address escapes or other memory operations are in this shape. Save
     * the arguments directly to their dedicated registers at the same
     * entry positions. Extend only the two signed int inputs, just once. */
    const uint32_t args[] = {VREG_7, VREG_6, VREG_2, VREG_1};
    const uint32_t home[] = {VREG_9, VREG_8, VREG_0, VREG_1};
    for (int i = 0; i < 4; ++i) {
        Instr *x = ir_get(c, at[i]);
        x->op = i < 2 ? OP_MOV_REG : OP_SEXT32;
        x->temp_dest = home[i];
        x->temp_src1 = args[i];
        x->temp_src2 = TEMP_NONE;
        x->imm = x->imm64 = 0;
    }
    cmp->temp_src2 = branch->temp_src2 = VREG_0;
    mul->temp_src2 = VREG_1;
    read->temp_src1 = VREG_8;
    write->temp_src2 = VREG_9;
    const enum CopyReloadStep remove[] = {CR_LD_N, CR_SX_N, CR_LD_K, CR_SX_K, CR_LD_S, CR_LD_D};
    for (unsigned i = 0; i < sizeof(remove) / sizeof(remove[0]); ++i) ir_get(c, at[remove[i]])->op = OP_DEAD;
}

#endif
