#ifndef ZERO_CC_IR_EMIT_INLINE_H
#define ZERO_CC_IR_EMIT_INLINE_H

/* IR insert/emit helper declarations and static inline emitters (split from ir.h). */
#include "zero_cc/ir/ir.h"

/* Helper: Insert MOV_IMM at index */
static inline void ir_insert_mov_imm(ZeroCCCompiler *c, size_t idx, uint32_t temp_dest, int64_t imm) {
    ir_insert_at(c, idx, (Instr){.op = OP_MOV_IMM, .temp_dest = temp_dest, .temp_src1= TEMP_NONE, .temp_src2= TEMP_NONE, .imm = (int16_t)imm, .imm64 = imm, .label_idx = 0});
}

/* Helper: Insert MOV_REG at index */
static inline void ir_insert_mov_reg(ZeroCCCompiler *c, size_t idx, uint32_t temp_dest, uint32_t temp_src) {
    ir_insert_at(c, idx, (Instr){.op = OP_MOV_REG, .temp_dest = temp_dest, .temp_src1 = temp_src, .temp_src2= TEMP_NONE, .imm = 0, .label_idx = 0});
}

/* Helper: Insert ADD at index */
static inline void ir_insert_add(ZeroCCCompiler *c, size_t idx, uint32_t temp_dest, uint32_t temp_src1, uint32_t temp_src2) {
    ir_insert_at(c, idx, (Instr){.op = OP_ADD, .temp_dest = temp_dest, .temp_src1 = temp_src1, .temp_src2 = temp_src2, .imm = 0, .label_idx = 0});
}

/* Helper: Insert LABEL at index */
static inline void ir_insert_label(ZeroCCCompiler *c, size_t idx, uint16_t label_idx) {
    ir_insert_at(c, idx, (Instr){.op = OP_LABEL, .temp_dest= TEMP_NONE, .temp_src1= TEMP_NONE, .temp_src2= TEMP_NONE, .cond = 0, .flags_out = 0xFF, .flags_in = 0xFF, .imm = 0, .imm64 = 0, .label_idx = label_idx});
}

/* The static chain occupies a private register, not a public GP or FP lane. */
#define ZC_CALL_ARG_CHAIN 4

/* Emit a call-argument pseudo-instruction (Sprint 151c). Emitted immediately
 * after OP_CALL/OP_SYSCALL/OP_CLONE, one per argument beyond the first two.
 * `is_fp`: 0=integer, 1=FP, 2=indirect callee, 3=sret, 4=static chain. `stack_pos`: position
 * in the combined stack-arg list, or 255 for a register argument. */
static inline void ir_emit_call_arg(ZeroCCCompiler *c, uint32_t arg_temp, int is_fp, uint8_t stack_pos) {
    ir_emit(c, (Instr){.op = OP_CALL_ARG, .temp_dest= TEMP_NONE, .temp_src1 = arg_temp,
                       .temp_src2= TEMP_NONE, .cond = (uint8_t)is_fp,
                       .width = stack_pos, .imm = 0, .imm64 = 0, .label_idx = 0});
}

static inline void ir_emit_call_fpslot(ZeroCCCompiler *c, uint8_t vkind, int32_t frame_off) {
    ir_emit(c, (Instr){.op = OP_CALL_FPSLOT, .temp_dest = TEMP_NONE, .temp_src1 = TEMP_NONE,
                       .temp_src2 = TEMP_NONE, .cond = vkind,
                       .flags_out = 0xFF, .flags_in = 0xFF,
                       .width = 0, .imm = 0, .imm64 = (int64_t)frame_off, .label_idx = 0});
}

static inline void ir_emit_call_range(ZeroCCCompiler *c, uint8_t range_pos, int16_t range_count, int32_t frame_off) {
    ir_emit(c, (Instr){.op = OP_CALL_RANGE, .temp_dest = TEMP_NONE, .temp_src1 = TEMP_NONE,
                       .temp_src2 = TEMP_NONE, .cond = 0,
                       .flags_out = 0xFF, .flags_in = 0xFF,
                       .width = range_pos, .imm = range_count, .imm64 = (int64_t)frame_off, .label_idx = 0});
}

/* Helper functions for common patterns */
static inline void ir_emit_mov_imm(ZeroCCCompiler *c, uint32_t temp_dest, int64_t imm) {
    ir_emit(c, (Instr){.op = OP_MOV_IMM, .temp_dest = temp_dest, .temp_src1= TEMP_NONE, .temp_src2= TEMP_NONE, .imm = (int16_t)imm, .imm64 = imm, .label_idx = 0});
}

static inline void ir_emit_add(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src1, uint32_t temp_src2) {
    ir_emit(c, (Instr){.op = OP_ADD, .temp_dest = temp_dest, .temp_src1 = temp_src1, .temp_src2 = temp_src2, .imm = 0, .label_idx = 0});
}

static inline void ir_emit_sub(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src1, uint32_t temp_src2) {
    ir_emit(c, (Instr){.op = OP_SUB, .temp_dest = temp_dest, .temp_src1 = temp_src1, .temp_src2 = temp_src2, .imm = 0, .label_idx = 0});
}

static inline void ir_emit_mul(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src1, uint32_t temp_src2) {
    ir_emit(c, (Instr){.op = OP_MUL, .temp_dest = temp_dest, .temp_src1 = temp_src1, .temp_src2 = temp_src2, .imm = 0, .label_idx = 0});
}

/* Label and jump instructions */
/* Defined in ir.c */
extern void ir_emit_label(ZeroCCCompiler *c, uint16_t label_idx);
extern void ir_emit_jmp(ZeroCCCompiler *c, uint16_t label_idx);
extern void ir_emit_je(ZeroCCCompiler *c, uint32_t temp_cond, uint16_t label_idx);
extern void ir_emit_jcond(ZeroCCCompiler *c, uint32_t temp_cond, uint16_t label_idx);
extern void ir_emit_jne(ZeroCCCompiler *c, uint32_t temp_cond, uint16_t label_idx);
extern void ir_emit_jmp_label(ZeroCCCompiler *c, uint16_t label_idx);

static inline void ir_emit_ret(ZeroCCCompiler *c) {
    ir_emit(c, (Instr){.op = OP_RET, .temp_dest= TEMP_NONE, .temp_src1= TEMP_NONE, .temp_src2= TEMP_NONE, .imm = 0, .label_idx = 0});
}

/* Emit function prologue (frame_size in imm64) */
static inline void ir_emit_prologue(ZeroCCCompiler *c, int64_t frame_size) {
    ir_emit(c, (Instr){.op = OP_PROLOGUE, .temp_dest= TEMP_NONE, .temp_src1= TEMP_NONE, .temp_src2= TEMP_NONE, .imm = 0, .imm64 = frame_size, .label_idx = 0});
}

/* Emit function epilogue */
static inline void ir_emit_epilogue(ZeroCCCompiler *c) {
    ir_emit(c, (Instr){.op = OP_EPILOGUE, .temp_dest= TEMP_NONE, .temp_src1= TEMP_NONE, .temp_src2= TEMP_NONE, .imm = 0, .label_idx = 0});
}

/* Emit AddressSanitizer memory access check */
void ir_emit_asan_check(ZeroCCCompiler *c, uint32_t addr_temp, uint32_t size, int is_write);

static inline void ir_emit_param_save_int(ZeroCCCompiler *c, int reg_idx, int32_t offset) {
    ir_emit(c, (Instr){.op = OP_PARAM_SAVE_INT, .temp_dest= TEMP_NONE, .temp_src1= TEMP_NONE, .temp_src2= TEMP_NONE, .imm = (int16_t)reg_idx, .imm64 = (int64_t)offset, .label_idx = 0});
}

static inline void ir_emit_param_save_fp(ZeroCCCompiler *c, int reg_idx, int32_t offset, uint8_t is_single) {
    ir_emit(c, (Instr){.op = OP_PARAM_SAVE_FP, .temp_dest= TEMP_NONE, .temp_src1= TEMP_NONE, .temp_src2= TEMP_NONE, .cond = is_single, .imm = (int16_t)reg_idx, .imm64 = (int64_t)offset, .label_idx = 0});
}

static inline void ir_emit_param_load(ZeroCCCompiler *c, int temp_dest, int arg_idx, bool is_fp) {
    ir_emit(c, (Instr){.op = OP_PARAM_LOAD, .temp_dest= (uint32_t)temp_dest, .temp_src1= TEMP_NONE, .temp_src2= TEMP_NONE, .cond = (uint8_t)(is_fp ? 1 : 0), .imm = (int16_t)arg_idx, .imm64 = 0, .label_idx = 0});
}

static inline void ir_emit_variadic_spill(ZeroCCCompiler *c, int param_count, int32_t base_offset) {
    ir_emit(c, (Instr){.op = OP_VARIADIC_SPILL, .temp_dest= TEMP_NONE, .temp_src1= TEMP_NONE, .temp_src2= TEMP_NONE, .imm = (int16_t)param_count, .imm64 = (int64_t)base_offset, .label_idx = 0});
}

/* Emit function call - fn_name stored in imm64 as pointer during lowering.
 * Callers emit OP_CALL_ARG pseudo-instructions after this for args 2+. */
/* Sprint 158: OP_CALL.imm packs the CALLER-STACK positions of argument 0
 * (low byte) and argument 1 (next byte); 255 marks a REGISTER argument.
 * The lowering's main call path packs the real values; every helper that
 * emits an OP_CALL with register-only arguments (VLA struct memcpy, the
 * float-divide runtime calls, bitfield helpers, indirect calls) must set
 * this so the emitters do not misread arg 0/1 as stack-arg chunks (the
 * default imm = 0 reads as slot 0 for both). */
#define IR_CALL_ARG01_REG ((int32_t)(0xFF | (0xFF << 8)))

static inline void ir_emit_call(ZeroCCCompiler *c, const char *fn_name) {
    ir_emit(c, (Instr){.op = OP_CALL, .temp_dest = 0, .temp_src1= TEMP_NONE, .temp_src2= TEMP_NONE, .imm = IR_CALL_ARG01_REG, .imm64 = (int64_t)(intptr_t)fn_name, .label_idx = 0});
}



/* Emit the OS syscall intrinsic. Argument temps (syscall number first, then
 * up to 6 operands) are packed like OP_CALL: temp_dest = arg_count,
 * first two in temp_src1/src2, the rest in OP_CALL_ARG pseudo-instructions.
 * The result is in VREG_0 (the ABI return register). */
static inline void ir_emit_syscall(ZeroCCCompiler *c, int arg_count, const int *arg_temps) {
    ir_emit(c, (Instr){.op = OP_SYSCALL,
                    .temp_dest = (uint32_t)arg_count,
                    .temp_src1 = (arg_count > 0) ? (uint32_t)arg_temps[0] : TEMP_NONE,
                    .temp_src2 = (arg_count > 1) ? (uint32_t)arg_temps[1] : TEMP_NONE,
                    .imm = 0, .imm64 = 0, .label_idx = 0});
    for (int a = 2; a < arg_count; a++) {
        ir_emit_call_arg(c, (uint32_t)arg_temps[a], 0, 255);
    }
}

/* Emit the OS clone intrinsic. Arguments (flags, child_sp, ptid, tls, ctid)
 * are packed like OP_CALL: temp_dest = arg_count, first two in temp_src1/
 * src2, the rest in OP_CALL_ARG pseudo-instructions. */
static inline void ir_emit_clone(ZeroCCCompiler *c, int arg_count, const int *arg_temps) {
    ir_emit(c, (Instr){.op = OP_CLONE,
                    .temp_dest = (uint32_t)arg_count,
                    .temp_src1 = (arg_count > 0) ? (uint32_t)arg_temps[0] : TEMP_NONE,
                    .temp_src2 = (arg_count > 1) ? (uint32_t)arg_temps[1] : TEMP_NONE,
                    .imm = 0, .imm64 = 0, .label_idx = 0});
    for (int a = 2; a < arg_count; a++) {
        ir_emit_call_arg(c, (uint32_t)arg_temps[a], 0, 255);
    }
}

/* Float to int conversion (cvttsd2si) */
static inline void ir_emit_cvttsd2si(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src) {
    ir_emit(c, (Instr){.op = OP_CVTTSD2SI, .temp_dest = temp_dest, .temp_src1 = temp_src, .temp_src2= TEMP_NONE, .imm = 0, .label_idx = 0});
}

/* Int to float conversion (cvtsi2sd) */
static inline void ir_emit_cvtsi2sd(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src) {
    ir_emit(c, (Instr){.op = OP_CVTSI2SD, .temp_dest = temp_dest, .temp_src1 = temp_src, .temp_src2= TEMP_NONE, .imm = 0, .label_idx = 0});
}

/* Scalar single -> double (cvtss2sd; GNU vector float-lane lowering) */
static inline void ir_emit_cvtss2sd(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src) {
    ir_emit(c, (Instr){.op = OP_CVTSS2SD, .temp_dest = temp_dest, .temp_src1 = temp_src, .temp_src2= TEMP_NONE, .imm = 0, .label_idx = 0});
}

/* _Float16 conversions (x86-64 F16C). They reuse OP_CVTSI2SD / OP_CVTTSD2SI with
 * imm == 1 so register classes and optimizer handling stay identical:
 *   half -> double: xmm dest = (double)(binary16 bits in the low 16 of the GPR src)
 *   double -> half: GPR dest = binary16 bits (round-to-nearest-even via float) */
static inline void ir_emit_cvth2d(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src) {
    ir_emit(c, (Instr){.op = OP_CVTSI2SD, .temp_dest = temp_dest, .temp_src1 = temp_src, .temp_src2= TEMP_NONE, .imm = 1, .label_idx = 0});
}
static inline void ir_emit_cvtd2h(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src) {
    ir_emit(c, (Instr){.op = OP_CVTTSD2SI, .temp_dest = temp_dest, .temp_src1 = temp_src, .temp_src2= TEMP_NONE, .imm = 1, .label_idx = 0});
}
/* Scalar double -> single (cvtsd2ss; GNU vector float-lane lowering) */
static inline void ir_emit_cvtsd2ss(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src) {
    ir_emit(c, (Instr){.op = OP_CVTSD2SS, .temp_dest = temp_dest, .temp_src1 = temp_src, .temp_src2= TEMP_NONE, .imm = 0, .label_idx = 0});
}

static inline void ir_emit_load_16(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src) {
    ir_emit(c, (Instr){.op = OP_LOAD_16, .temp_dest = temp_dest, .temp_src1 = temp_src, .temp_src2= TEMP_NONE, .imm = 0, .label_idx = 0});
}

static inline void ir_emit_load_32(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src) {
    ir_emit(c, (Instr){.op = OP_LOAD_32, .temp_dest = temp_dest, .temp_src1 = temp_src, .temp_src2= TEMP_NONE, .imm = 0, .label_idx = 0});
}

static inline void ir_emit_store_byte(ZeroCCCompiler *c, uint32_t temp_val, uint32_t temp_addr) {
    ir_emit(c, (Instr){.op = OP_STORE_BYTE, .temp_dest= TEMP_NONE, .temp_src1 = temp_val, .temp_src2 = temp_addr, .imm = 0, .label_idx = 0});
}

static inline void ir_emit_store_16(ZeroCCCompiler *c, uint32_t temp_val, uint32_t temp_addr) {
    ir_emit(c, (Instr){.op = OP_STORE_16, .temp_dest= TEMP_NONE, .temp_src1 = temp_val, .temp_src2 = temp_addr, .imm = 0, .label_idx = 0});
}

static inline void ir_emit_store_32(ZeroCCCompiler *c, uint32_t temp_val, uint32_t temp_addr) {
    ir_emit(c, (Instr){.op = OP_STORE_32, .temp_dest= TEMP_NONE, .temp_src1 = temp_val, .temp_src2 = temp_addr, .imm = 0, .label_idx = 0});
}

static inline void ir_emit_store_64(ZeroCCCompiler *c, uint32_t temp_val, uint32_t temp_addr) {
    ir_emit(c, (Instr){.op = OP_STORE_64, .temp_dest= TEMP_NONE, .temp_src1 = temp_val, .temp_src2 = temp_addr, .imm = 0, .label_idx = 0});
}

static inline void ir_emit_vla_alloc(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_size) {
    ir_emit(c, (Instr){.op = OP_VLA_ALLOC, .temp_dest = temp_dest, .temp_src1 = temp_size, .temp_src2= TEMP_NONE, .imm = 0, .label_idx = 0});
}

/* Emit callee-saved register stores (after register allocation) */
static inline void ir_emit_callee_save_stores(ZeroCCCompiler *c, uint32_t callee_save_mask) {
    ir_emit(c, (Instr){.op = OP_CALLEE_SAVE_STORES, .temp_dest= TEMP_NONE, .temp_src1= TEMP_NONE, .temp_src2= TEMP_NONE, .imm = (int16_t)(callee_save_mask & 0xFFFF), .imm64 = callee_save_mask, .label_idx = 0});
}

/* Emit callee-saved register loads (after register allocation) */
static inline void ir_emit_callee_save_loads(ZeroCCCompiler *c, uint32_t callee_save_mask) {
    ir_emit(c, (Instr){.op = OP_CALLEE_SAVE_LOADS, .temp_dest= TEMP_NONE, .temp_src1= TEMP_NONE, .temp_src2= TEMP_NONE, .imm = (int16_t)(callee_save_mask & 0xFFFF), .imm64 = callee_save_mask, .label_idx = 0});
}

/* Sprint 1392: an atomic's old value needs re-extension to its type when
 * narrower than a word, and for 32-bit words on riscv64 (lr.w and amo.w
 * sign-extend even for unsigned objects). */
bool zc_atomic_narrow_width(const ZeroCCCompiler *c, int width);
/* Sprint 1392 (atomic_compound.c): sub-word helpers. */
bool zc_atomic_riscv_subword(ZeroCCCompiler *c, int op, uint32_t dest, uint32_t addr,
                             uint32_t expected, uint32_t val, int width);
uint32_t zc_atomic_narrow_expected(ZeroCCCompiler *c, uint32_t expected, int width);

static inline void ir_emit_atomic_xadd(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_addr, uint32_t temp_val, int16_t width) {
    if (width < 4 && zc_atomic_riscv_subword(c, OP_ATOMIC_XADD, temp_dest, temp_addr, 0, temp_val, width)) return;
    ir_emit(c, (Instr){.op = OP_ATOMIC_XADD, .temp_dest = temp_dest, .temp_src1 = temp_addr, .temp_src2 = temp_val, .imm = width, .label_idx = 0});
}

static inline void ir_emit_atomic_cmpxchg(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_addr, uint32_t temp_expected, uint32_t temp_desired, int16_t width) {
    if (zc_atomic_narrow_width(c, width)) {
        temp_expected = zc_atomic_narrow_expected(c, temp_expected, width);
        if (zc_atomic_riscv_subword(c, OP_ATOMIC_CMPXCHG, temp_dest, temp_addr, temp_expected, temp_desired, width)) return;
    }
    ir_emit(c, (Instr){.op = OP_ATOMIC_CMPXCHG, .temp_dest = temp_dest, .temp_src1 = temp_addr, .temp_src2 = temp_desired, .imm = width, .imm64 = (int64_t)temp_expected, .label_idx = 0});
}

static inline void ir_emit_atomic_cmpxchg_bool(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_addr, uint32_t temp_expected, uint32_t temp_desired, int16_t width) {
    if (zc_atomic_narrow_width(c, width)) {
        temp_expected = zc_atomic_narrow_expected(c, temp_expected, width);
        if (zc_atomic_riscv_subword(c, OP_ATOMIC_CMPXCHG_BOOL, temp_dest, temp_addr, temp_expected, temp_desired, width)) return;
    }
    ir_emit(c, (Instr){.op = OP_ATOMIC_CMPXCHG_BOOL, .temp_dest = temp_dest, .temp_src1 = temp_addr, .temp_src2 = temp_desired, .imm = width, .imm64 = (int64_t)temp_expected, .label_idx = 0});
}

static inline void ir_emit_atomic_or(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_addr, uint32_t temp_val, int16_t width) {
    if (width < 4 && zc_atomic_riscv_subword(c, OP_ATOMIC_OR, temp_dest, temp_addr, 0, temp_val, width)) return;
    ir_emit(c, (Instr){.op = OP_ATOMIC_OR, .temp_dest = temp_dest, .temp_src1 = temp_addr, .temp_src2 = temp_val, .imm = width, .label_idx = 0});
}
static inline void ir_emit_atomic_and(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_addr, uint32_t temp_val, int16_t width) {
    if (width < 4 && zc_atomic_riscv_subword(c, OP_ATOMIC_AND, temp_dest, temp_addr, 0, temp_val, width)) return;
    ir_emit(c, (Instr){.op = OP_ATOMIC_AND, .temp_dest = temp_dest, .temp_src1 = temp_addr, .temp_src2 = temp_val, .imm = width, .label_idx = 0});
}
static inline void ir_emit_atomic_xor(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_addr, uint32_t temp_val, int16_t width) {
    if (width < 4 && zc_atomic_riscv_subword(c, OP_ATOMIC_XOR, temp_dest, temp_addr, 0, temp_val, width)) return;
    ir_emit(c, (Instr){.op = OP_ATOMIC_XOR, .temp_dest = temp_dest, .temp_src1 = temp_addr, .temp_src2 = temp_val, .imm = width, .label_idx = 0});
}
static inline void ir_emit_atomic_xchg(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_addr, uint32_t temp_val, int16_t width) {
    if (width < 4 && zc_atomic_riscv_subword(c, OP_ATOMIC_XCHG, temp_dest, temp_addr, 0, temp_val, width)) return;
    ir_emit(c, (Instr){.op = OP_ATOMIC_XCHG, .temp_dest = temp_dest, .temp_src1 = temp_addr, .temp_src2 = temp_val, .imm = width, .label_idx = 0});
}

static inline void ir_emit_mfence(ZeroCCCompiler *c) {
    ir_emit(c, (Instr){.op = OP_MFENCE, .temp_dest= TEMP_NONE, .temp_src1= TEMP_NONE, .temp_src2= TEMP_NONE, .imm = 0, .label_idx = 0});
}

static inline void ir_emit_trap(ZeroCCCompiler *c) {
    ir_emit(c, (Instr){.op = OP_TRAP, .temp_dest= TEMP_NONE, .temp_src1= TEMP_NONE, .temp_src2= TEMP_NONE, .imm = 0, .label_idx = 0});
}

static inline void ir_emit_semihosting(ZeroCCCompiler *c, int temp_dest, int temp_op, int temp_arg) {
    ir_emit(c, (Instr){.op = OP_SEMIHOSTING, .temp_dest = (uint32_t)temp_dest,
                       .temp_src1 = (uint32_t)temp_op, .temp_src2 = (uint32_t)temp_arg,
                       .cond = 0, .flags_out = 0xFF, .flags_in = 0xFF,
                       .imm = 0, .imm64 = 0, .label_idx = 0});
}

/* Float literal load via RIP-relative (imm64 holds rodata offset) */
static inline void ir_emit_fmov_imm(ZeroCCCompiler *c, uint32_t temp_dest, int64_t rodata_offset) {
    ir_emit(c, (Instr){.op = OP_FMOV_IMM, .temp_dest = temp_dest, .temp_src1= TEMP_NONE, .temp_src2= TEMP_NONE, .imm = 0, .imm64 = rodata_offset, .label_idx = 0});
}

/* Float load from stack (offset may exceed int16 range for large frames) */
static inline void ir_emit_fload(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_base, int offset) {
    ir_emit(c, (Instr){.op = OP_FLOAD, .temp_dest = temp_dest, .temp_src1 = temp_base, .temp_src2= TEMP_NONE, .imm = (int16_t)offset, .imm64 = offset, .label_idx = 0});
}

/* Float store to stack (offset may exceed int16 range for large frames) */
static inline void ir_emit_fstore(ZeroCCCompiler *c, uint32_t temp_src, uint32_t temp_base, int offset) {
    ir_emit(c, (Instr){.op = OP_FSTORE, .temp_dest= TEMP_NONE, .temp_src1 = temp_src, .temp_src2 = temp_base, .imm = (int16_t)offset, .imm64 = offset, .label_idx = 0});
}

static inline void ir_emit_x87_bin_pop(ZeroCCCompiler *c, ZcX87BinOp kind) {
    ir_emit(c, (Instr){.op = OP_X87_BIN_POP, .temp_dest = TEMP_NONE,
        .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE, .imm64 = kind});
}

static inline void ir_emit_x87_cmp_pop2(ZeroCCCompiler *c) {
    ir_emit(c, (Instr){.op = OP_X87_CMP_POP2, .temp_dest = TEMP_NONE,
        .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE, .flags_out = REG_FLAGS, .flags_in = 0xFF});
}

/* x87: round directly to binary32 and pop, with no binary64 intermediate. */
static inline void ir_emit_fstp_m32real(ZeroCCCompiler *c, int offset) {
    ir_emit(c, (Instr){.op = OP_FSTP_M32REAL, .temp_dest = TEMP_NONE,
        .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE, .imm = (int16_t)offset, .imm64 = offset});
}

/* x87: fld m64real [fp + offset] — load 64-bit double as 80-bit extended onto ST0 */
static inline void ir_emit_fld_m64real(ZeroCCCompiler *c, int offset) {
    ir_emit(c, (Instr){.op = OP_FLD_M64REAL, .temp_dest= TEMP_NONE, .temp_src1= TEMP_NONE, .temp_src2= TEMP_NONE, .imm = (int16_t)offset, .imm64 = offset, .label_idx = 0});
}

/* x87: fstp m64real [fp + offset] — store ST0 as 64-bit double, pop */
static inline void ir_emit_fstp_m64real(ZeroCCCompiler *c, int offset) {
    ir_emit(c, (Instr){.op = OP_FSTP_M64REAL, .temp_dest= TEMP_NONE, .temp_src1= TEMP_NONE, .temp_src2= TEMP_NONE, .imm = (int16_t)offset, .imm64 = offset, .label_idx = 0});
}

/* x87: fstp m80real [fp + offset] — store ST0 as 80-bit extended, pop */
static inline void ir_emit_fstp_m80real(ZeroCCCompiler *c, int offset) {
    ir_emit(c, (Instr){.op = OP_FSTP_M80REAL, .temp_dest= TEMP_NONE, .temp_src1= TEMP_NONE, .temp_src2= TEMP_NONE, .imm = (int16_t)offset, .imm64 = offset, .label_idx = 0});
}

/* x87: fld m80real [fp + offset] — load 80-bit extended onto ST0 (Sprint 524) */
static inline void ir_emit_fld_m80real(ZeroCCCompiler *c, int offset) {
    ir_emit(c, (Instr){.op = OP_FLD_M80REAL, .temp_dest= TEMP_NONE, .temp_src1= TEMP_NONE, .temp_src2= TEMP_NONE, .imm = (int16_t)offset, .imm64 = offset, .label_idx = 0});
}

/* Float add: dest = src1 + src2 */
static inline void ir_emit_fadd(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src1, uint32_t temp_src2) {
    ir_emit(c, (Instr){.op = OP_FADD, .temp_dest = temp_dest, .temp_src1 = temp_src1, .temp_src2 = temp_src2, .imm = 0, .label_idx = 0});
}

/* Float sub: dest = src1 - src2 */
static inline void ir_emit_fsub(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src1, uint32_t temp_src2) {
    ir_emit(c, (Instr){.op = OP_FSUB, .temp_dest = temp_dest, .temp_src1 = temp_src1, .temp_src2 = temp_src2, .imm = 0, .label_idx = 0});
}

/* Float mul: dest = src1 * src2 */
static inline void ir_emit_fmul(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src1, uint32_t temp_src2) {
    ir_emit(c, (Instr){.op = OP_FMUL, .temp_dest = temp_dest, .temp_src1 = temp_src1, .temp_src2 = temp_src2, .imm = 0, .label_idx = 0});
}

/* Float div: dest = src1 / src2 */
static inline void ir_emit_fdiv(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src1, uint32_t temp_src2) {
    ir_emit(c, (Instr){.op = OP_FDIV, .temp_dest = temp_dest, .temp_src1 = temp_src1, .temp_src2 = temp_src2, .imm = 0, .label_idx = 0});
}

/* Float move: dest = src */
static inline void ir_emit_fmov(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src) {
    ir_emit(c, (Instr){.op = OP_FMOV, .temp_dest = temp_dest, .temp_src1 = temp_src, .temp_src2= TEMP_NONE, .imm = 0, .label_idx = 0});
}

/* SIMD emission functions */
/* Scalar single-precision operations */
static inline void ir_emit_vaddss(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src1, uint32_t temp_src2) {
    ir_emit(c, (Instr){.op = OP_VADDSS, .temp_dest = temp_dest, .temp_src1 = temp_src1, .temp_src2 = temp_src2, .imm = 0, .label_idx = 0});
}
static inline void ir_emit_vsubss(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src1, uint32_t temp_src2) {
    ir_emit(c, (Instr){.op = OP_VSUBSS, .temp_dest = temp_dest, .temp_src1 = temp_src1, .temp_src2 = temp_src2, .imm = 0, .label_idx = 0});
}
static inline void ir_emit_vmulss(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src1, uint32_t temp_src2) {
    ir_emit(c, (Instr){.op = OP_VMULSS, .temp_dest = temp_dest, .temp_src1 = temp_src1, .temp_src2 = temp_src2, .imm = 0, .label_idx = 0});
}
static inline void ir_emit_vdivss(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src1, uint32_t temp_src2) {
    ir_emit(c, (Instr){.op = OP_VDIVSS, .temp_dest = temp_dest, .temp_src1 = temp_src1, .temp_src2 = temp_src2, .imm = 0, .label_idx = 0});
}
/* Scalar double-precision operations */
static inline void ir_emit_vaddsd(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src1, uint32_t temp_src2) {
    ir_emit(c, (Instr){.op = OP_VADDSD, .temp_dest = temp_dest, .temp_src1 = temp_src1, .temp_src2 = temp_src2, .imm = 0, .label_idx = 0});
}
static inline void ir_emit_vsubsd(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src1, uint32_t temp_src2) {
    ir_emit(c, (Instr){.op = OP_VSUBSD, .temp_dest = temp_dest, .temp_src1 = temp_src1, .temp_src2 = temp_src2, .imm = 0, .label_idx = 0});
}
static inline void ir_emit_vmulsd(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src1, uint32_t temp_src2) {
    ir_emit(c, (Instr){.op = OP_VMULSD, .temp_dest = temp_dest, .temp_src1 = temp_src1, .temp_src2 = temp_src2, .imm = 0, .label_idx = 0});
}
static inline void ir_emit_vdivsd(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src1, uint32_t temp_src2) {
    ir_emit(c, (Instr){.op = OP_VDIVSD, .temp_dest = temp_dest, .temp_src1 = temp_src1, .temp_src2 = temp_src2, .imm = 0, .label_idx = 0});
}
/* Vector move operations */
static inline void ir_emit_vmov(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src) {
    ir_emit(c, (Instr){.op = OP_VMOV, .temp_dest = temp_dest, .temp_src1 = temp_src, .temp_src2= TEMP_NONE, .imm = 0, .label_idx = 0});
}
static inline void ir_emit_vmovss(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src) {
    ir_emit(c, (Instr){.op = OP_VMOVSS, .temp_dest = temp_dest, .temp_src1 = temp_src, .temp_src2= TEMP_NONE, .imm = 0, .label_idx = 0});
}
static inline void ir_emit_vmovsd(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src) {
    ir_emit(c, (Instr){.op = OP_VMOVSD, .temp_dest = temp_dest, .temp_src1 = temp_src, .temp_src2= TEMP_NONE, .imm = 0, .label_idx = 0});
}
/* x86: true when the instruction writes the upper lanes of a YMM/ZMM register. */
static inline bool ir_instr_dirties_upper(const Instr *in) {
    uint16_t op = in->op;
    if (op == OP_PARAM_SAVE_FP) return in->cond == 3 || in->cond == 4;  /* ymm/zmm incoming arg (cond 5 = _Float16 low-16 store) */
    if (op == OP_V256_ZEROUPPER) return false;
    /* Opcode numbers of the wide ops are not contiguous (later additions sit at the
     * end of the enum), so classify by name: V256_* / V512_* write YMM/ZMM. */
    const char *nm = ir_opcode_name((Opcode)op);
    return nm && nm[0] == 'V' && (strncmp(nm, "V256_", 5) == 0 || strncmp(nm, "V512_", 5) == 0);
}
static inline bool ir_buffer_dirties_upper(const Instr *buf, size_t n) {
    for (size_t i = 0; i < n; i++) if (ir_instr_dirties_upper(&buf[i])) return true;
    return false;
}
/* Vector load/store operations */
static inline void ir_emit_vload(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_addr) {
    ir_emit(c, (Instr){.op = OP_VLOAD, .temp_dest = temp_dest, .temp_src1 = temp_addr, .temp_src2= TEMP_NONE, .imm = 0, .label_idx = 0});
}
static inline void ir_emit_vstore(ZeroCCCompiler *c, uint32_t temp_addr, uint32_t temp_src) {
    ir_emit(c, (Instr){.op = OP_VSTORE, .temp_dest= TEMP_NONE, .temp_src1 = temp_addr, .temp_src2 = temp_src, .imm = 0, .label_idx = 0});
}
/* 4-byte scalar float load/store (Sprint 160: sNaN-preservation fixup -
 * defined in lowering/builtins/helpers.c, not inline here). */
extern void ir_emit_vloadss(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_addr);
extern void ir_emit_vstoress(ZeroCCCompiler *c, uint32_t temp_addr, uint32_t temp_src);
static inline void ir_emit_vloadsd(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_addr) {
    ir_emit(c, (Instr){.op = OP_VLOADSD, .temp_dest = temp_dest, .temp_src1 = temp_addr, .temp_src2= TEMP_NONE, .imm = 0, .label_idx = 0});
}
/* Sprint 115m: raw 4-byte ABI-float access (no double-width scalar-model
 * conversion; the FP register carries the float pattern in its low 32 bits). */
static inline void ir_emit_vloadss_raw(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_addr) {
    ir_emit(c, (Instr){.op = OP_VLOADSS_RAW, .temp_dest = temp_dest, .temp_src1 = temp_addr, .temp_src2= TEMP_NONE, .imm = 0, .label_idx = 0});
}

static inline void ir_emit_vstoress_raw(ZeroCCCompiler *c, uint32_t temp_addr, uint32_t temp_src) {
    ir_emit(c, (Instr){.op = OP_VSTORESS_RAW, .temp_dest= TEMP_NONE, .temp_src1 = temp_addr, .temp_src2 = temp_src, .imm = 0, .label_idx = 0});
}
/* Sprint 830: cond=1 selects the odd S lane (2*phys+1) on AArch32,
 * for HFA returns in s0-s3 where the FP vreg model is double-width. */
static inline void ir_emit_vloadss_raw_lane(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_addr, int odd_lane) {
    ir_emit(c, (Instr){.op = OP_VLOADSS_RAW, .temp_dest = temp_dest, .temp_src1 = temp_addr, .temp_src2= TEMP_NONE, .cond = (uint8_t)(odd_lane ? 1 : 0), .imm = 0, .label_idx = 0});
}
static inline void ir_emit_vstoress_raw_lane(ZeroCCCompiler *c, uint32_t temp_addr, uint32_t temp_src, int odd_lane) {
    ir_emit(c, (Instr){.op = OP_VSTORESS_RAW, .temp_dest= TEMP_NONE, .temp_src1 = temp_addr, .temp_src2 = temp_src, .cond = (uint8_t)(odd_lane ? 1 : 0), .imm = 0, .label_idx = 0});
}

static inline void ir_emit_cvttsd2ss(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src) {
    ir_emit(c, (Instr){.op = OP_CVTTSD2SS, .temp_dest = temp_dest, .temp_src1 = temp_src, .temp_src2= TEMP_NONE, .imm = 0, .label_idx = 0});
}
static inline void ir_emit_vstoresd(ZeroCCCompiler *c, uint32_t temp_addr, uint32_t temp_src) {
    ir_emit(c, (Instr){.op = OP_VSTORESD, .temp_dest= TEMP_NONE, .temp_src1 = temp_addr, .temp_src2 = temp_src, .imm = 0, .label_idx = 0});
}
/* Conversion operations */
static inline void ir_emit_vcvtsi2ss(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src) {
    ir_emit(c, (Instr){.op = OP_VCVT_SI2SS, .temp_dest = temp_dest, .temp_src1 = temp_src, .temp_src2= TEMP_NONE, .imm = 0, .label_idx = 0});
}
static inline void ir_emit_vcvtss2si(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src) {
    ir_emit(c, (Instr){.op = OP_VCVT_SS2SI, .temp_dest = temp_dest, .temp_src1 = temp_src, .temp_src2= TEMP_NONE, .imm = 0, .label_idx = 0});
}
static inline void ir_emit_vcvtsi2sd(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src) {
    ir_emit(c, (Instr){.op = OP_VCVT_SI2SD, .temp_dest = temp_dest, .temp_src1 = temp_src, .temp_src2= TEMP_NONE, .imm = 0, .label_idx = 0});
}
static inline void ir_emit_vcvttsd2si(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src) {
    ir_emit(c, (Instr){.op = OP_VCVT_SD2SI, .temp_dest = temp_dest, .temp_src1 = temp_src, .temp_src2= TEMP_NONE, .imm = 0, .label_idx = 0});
}
/* Comparison operations */
static inline void ir_emit_vcmpss(ZeroCCCompiler *c, uint32_t temp_src1, uint32_t temp_src2, uint8_t cond) {
    ir_emit(c, (Instr){.op = OP_VCMPSS, .temp_dest= TEMP_NONE, .temp_src1 = temp_src1, .temp_src2 = temp_src2, .cond = cond, .imm = 0, .label_idx = 0});
}
static inline void ir_emit_vcmpsd(ZeroCCCompiler *c, uint32_t temp_src1, uint32_t temp_src2, uint8_t cond) {
    ir_emit(c, (Instr){.op = OP_VCMPSD, .temp_dest= TEMP_NONE, .temp_src1 = temp_src1, .temp_src2 = temp_src2, .cond = cond, .imm = 0, .label_idx = 0});
}
/* Bitwise operations */
static inline void ir_emit_vand(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src1, uint32_t temp_src2) {
    ir_emit(c, (Instr){.op = OP_VAND, .temp_dest = temp_dest, .temp_src1 = temp_src1, .temp_src2 = temp_src2, .imm = 0, .label_idx = 0});
}
static inline void ir_emit_vor(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src1, uint32_t temp_src2) {
    ir_emit(c, (Instr){.op = OP_VOR, .temp_dest = temp_dest, .temp_src1 = temp_src1, .temp_src2 = temp_src2, .imm = 0, .label_idx = 0});
}
static inline void ir_emit_vxor(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src1, uint32_t temp_src2) {
    ir_emit(c, (Instr){.op = OP_VXOR, .temp_dest = temp_dest, .temp_src1 = temp_src1, .temp_src2 = temp_src2, .imm = 0, .label_idx = 0});
}
static inline void ir_emit_vshuf(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src1, uint32_t temp_src2, uint8_t imm) {
    ir_emit(c, (Instr){.op = OP_VSHUF, .temp_dest = temp_dest, .temp_src1 = temp_src1, .temp_src2 = temp_src2, .imm = imm, .label_idx = 0});
}
static inline void ir_emit_vandn(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src1, uint32_t temp_src2) {
    ir_emit(c, (Instr){.op = OP_VANDN, .temp_dest = temp_dest, .temp_src1 = temp_src1, .temp_src2 = temp_src2, .imm = 0, .label_idx = 0});
}
static inline void ir_emit_vorps(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src1, uint32_t temp_src2) {
    ir_emit(c, (Instr){.op = OP_VORPS, .temp_dest = temp_dest, .temp_src1 = temp_src1, .temp_src2 = temp_src2, .imm = 0, .label_idx = 0});
}
static inline void ir_emit_vsubps(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src1, uint32_t temp_src2) {
    ir_emit(c, (Instr){.op = OP_VSUBPS, .temp_dest = temp_dest, .temp_src1 = temp_src1, .temp_src2 = temp_src2, .imm = 0, .label_idx = 0});
}
static inline void ir_emit_vmulps(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src1, uint32_t temp_src2) {
    ir_emit(c, (Instr){.op = OP_VMULPS, .temp_dest = temp_dest, .temp_src1 = temp_src1, .temp_src2 = temp_src2, .imm = 0, .label_idx = 0});
}
static inline void ir_emit_vaddpd(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src1, uint32_t temp_src2) {
    ir_emit(c, (Instr){.op = OP_VADDPD, .temp_dest = temp_dest, .temp_src1 = temp_src1, .temp_src2 = temp_src2, .imm = 0, .label_idx = 0});
}
static inline void ir_emit_vpaddb(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src1, uint32_t temp_src2) {
    ir_emit(c, (Instr){.op = OP_VPADDB, .temp_dest = temp_dest, .temp_src1 = temp_src1, .temp_src2 = temp_src2, .imm = 0, .label_idx = 0});
}
static inline void ir_emit_vpsubb(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src1, uint32_t temp_src2) {
    ir_emit(c, (Instr){.op = OP_VPSUBB, .temp_dest = temp_dest, .temp_src1 = temp_src1, .temp_src2 = temp_src2, .imm = 0, .label_idx = 0});
}
static inline void ir_emit_vpaddw(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src1, uint32_t temp_src2) {
    ir_emit(c, (Instr){.op = OP_VPADDW, .temp_dest = temp_dest, .temp_src1 = temp_src1, .temp_src2 = temp_src2, .imm = 0, .label_idx = 0});
}
static inline void ir_emit_vpsubw(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src1, uint32_t temp_src2) {
    ir_emit(c, (Instr){.op = OP_VPSUBW, .temp_dest = temp_dest, .temp_src1 = temp_src1, .temp_src2 = temp_src2, .imm = 0, .label_idx = 0});
}
static inline void ir_emit_vpmullw(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src1, uint32_t temp_src2) {
    ir_emit(c, (Instr){.op = OP_VPMULLW, .temp_dest = temp_dest, .temp_src1 = temp_src1, .temp_src2 = temp_src2, .imm = 0, .label_idx = 0});
}
static inline void ir_emit_vpaddd(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src1, uint32_t temp_src2) {
    ir_emit(c, (Instr){.op = OP_VPADDD, .temp_dest = temp_dest, .temp_src1 = temp_src1, .temp_src2 = temp_src2, .imm = 0, .label_idx = 0});
}
static inline void ir_emit_vpsubd(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src1, uint32_t temp_src2) {
    ir_emit(c, (Instr){.op = OP_VPSUBD, .temp_dest = temp_dest, .temp_src1 = temp_src1, .temp_src2 = temp_src2, .imm = 0, .label_idx = 0});
}
static inline void ir_emit_vpmulld(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_src1, uint32_t temp_src2) {
    ir_emit(c, (Instr){.op = OP_VPMULLD, .temp_dest = temp_dest, .temp_src1 = temp_src1, .temp_src2 = temp_src2, .imm = 0, .label_idx = 0});
}

/* LEA RIP-relative (imm64 holds rodata offset) */
static inline void ir_emit_lea_rip(ZeroCCCompiler *c, uint32_t temp_dest, int64_t rodata_offset) {
    ir_emit(c, (Instr){.op = OP_LEA_RIP, .temp_dest = temp_dest, .temp_src1= TEMP_NONE, .temp_src2= TEMP_NONE, .imm = 0, .imm64 = rodata_offset, .label_idx = 0});
}

/* Global variable load with relocation (imm64 holds symbol name pointer) */
static inline void ir_emit_mov_global(ZeroCCCompiler *c, uint32_t temp_dest, const char *symbol_name) {
    ir_emit(c, (Instr){.op = OP_MOV_GLOBAL, .temp_dest = temp_dest, .temp_src1= TEMP_NONE, .temp_src2= TEMP_NONE, .imm = 0, .imm64 = (int64_t)(intptr_t)symbol_name, .label_idx = 0});
}

/* TLS variable address (imm64 holds symbol name pointer). AOT x86-64 only:
 * the relocator records an is_tls reloc resolved to R_X86_64_TPOFF64. */
static inline void ir_emit_tls_lea(ZeroCCCompiler *c, uint32_t temp_dest, const char *symbol_name) {
    ir_emit(c, (Instr){.op = OP_TLS_LEA, .temp_dest = temp_dest, .temp_src1= TEMP_NONE, .temp_src2= TEMP_NONE, .imm = 0, .imm64 = (int64_t)(intptr_t)symbol_name, .label_idx = 0});
}

/* Computed goto (jump through register temp_src1) */
static inline void ir_emit_jmp_ind(ZeroCCCompiler *c, int temp_target) {
    ir_emit(c, (Instr){.op = OP_JMP_INDIRECT, .temp_dest = TEMP_NONE, .temp_src1 = temp_target, .temp_src2 = TEMP_NONE, .flags_out = 0xFF, .flags_in = 0xFF, .imm = 0, .imm64 = 0, .label_idx = 0});
}

/* Nonlocal goto: restore FP/SP from temp_src1/temp_src2 (the hidden pair
 * parameters for the label's scope) and jump to label (target_fn_idx,
 * ir_label) in the ancestor function. */
static inline void ir_emit_nonlocal_goto(ZeroCCCompiler *c, int rbp_temp, int rsp_temp,
                                         int target_fn_idx, uint16_t target_label) {
    ir_emit(c, (Instr){.op = OP_NONLOCAL_GOTO, .temp_dest = TEMP_NONE,
        .temp_src1 = rbp_temp, .temp_src2 = rsp_temp,
        .flags_out = 0xFF, .flags_in = 0xFF, .imm = 0,
        .imm64 = (int64_t)target_fn_idx, .label_idx = target_label});
}

/* Address of label (temp_dest = address of label_idx). owner_fn_idx = 0
 * means the label lives in the CURRENT function; a non-zero owner is the
 * function index of an ANCESTOR owning the label (cross-scope `&&label`
 * in a nested function - the MC layer resolves it through the persistent
 * user_label_offsets table, exactly like OP_NONLOCAL_GOTO). */
static inline void ir_emit_lea_label_owner(ZeroCCCompiler *c, uint32_t temp_dest, uint16_t label_idx, int owner_fn_idx) {
    ir_emit(c, (Instr){.op = OP_LEA_LABEL, .temp_dest = temp_dest, .temp_src1 = TEMP_NONE, .temp_src2 = TEMP_NONE, .flags_out = 0xFF, .flags_in = 0xFF, .imm = 0, .imm64 = (int64_t)owner_fn_idx, .label_idx = label_idx});
}
static inline void ir_emit_lea_label(ZeroCCCompiler *c, uint32_t temp_dest, uint16_t label_idx) {
    ir_emit_lea_label_owner(c, temp_dest, label_idx, 0);
}

/* Non-local jump setup: save [FP, PC(resume), SP] into buf (temp_src1);
 * sets VREG_0 = 0 on first pass, or resumes with VREG_0 = val from OP_LONGJMP. */
static inline void ir_emit_setjmp(ZeroCCCompiler *c, uint32_t temp_buf, uint16_t label_idx) {
    ir_emit(c, (Instr){.op = OP_SETJMP, .temp_dest = TEMP_NONE, .temp_src1 = temp_buf, .temp_src2 = TEMP_NONE, .flags_out = 0xFF, .flags_in = 0xFF, .imm = 0, .imm64 = 0, .label_idx = label_idx});
}

/* Non-local jump: restore FP/SP from buf (temp_src1), VREG_0 = temp_val (temp_src2),
 * and jump to saved PC. Never returns. */
static inline void ir_emit_longjmp(ZeroCCCompiler *c, uint32_t temp_buf, uint32_t temp_val) {
    ir_emit(c, (Instr){.op = OP_LONGJMP, .temp_dest = TEMP_NONE, .temp_src1 = temp_buf, .temp_src2 = temp_val, .flags_out = 0xFF, .flags_in = 0xFF, .imm = 0, .imm64 = 0, .label_idx = 0});
}


#endif /* ZERO_CC_IR_EMIT_INLINE_H */
