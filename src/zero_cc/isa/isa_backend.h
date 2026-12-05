#ifndef ZERO_CC_ISA_BACKEND_H
#define ZERO_CC_ISA_BACKEND_H

#include <stdint.h>
#include <stddef.h>
#include <stdio.h>

/* Forward declarations */
typedef struct ZeroCCCompiler ZeroCCCompiler;
typedef struct ZeroCCType ZeroCCType;
typedef struct ZeroCCFunction ZeroCCFunction;
typedef struct TargetTraits TargetTraits;
typedef struct TargetRegDesc TargetRegDesc;

typedef enum {
    ISA_X86_64,
    ISA_AARCH64,
    ISA_AARCH32,   /* ARMv7-A 32-bit (AAPCS, VFPv3/NEON), Sprint 185 Phase 1 */
    ISA_RISCV32,
    ISA_RISCV64,
    ISA_XTENSA,
} ZeroCCISA;

/* ABI Eightbyte Classification (System V AMD64 / AAPCS / psABI) */
typedef enum {
    ABI_CLASS_NO_CLASS = 0,
    ABI_CLASS_INTEGER,
    ABI_CLASS_SSE,
    ABI_CLASS_MEMORY
} ABIClass;

typedef struct {
    ABIClass classes[2];
    int count; /* Number of eightbytes (1 or 2), or 0 if MEMORY */
} ABIStructClassification;

/* Condition codes for OP_CMP_BRANCH */
#define CC_LT  0  /* signed less than */
#define CC_LE  1  /* signed less or equal */
#define CC_GT  2  /* signed greater */
#define CC_GE  3  /* signed greater or equal */
#define CC_EQ  4  /* equal */
#define CC_NE  5  /* not equal */

/* Register naming */
typedef struct {
    const char *int_regs[32];
    const char *fp_regs[32];
    const char *int_arg_regs[8];
    const char *fp_arg_regs[8];
    const char *int_ret_reg;
    const char *fp_ret_reg;
    int num_int_regs;
    int num_fp_regs;
    const char *vec_regs[32];      /* Vector registers (xmm/v/vr) */
    int num_vec_regs;              /* Number of vector registers */
    const TargetRegDesc *desc;     /* Declarative register allocation descriptor (Phase 2) */
} ISARegInfo;

/* Calling convention tables - ISA-specific */
typedef struct {
    const int *int_arg_regs;      /* Array of int arg register indices */
    int int_arg_reg_count;        /* Number of int arg registers */
    const int *fp_arg_regs;       /* Array of FP arg register indices */
    int fp_arg_reg_count;         /* Number of FP arg registers */
    const int *callee_saved_gpr;  /* Array of callee-saved GPR indices */
    int callee_saved_gpr_count;   /* Number of callee-saved GPRs */
    const int32_t *callee_save_slot_offsets; /* Slot offsets for each callee-saved GPR (indexed by array position) */
} ISACallingConvention;

/* Emit backend - instruction generation */
/* ZeroCC zero_san overflow-check operation (Sprint 163), carried in
 * OP_OVF_TRAP.imm for the compare-based (non-x86) lowering. x86-64 ignores it
 * (uses the CPU OF flag). inc/dec always lower to `lvalue + (±step)` => ADD. */
#define ZC_OVF_OP_ADD 0
#define ZC_OVF_OP_SUB 1
#define ZC_OVF_OP_MUL 2
/* zero_san follow-on (Sprint 166): div-by-zero and shift-count checks.
 * ZC_OVF_OP_DIV_ZERO / ZC_OVF_OP_REM_ZERO: trap if the divisor is 0.
 * ZC_OVF_OP_SHIFT_COUNT: trap if the shift count is < 0 or >= the operand
 * bit width (width*8; `width` is 4 or 8 bytes). For these, the check is
 * emitted BEFORE the guarded op and the divisor/count temp rides in
 * temp_dest (src1/src2 are TEMP_NONE) - the emitter tests `res`, never
 * `a`/`b`. */
#define ZC_OVF_OP_DIV_ZERO 3
#define ZC_OVF_OP_REM_ZERO 4
#define ZC_OVF_OP_SHIFT_COUNT 5
/* UBSan checks (Sprint 266): null ptr, ptr overflow, vla bound, bool/enum */
#define ZC_OVF_OP_NULL_PTR 6
#define ZC_OVF_OP_PTR_OVERFLOW 7
#define ZC_OVF_OP_VLA_BOUND 8
#define ZC_OVF_OP_BOOL_ENUM 9

/* Capability sub-vtables (SOLID refactor, 2026-12-02).
 *
 * ZeroCCISABackend used to be one flat struct of 731 function-pointer
 * fields; a backend that lacks a capability carried hundreds of NULLs
 * and a new capability meant scrolling one enormous struct.  The
 * function pointers now live in per-capability sub-vtables, embedded
 * by value in declaration order within each group; the original
 * comments above each field moved with it.  A missing capability is
 * a zero-initialized group: every field NULL, exactly as before.
 *
 * Adding a backend capability = add fields to the matching group
 * (or a new group + one member here), never another loose field. */

typedef struct {

    /* Function prologue/epilogue */
    void (*emit_prologue)(ZeroCCCompiler *c, size_t stack_size, uint32_t callee_save_mask);
    void (*emit_leave)(ZeroCCCompiler *c);
    void (*emit_epilogue)(ZeroCCCompiler *c);
    size_t (*get_code_offset)(ZeroCCCompiler *c);
    void (*emit_stack_guard_init)(ZeroCCCompiler *c, int32_t slot_off);
    void (*emit_stack_guard_check)(ZeroCCCompiler *c, int32_t slot_off);

    /* Assembly emission (text output) */
    void (*emit_prologue_asm)(ZeroCCCompiler *c, size_t stack_size);
    void (*emit_epilogue_asm)(ZeroCCCompiler *c);
    void (*emit_stack_guard_init_asm)(ZeroCCCompiler *c, int32_t slot_off, FILE *out);
    void (*emit_stack_guard_check_asm)(ZeroCCCompiler *c, int32_t slot_off, FILE *out);
    const char *(*get_hw_reg_name)(int phys_reg);  /* Get register name by hardware number */
    const char *(*get_vec_reg_name)(int vec_reg_idx);  /* Get vector register name */

    /* ABI classification hooks (Item #16 Phase 3) */
    ABIStructClassification (*classify_arg)(const ZeroCCType *type);
    ABIStructClassification (*classify_return)(const ZeroCCType *type);
    void (*emit_variadic_setup)(ZeroCCCompiler *c, int ap_addr, int32_t save_base, int gp_idx, int fp_idx, int stack_named);

    /* Assembly emission for IR instructions */
    void (*emit_mov_imm_asm)(ZeroCCCompiler *c, int dst, int64_t imm, FILE *out);
    void (*emit_mov_reg_asm)(ZeroCCCompiler *c, int dst, int src, FILE *out);
    void (*emit_load_asm)(ZeroCCCompiler *c, int dst, int base, int32_t offset, FILE *out);
    void (*emit_store_asm)(ZeroCCCompiler *c, int src, int base, int32_t offset, FILE *out);
    void (*emit_add_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_sub_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_mul_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_div_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_mod_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_and_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_or_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_xor_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_shl_asm)(ZeroCCCompiler *c, int dst, int src, int shift, FILE *out);
    void (*emit_shr_asm)(ZeroCCCompiler *c, int dst, int src, int shift, FILE *out);
    void (*emit_sar_asm)(ZeroCCCompiler *c, int dst, int src, int shift, FILE *out);
    void (*emit_extend_asm)(ZeroCCCompiler *c, int dst, int src, int width, int sign, FILE *out); /* width 1/2/4, sign 0=zext 1=sext */
    void (*emit_cmp_asm)(ZeroCCCompiler *c, int src1, int src2, FILE *out);
    void (*emit_cond_set_asm)(ZeroCCCompiler *c, int dst, int cond, FILE *out);
    void (*emit_neg_asm)(ZeroCCCompiler *c, int dst, int src, FILE *out);
    /* Sprint 40: in-place ALU ops previously fell through to the
     * `# UNKNOWN` default in asm_emitter.c (the -S output was silently
     * wrong for any IR containing them). */
    void (*emit_add_imm_asm)(ZeroCCCompiler *c, int dst, int64_t imm, FILE *out);
    void (*emit_sub_imm_asm)(ZeroCCCompiler *c, int dst, int64_t imm, FILE *out);
    void (*emit_inc_asm)(ZeroCCCompiler *c, int dst, FILE *out);
    void (*emit_dec_asm)(ZeroCCCompiler *c, int dst, FILE *out);
    void (*emit_not_asm)(ZeroCCCompiler *c, int dst, int src, FILE *out);
    void (*emit_lea_asm)(ZeroCCCompiler *c, int dst, int base, int32_t offset, FILE *out);
    void (*emit_deref_asm)(ZeroCCCompiler *c, int dst, int src, FILE *out);
    void (*emit_load_sized_asm)(ZeroCCCompiler *c, int phys_dst, int phys_addr, int size_bytes, FILE *out);
    void (*emit_store_sized_asm)(ZeroCCCompiler *c, int phys_val, int phys_addr, int size_bytes, FILE *out);
    void (*emit_test_zero_asm)(ZeroCCCompiler *c, int phys_reg, FILE *out);
    void (*emit_cmp_regs_asm)(ZeroCCCompiler *c, int phys_reg1, int phys_reg2, FILE *out);
    void (*emit_call_asm)(ZeroCCCompiler *c, const char *func_name, int arg_count, int *arg_temps, int *is_fp, int *stack_pos, FILE *out);
    void (*emit_ret_asm)(ZeroCCCompiler *c, FILE *out);
    void (*emit_label_asm)(ZeroCCCompiler *c, const char *label, FILE *out);
    void (*emit_jmp_asm)(ZeroCCCompiler *c, const char *label, FILE *out);
    void (*emit_jeq_asm)(ZeroCCCompiler *c, const char *label, FILE *out);
    void (*emit_jne_asm)(ZeroCCCompiler *c, const char *label, FILE *out);
    void (*emit_jlt_asm)(ZeroCCCompiler *c, const char *label, FILE *out);
    void (*emit_jle_asm)(ZeroCCCompiler *c, const char *label, FILE *out);
    void (*emit_jgt_asm)(ZeroCCCompiler *c, const char *label, FILE *out);
    void (*emit_jge_asm)(ZeroCCCompiler *c, const char *label, FILE *out);
    void (*emit_load_fp_asm)(ZeroCCCompiler *c, int dst, int base, int32_t offset, FILE *out);
    void (*emit_store_fp_asm)(ZeroCCCompiler *c, int src, int base, int32_t offset, FILE *out);
    void (*emit_fp_add_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_fp_sub_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_fp_mul_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_fp_div_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    /* FP compare (ucomisd / fcmp) for OP_CMP with float operands, followed
     * by the standard emit_cond_set_asm. NULL on backends without an asm
     * float-flags mechanism (RISC-V: no flags register). */
    void (*emit_fp_cmp_asm)(ZeroCCCompiler *c, int src1, int src2, FILE *out);
    void (*emit_fp_mov_asm)(ZeroCCCompiler *c, int dst, int src, FILE *out);
    void (*emit_fp_cvtsf_asm)(ZeroCCCompiler *c, int fp_dst, int int_src, FILE *out);
    void (*emit_fp_cvtsi_asm)(ZeroCCCompiler *c, int int_dst, int fp_src, FILE *out);
    void (*emit_vla_alloc_asm)(ZeroCCCompiler *c, int dst, int size, FILE *out);
    void (*emit_param_save_int_asm)(ZeroCCCompiler *c, int reg_idx, int32_t offset, FILE *out);
    void (*emit_param_save_fp_asm)(ZeroCCCompiler *c, int reg_idx, int32_t offset, int is_single, FILE *out);
    void (*emit_variadic_spill_asm)(ZeroCCCompiler *c, int param_count, int32_t base_offset, FILE *out);
    /* Like emit_call_asm: arg_temps are temp ids (number first), resolved
     * against the register allocation by the backend. */
    void (*emit_syscall_asm)(ZeroCCCompiler *c, int arg_count, const int *arg_temps, FILE *out);
    void (*emit_clone_asm)(ZeroCCCompiler *c, int arg_count, const int *arg_temps, FILE *out);

    /* GNU inline asm (Sprint 135, Phase 1): interpolate the operand
     * specifiers (payload in the instruction stream with the anchor,
     * Sprint 154) into the template and write the text to the .s stream.
     * NULL on backends without Phase 1 support - the lowering rejects
     * those targets before emission. */
    void (*emit_inline_asm_asm)(ZeroCCCompiler *c, size_t instr_index, FILE *out);

    /* GNU inline asm machine code emission (Sprint 136, Phase 2):
     * assemble the template into machine code bytes in-memory for JIT/raw AOT. */
    void (*emit_inline_asm_mc)(ZeroCCCompiler *c, size_t instr_index);

    /* GNU file-scope inline asm machine code emission (Sprint 138, Phase 4). */
    void (*emit_filescope_asm_mc)(ZeroCCCompiler *c, const char *asm_str);

    /* Integer operations */
    void (*emit_mov_imm)(ZeroCCCompiler *c, int dst_reg, int64_t imm);
    void (*emit_add)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_sub)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_mul)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_div)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_mod)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_and)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_or)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_xor)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_shl)(ZeroCCCompiler *c, int dst, int src, int shift);
    void (*emit_cmp)(ZeroCCCompiler *c, int src1, int src2);
    void (*emit_cond_set)(ZeroCCCompiler *c, int dst, int cond);
    void (*emit_neg)(ZeroCCCompiler *c, int dst, int src);
    void (*emit_extend)(ZeroCCCompiler *c, int dst, int src, int width, int sign); /* width 1/2/4, sign 0=zext 1=sext, in-place */
    void (*emit_test)(ZeroCCCompiler *c, int src1, int src2);
    void (*emit_cqo)(ZeroCCCompiler *c);
    void (*emit_idiv)(ZeroCCCompiler *c, int src);
    void (*emit_lea)(ZeroCCCompiler *c, int dst, int base, int32_t offset);
    /* Scalar float load/store variants (movss/movsd) for OP_VLOADSS/SD,
     * OP_VSTORESS/SD - 4-byte and 8-byte float accesses through an address.
     * (The 128-bit emit_vload/emit_vstore are for OP_VLOAD/OP_VSTORE only.) */
    void (*emit_vloadss)(ZeroCCCompiler *c, int dst, int base, int32_t offset);
    void (*emit_vloadsd)(ZeroCCCompiler *c, int dst, int base, int32_t offset);
    void (*emit_vstoress)(ZeroCCCompiler *c, int src, int base, int32_t offset);
    void (*emit_vstoredsd)(ZeroCCCompiler *c, int src, int base, int32_t offset);
    /* Sprint 115m: raw 4-byte ABI-float access (low 32 bits = float pattern,
     * no double-width scalar-model conversion). Used at external call
     * boundaries: float param entry, float/float-complex return capture,
     * and float returns. */
    void (*emit_vloadss_raw)(ZeroCCCompiler *c, int dst, int base, int32_t offset);
    void (*emit_vstoress_raw)(ZeroCCCompiler *c, int src, int base, int32_t offset);
    void (*emit_vaddps)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_vsubps)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_vmulps)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_vdivps)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_vaddpd)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_vsubpd)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_vmulpd)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_vdivpd)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_vpaddb)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_vpsubb)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_vpaddw)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_vpsubw)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_vpmullw)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_vpaddd)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_vpsubd)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_vpmulld)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_vmovaps)(ZeroCCCompiler *c, int dst, int src);
    void (*emit_vandps)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_vorps)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_vxorps)(ZeroCCCompiler *c, int dst, int src1, int src2);

    /* Load/store */
    void (*emit_load)(ZeroCCCompiler *c, int dst_reg, int base_reg, int32_t offset);
    void (*emit_store)(ZeroCCCompiler *c, int src_reg, int base_reg, int32_t offset);

    /* Additional operations for IR-based codegen */
    void (*emit_mov_reg)(ZeroCCCompiler *c, int dst_reg, int src_reg);
    void (*emit_push_reg)(ZeroCCCompiler *c, int reg);
    void (*emit_pop_reg)(ZeroCCCompiler *c, int reg);
    void (*emit_stack_arg)(ZeroCCCompiler *c, int reg, int pos, int slot_sz, int32_t fp_reg, int32_t extra_sp);
    void (*emit_add_imm)(ZeroCCCompiler *c, int dst_reg, int16_t imm);
    void (*emit_sub_imm)(ZeroCCCompiler *c, int dst_reg, int16_t imm);
    void (*emit_inc)(ZeroCCCompiler *c, int dst_reg);
    void (*emit_dec)(ZeroCCCompiler *c, int dst_reg);
    void (*emit_shr)(ZeroCCCompiler *c, int dst_reg, int src1, int src2);
    void (*emit_sar)(ZeroCCCompiler *c, int dst_reg, int src1, int src2);
    void (*emit_setl)(ZeroCCCompiler *c, int dst_reg);
    void (*emit_setle)(ZeroCCCompiler *c, int dst_reg);
    void (*emit_setg)(ZeroCCCompiler *c, int dst_reg);
    void (*emit_setge)(ZeroCCCompiler *c, int dst_reg);
    void (*emit_sete)(ZeroCCCompiler *c, int dst_reg);
    void (*emit_setne)(ZeroCCCompiler *c, int dst_reg);
    void (*emit_deref)(ZeroCCCompiler *c, int dst_reg, int src_reg);
    void (*emit_load_byte)(ZeroCCCompiler *c, int dst_reg, int src_reg);
    void (*emit_load_16)(ZeroCCCompiler *c, int dst_reg, int src_reg);
    void (*emit_load_32)(ZeroCCCompiler *c, int dst_reg, int src_reg);
    void (*emit_store_byte)(ZeroCCCompiler *c, int src_reg, int base_reg);
    void (*emit_store_16)(ZeroCCCompiler *c, int src_reg, int base_reg);
    void (*emit_store_32)(ZeroCCCompiler *c, int src_reg, int base_reg);
    void (*emit_store_64)(ZeroCCCompiler *c, int src_reg, int base_reg);
    void (*emit_vla_alloc)(ZeroCCCompiler *c, int dst_reg, int size_reg);
    void (*emit_atomic_xadd)(ZeroCCCompiler *c, int dst_reg, int addr_reg, int val_reg, int width);
    void (*emit_atomic_or)(ZeroCCCompiler *c, int dst_reg, int addr_reg, int val_reg, int width);
    void (*emit_atomic_and)(ZeroCCCompiler *c, int dst_reg, int addr_reg, int val_reg, int width);
    void (*emit_atomic_xor)(ZeroCCCompiler *c, int dst_reg, int addr_reg, int val_reg, int width);
    void (*emit_atomic_cmpxchg)(ZeroCCCompiler *c, int dst_reg, int addr_reg, int expected_reg, int desired_reg, int width);
    void (*emit_atomic_cmpxchg_bool)(ZeroCCCompiler *c, int dst_reg, int addr_reg, int expected_reg, int desired_reg, int width);
    void (*emit_atomic_xchg)(ZeroCCCompiler *c, int dst_reg, int addr_reg, int val_reg, int width);
    void (*emit_mfence)(ZeroCCCompiler *c);
    /* __builtin_trap / __builtin_unreachable: emit the target's trap
     * instruction (x86-64 ud2, AArch64 brk #0, RISC-V unimp). */
    void (*emit_trap)(ZeroCCCompiler *c);
    void (*emit_trap_asm)(ZeroCCCompiler *c, FILE *out);
    /* ARM/RISC-V Semihosting call (Sprint 285) */
    void (*emit_semihosting)(ZeroCCCompiler *c, int dst, int op_reg, int arg_reg);
    void (*emit_semihosting_asm)(ZeroCCCompiler *c, int dst, int op_reg, int arg_reg, FILE *out);
    /* zero_san (Sprint 163+): compare-based signed-integer-overflow trap for
     * non-x86 ISAs. `res` holds the raw result of the immediately-preceding
     * add/sub/mul; `a`, `b` are the two operands (clean sign-extended, and
     * dead after this check - the implementations may use them in place).
     * `width` is the check width (4 or 8); `op` is ZC_OVF_OP_ADD/SUB/MUL.
     * Emits the detection + the target trap (udf/brk/unimp). x86-64 uses its
     * OF-flag / sign-extension path inline in the shared emitters and leaves
     * these NULL.
     *
     * Follow-on (Sprint 166): ZC_OVF_OP_DIV_ZERO/REM_ZERO trap if `res`
     * (the divisor temp) is 0; ZC_OVF_OP_SHIFT_COUNT traps if `res` (the
     * shift count) is < 0 or >= width*8 (the operand bit width). For these
     * ops `a`/`b` are TEMP_NONE - only `res` is read - and the check is
     * emitted before the guarded DIV/MOD/SHL/SHR/SAR. */
    void (*emit_ovf_trap)(ZeroCCCompiler *c, int res, int a, int b, int width, int op);
    void (*emit_ovf_trap_asm)(ZeroCCCompiler *c, int res, int a, int b, int width, int op, FILE *out);
    /* Target AddressSanitizer (Sprint 256/260) inline memory access check */
    void (*emit_asan_check)(ZeroCCCompiler *c, int phys, int size, int is_write);
    void (*emit_asan_check_asm)(ZeroCCCompiler *c, int phys, int size, int is_write, FILE *out);
    /* OS syscall (OP_SYSCALL / __zerocc_syscall): arg_count temps (syscall
     * number first, then up to 6 operands) are resolved and moved into the
     * target's syscall argument registers one at a time, then the syscall
     * instruction is issued. The result is left in the ABI return register
     * (VREG_0). NULL on targets without syscall support yet (the dispatcher
     * reports a compile error). */
    void (*emit_syscall)(ZeroCCCompiler *c, int arg_count, const int *arg_temps);
    void (*emit_clone)(ZeroCCCompiler *c, int arg_count, const int *arg_temps);
    void (*emit_cmp_zero)(ZeroCCCompiler *c, int src_reg);
    void (*emit_not)(ZeroCCCompiler *c, int dst_reg, int src_reg);
    void (*emit_lnot)(ZeroCCCompiler *c, int dst_reg, int src_reg);
    /* Control flow */
    size_t (*emit_jmp)(ZeroCCCompiler *c, const char *label);
    size_t (*emit_jeq)(ZeroCCCompiler *c, const char *label);
    size_t (*emit_jne)(ZeroCCCompiler *c, const char *label);
    size_t (*emit_jlt)(ZeroCCCompiler *c, const char *label);
    size_t (*emit_jle)(ZeroCCCompiler *c, const char *label);
    size_t (*emit_jgt)(ZeroCCCompiler *c, const char *label);
    size_t (*emit_jge)(ZeroCCCompiler *c, const char *label);
    size_t (*emit_jcond)(ZeroCCCompiler *c, int cond, const char *label);
    void (*emit_call)(ZeroCCCompiler *c, const char *func_name);
    void (*emit_call_reg)(ZeroCCCompiler *c, int reg);
    void (*emit_tail_jmp)(ZeroCCCompiler *c, const char *func_name);
    void (*emit_jmp_reg)(ZeroCCCompiler *c, int reg);
    size_t (*emit_lea_label)(ZeroCCCompiler *c, int dst_reg);
    void (*emit_ret)(ZeroCCCompiler *c);

    /* Floating point */
    void (*emit_load_fp)(ZeroCCCompiler *c, int dst_reg, int base_reg, int32_t offset);
    void (*emit_store_fp)(ZeroCCCompiler *c, int src_reg, int base_reg, int32_t offset);
    void (*emit_load_fp_rodata)(ZeroCCCompiler *c, int dst_reg, size_t rodata_offset);
    void (*emit_fp_add)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_fp_sub)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_fp_mul)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_fp_div)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_fp_neg)(ZeroCCCompiler *c, int dst, int src);
    void (*emit_fp_cmp)(ZeroCCCompiler *c, int src1, int src2);
    void (*emit_fp_cvtsi)(ZeroCCCompiler *c, int int_dst, int fp_src);  /* float->int */
    void (*emit_fp_cvtsf)(ZeroCCCompiler *c, int fp_dst, int int_src);  /* int->float */
    /* _Float16 (x86-64 F16C): GPR holding binary16 bits <-> double-model xmm. */
    void (*emit_fp_cvth2d)(ZeroCCCompiler *c, int fp_dst, int int_src);
    void (*emit_fp_cvtd2h)(ZeroCCCompiler *c, int int_dst, int fp_src);
    void (*emit_fp_cvth2d_asm)(ZeroCCCompiler *c, int fp_dst, int int_src, FILE *out);
    void (*emit_fp_cvtd2h_asm)(ZeroCCCompiler *c, int int_dst, int fp_src, FILE *out);
    void (*emit_fp_mov)(ZeroCCCompiler *c, int dst, int src);           /* reg to reg */

    /* Parameter spilling / function setup */
    void (*emit_param_save_int)(ZeroCCCompiler *c, int reg_idx, int32_t offset);
    void (*emit_param_save_fp)(ZeroCCCompiler *c, int reg_idx, int32_t offset, int is_single);
    void (*emit_variadic_spill)(ZeroCCCompiler *c, int param_count, int32_t base_offset);
    void (*emit_variadic_al_setup)(ZeroCCCompiler *c, int num_fp_args);

    /* RIP-relative addressing for string literals */
    void (*emit_lea_rip)(ZeroCCCompiler *c, int dst_reg, size_t rodata_offset);

    /* Immediate values */
    void (*emit_const)(ZeroCCCompiler *c, int64_t value);

    /* Stack frame */
    void (*emit_stack_adjust)(ZeroCCCompiler *c, int32_t delta);
    void (*emit_stack_align)(ZeroCCCompiler *c, uint8_t alignment);

    /* Labels */
    void (*emit_label)(ZeroCCCompiler *c, const char *name);

    /* VREG mapping (ISA-independent virtual to physical register) */
    int (*get_int_reg)(int vreg);  /* Map VREG_INT_* to physical */
    int (*get_fp_reg)(int vreg);   /* Map VREG_FP_* to physical */
} ZeroCCBackendCore;

typedef struct {

    /* Vector instruction emission (SSE2/NEON/RVV) */
    void (*emit_vload_asm)(ZeroCCCompiler *c, int dst, int base, int32_t offset, FILE *out);
    void (*emit_vstore_asm)(ZeroCCCompiler *c, int src, int base, int32_t offset, FILE *out);
    void (*emit_vaddss_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vsubss_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vmulss_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vdivss_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vaddps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vsubps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vmulps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vdivps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vaddsd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vsubsd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vmulsd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vdivsd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vaddpd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vsubpd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vmulpd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vdivpd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vpaddb_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vpsubb_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vpaddw_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vpsubw_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vpmullw_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vpaddd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vpsubd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vpmulld_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vmovss_asm)(ZeroCCCompiler *c, int dst, int src, FILE *out);
    void (*emit_vmovsd_asm)(ZeroCCCompiler *c, int dst, int src, FILE *out);
    void (*emit_vmovaps_asm)(ZeroCCCompiler *c, int dst, int src, FILE *out);
    void (*emit_vmovapd_asm)(ZeroCCCompiler *c, int dst, int src, FILE *out);
    void (*emit_vandps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vorps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_vxorps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    /* Scalar single<->double conversions (GNU vector per-lane lowering) */
    void (*emit_cvtss2sd_asm)(ZeroCCCompiler *c, int dst, int src, FILE *out);
    void (*emit_cvtsd2ss_asm)(ZeroCCCompiler *c, int dst, int src, FILE *out);
    void (*emit_vcmpss_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int pred, FILE *out);
    void (*emit_vcmpsd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int pred, FILE *out);
    /* Horizontal SIMD Vector Reductions (Sprint 210) */
    void (*emit_v128_hadd_asm)(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp, FILE *out);
    void (*emit_v128_hmin_asm)(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp, FILE *out);
    void (*emit_v128_hmax_asm)(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp, FILE *out);
    /* Strided & Indexed Gather/Scatter SIMD Vector Operations */
    void (*emit_v128_load_strided_asm)(ZeroCCCompiler *c, int dst, int base, int stride, int esz, FILE *out);
    void (*emit_v128_store_strided_asm)(ZeroCCCompiler *c, int src, int base, int stride, int esz, FILE *out);
    void (*emit_v128_gather_asm)(ZeroCCCompiler *c, int dst, int base, int idx, int esz, FILE *out);
    void (*emit_v128_scatter_asm)(ZeroCCCompiler *c, int src, int base, int idx, int esz, FILE *out);
    /* Conditional Vectorization (Predication / Blend) (Sprint 219) */
    void (*emit_v128_cmp_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int cond, int esz, int is_fp, FILE *out);
    void (*emit_v128_select_asm)(ZeroCCCompiler *c, int dst, int src_true, int src_false, int mask, int esz, FILE *out);
    void (*emit_mov128)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi);
    void (*emit_mov128_imm)(ZeroCCCompiler *c, int dlo, int dhi, int64_t imm);
    void (*emit_mov128_asm)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi, FILE *out);
    void (*emit_mov128_imm_asm)(ZeroCCCompiler *c, int dlo, int dhi, int64_t imm, FILE *out);
    void (*emit_zext64_128_asm)(ZeroCCCompiler *c, int dlo, int dhi, int src, FILE *out);
    void (*emit_sext64_128_asm)(ZeroCCCompiler *c, int dlo, int dhi, int src, FILE *out);

    /* Vector operations for binary JIT emission */
    void (*emit_vload)(ZeroCCCompiler *c, int dst, int base, int32_t offset);
    void (*emit_vstore)(ZeroCCCompiler *c, int src, int base, int32_t offset);
    /* Scalar single<->double conversions (GNU vector per-lane lowering),
     * raw byte-emitter form (JIT / raw AOT). */
    void (*emit_cvtss2sd)(ZeroCCCompiler *c, int dst, int src);
    void (*emit_cvttsd2ss)(ZeroCCCompiler *c, int dst, int src);  /* Sprint 115m: model double -> ABI float (in-register narrow) */
    void (*emit_cvtsi2ss)(ZeroCCCompiler *c, int dst, int src);
    void (*emit_cvtsd2ss)(ZeroCCCompiler *c, int dst, int src);
    /* Horizontal SIMD Vector Reductions (Sprint 210) */
    void (*emit_v128_hadd)(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp);
    void (*emit_v128_hmin)(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp);
    void (*emit_v128_hmax)(ZeroCCCompiler *c, int dst, int src, int esz, int is_fp);
    /* Strided & Indexed Gather/Scatter SIMD Vector Operations */
    void (*emit_v128_load_strided)(ZeroCCCompiler *c, int dst, int base, int stride, int esz);
    void (*emit_v128_store_strided)(ZeroCCCompiler *c, int src, int base, int stride, int esz);
    void (*emit_v128_gather)(ZeroCCCompiler *c, int dst, int base, int idx, int esz);
    void (*emit_v128_scatter)(ZeroCCCompiler *c, int src, int base, int idx, int esz);
    /* Conditional Vectorization (Predication / Blend) (Sprint 219) */
    void (*emit_v128_cmp)(ZeroCCCompiler *c, int dst, int src1, int src2, int cond, int esz, int is_fp);
    void (*emit_v128_select)(ZeroCCCompiler *c, int dst, int src_true, int src_false, int mask, int esz);

    size_t (*patch_jmp)(ZeroCCCompiler *c, size_t patch_offset, size_t target_offset);
    void (*resolve_labels)(ZeroCCCompiler *c);  /* Resolve all label patches */
} ZeroCCBackendSIMD128;

typedef struct {
    /* 256-bit AVX vector instruction emission (x86-64 VEX) */
    void (*emit_v256_load_asm)(ZeroCCCompiler *c, int dst, int base, int32_t offset, FILE *out);
    void (*emit_v256_store_asm)(ZeroCCCompiler *c, int src, int base, int32_t offset, FILE *out);
    void (*emit_v256_addps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_subps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_mulps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_divps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_addpd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_subpd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_mulpd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_divpd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_andps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_vorps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_vxorps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_zeroupper_asm)(ZeroCCCompiler *c, FILE *out);
    void (*emit_v256_paddb_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_psubb_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_paddw_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_psubw_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_pmullw_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_paddd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_psubd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_pmulld_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_paddq_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_psubq_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_pand_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_por_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v256_pxor_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    /* 256-bit AVX vector raw binary emission (x86-64 VEX) */
    void (*emit_v256_load)(ZeroCCCompiler *c, int dst, int base, int32_t offset);
    void (*emit_v256_store)(ZeroCCCompiler *c, int src, int base, int32_t offset);
    void (*emit_v256_addps)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_subps)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_mulps)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_divps)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_addpd)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_subpd)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_mulpd)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_divpd)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_andps)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_vorps)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_vxorps)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_zeroupper)(ZeroCCCompiler *c);
    void (*emit_v256_paddb)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_psubb)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_paddw)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_psubw)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_pmullw)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_paddd)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_psubd)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_pmulld)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_paddq)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_psubq)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_pand)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_por)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v256_pxor)(ZeroCCCompiler *c, int dst, int src1, int src2);
} ZeroCCBackendSIMD256;

typedef struct {
    /* 512-bit AVX-512 vector instruction emission (x86-64 EVEX) */
    void (*emit_v512_load_asm)(ZeroCCCompiler *c, int dst, int base, int32_t offset, FILE *out);
    void (*emit_v512_store_asm)(ZeroCCCompiler *c, int src, int base, int32_t offset, FILE *out);
    void (*emit_v512_addps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v512_subps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v512_mulps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v512_divps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v512_addpd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v512_subpd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v512_mulpd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v512_divpd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v512_andps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v512_vorps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    void (*emit_v512_vxorps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, FILE *out);
    /* AVX-512 Opmask and Predication (Sprint 201 & Sprint 205) */
    void (*emit_kmov_to_k1_asm)(ZeroCCCompiler *c, int src_gpr, FILE *out);
    void (*emit_kmov_to_k1_wide_asm)(ZeroCCCompiler *c, int src_gpr, int width, FILE *out); /* width 1 = kmovd, 2 = kmovq */
    void (*emit_kmov_from_k1_asm)(ZeroCCCompiler *c, int dst_gpr, FILE *out);
    void (*emit_kmov_to_k_asm)(ZeroCCCompiler *c, int k_dst, int src_gpr, FILE *out);
    void (*emit_kmov_from_k_asm)(ZeroCCCompiler *c, int dst_gpr, int k_src, FILE *out);
    void (*emit_kmov_kk_asm)(ZeroCCCompiler *c, int k_dst, int k_src, FILE *out);
    void (*emit_kand_asm)(ZeroCCCompiler *c, int k_dst, int k_src1, int k_src2, FILE *out);
    void (*emit_kor_asm)(ZeroCCCompiler *c, int k_dst, int k_src1, int k_src2, FILE *out);
    void (*emit_kxor_asm)(ZeroCCCompiler *c, int k_dst, int k_src1, int k_src2, FILE *out);
    void (*emit_knot_asm)(ZeroCCCompiler *c, int k_dst, int k_src, FILE *out);
    void (*emit_kortest_asm)(ZeroCCCompiler *c, int dst_gpr, int k_src1, int k_src2, int test_type, FILE *out);
    void (*emit_v512_blendps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int k_mask, FILE *out);
    void (*emit_v512_blendpd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int k_mask, FILE *out);
    void (*emit_v512_mask_load_asm)(ZeroCCCompiler *c, int dst, int base, int32_t offset, int z, FILE *out);
    void (*emit_v512_mask_store_asm)(ZeroCCCompiler *c, int src, int base, int32_t offset, int pd, FILE *out);
    void (*emit_v512_mask_addps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int z, FILE *out);
    void (*emit_v512_mask_subps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int z, FILE *out);
    void (*emit_v512_mask_mulps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int z, FILE *out);
    void (*emit_v512_mask_divps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int z, FILE *out);
    void (*emit_v512_mask_addpd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int z, FILE *out);
    void (*emit_v512_mask_subpd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int z, FILE *out);
    void (*emit_v512_mask_mulpd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int z, FILE *out);
    void (*emit_v512_mask_divpd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int z, FILE *out);
    void (*emit_v512_cmp_mask_asm)(ZeroCCCompiler *c, int dst_gpr, int src1, int src2, int imm_predicate, int cmp_type, FILE *out);
    /* AVX-512 Integer SIMD Assembly (Sprint 202) */
    void (*emit_v512_paddd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_psubd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_pmulld_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_paddq_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_psubq_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_pmullq_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_pandd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_pord_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_pxord_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_pandnd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_paddb_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_psubb_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_paddw_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_psubw_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_pmullw_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_pminsd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_pmaxsd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_pminud_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_pmaxud_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_permd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_permps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_minps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_maxps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_minpd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_maxpd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_pminsq_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_pmaxsq_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_pminuq_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_pmaxuq_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_psllvd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_fmadd231ph_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_comieqsh_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_comiltsh_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_comilesh_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_comigtsh_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_comigesh_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_comineqsh_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_cvtsi2sh_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_cvtsi642sh_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_cvtsh2si_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_cvtsh2si64_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_cvttsh2si_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_cvttsh2si64_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_addsh_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_subsh_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_mulsh_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_divsh_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_minsh_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_maxsh_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_sqrtsh_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_cvtss2sh_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_cvtsh2ss_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_cvtsd2sh_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_cvtsh2sd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_fmadd132sh_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_fmsub132sh_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_fnmadd132sh_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_fnmsub132sh_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_fmaddcph_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_fcmaddcph_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_mulcph_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_cmulcph_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_maxph_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_minph_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_divph_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_mulph_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_subph_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_addph_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_cvtne2ps2bf16_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_cvtneps2bf16_asm)(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
    void (*emit_v512_dpbf16ps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_permi2b_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_permt2b_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_multishiftqb_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_permb_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_dpwssds_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_dpwssd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_dpbusds_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_dpbusd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_psrlvd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_psravd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_psllvq_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_psrlvq_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_psravq_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, FILE *out);
    void (*emit_v512_cvtdq2ps_asm)(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
    void (*emit_v512_cvtps2dq_asm)(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
    void (*emit_v512_cvttps2dq_asm)(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
    void (*emit_v512_sqrtps_asm)(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
    void (*emit_v512_sqrtpd_asm)(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
    void (*emit_v512_pabsd_asm)(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
    void (*emit_v512_pabsq_asm)(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
    void (*emit_v512_sqrtph_asm)(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
    void (*emit_v512_cvtps2phx_asm)(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
    void (*emit_v512_cvtph2psx_asm)(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
    void (*emit_v512_cvtw2ph_asm)(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
    void (*emit_v512_cvtph2w_asm)(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
    void (*emit_v512_cvttph2w_asm)(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
    void (*emit_v512_popcntq_asm)(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
    void (*emit_v512_popcntd_asm)(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
    void (*emit_v512_compressw_asm)(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
    void (*emit_v512_compressb_asm)(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
    void (*emit_v512_expandw_asm)(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
    void (*emit_v512_expandb_asm)(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
    void (*emit_v512_conflictd_asm)(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
    void (*emit_v512_conflictq_asm)(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
    void (*emit_v512_expandd_asm)(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
    void (*emit_v512_expandq_asm)(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
    void (*emit_v512_compressd_asm)(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
    void (*emit_v512_compressq_asm)(ZeroCCCompiler *c, int dst, int src, int mask_mode, FILE *out);
    void (*emit_v512_gather_asm)(ZeroCCCompiler *c, int dst, int base, int idx, int scale, int op_type, FILE *out);
    void (*emit_v512_scatter_asm)(ZeroCCCompiler *c, int src, int base, int idx, int scale, int op_type, FILE *out);
    void (*emit_v512_broadcastss_asm)(ZeroCCCompiler *c, int dst, int base, FILE *out);
    void (*emit_v512_broadcastsd_asm)(ZeroCCCompiler *c, int dst, int base, FILE *out);
    void (*emit_v512_round_ps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int rc, int op_type, FILE *out);
    void (*emit_v512_round_pd_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int rc, int op_type, FILE *out);
    void (*emit_v512_bcast_arith_asm)(ZeroCCCompiler *c, int dst, int src1, int base, int is_double, int op_type, FILE *out);
    void (*emit_vl_mask_arith_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int z, int is_double, int op_type, int vl, FILE *out);
    void (*emit_vl_mask_int_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, int alu, int esz, int vl, FILE *out);
    void (*emit_vl_cmp_mask_asm)(ZeroCCCompiler *c, int dst_gpr, int src1, int src2, int imm_predicate, int cmp_type, int vl, FILE *out);
    void (*emit_vl_blend_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int esz, int vl, FILE *out);
    void (*emit_vl_mask_load_asm)(ZeroCCCompiler *c, int dst, int base, int32_t offset, int flags, int vl, FILE *out);
    void (*emit_vl_mask_store_asm)(ZeroCCCompiler *c, int src, int base, int32_t offset, int flags, int vl, FILE *out);
    void (*emit_vl_bcast_arith_asm)(ZeroCCCompiler *c, int dst, int src1, int base, int is_double, int op_type, int vl, FILE *out);
    /* 512-bit AVX-512 vector raw binary emission (x86-64 EVEX) */
    void (*emit_v512_load)(ZeroCCCompiler *c, int dst, int base, int32_t offset);
    void (*emit_v512_store)(ZeroCCCompiler *c, int src, int base, int32_t offset);
    void (*emit_v512_addps)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v512_subps)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v512_mulps)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v512_divps)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v512_addpd)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v512_subpd)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v512_mulpd)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v512_divpd)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v512_andps)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v512_vorps)(ZeroCCCompiler *c, int dst, int src1, int src2);
    void (*emit_v512_vxorps)(ZeroCCCompiler *c, int dst, int src1, int src2);
    /* AVX-512 Opmask and Predication (Sprint 201 & Sprint 205) */
    void (*emit_kmov_to_k1)(ZeroCCCompiler *c, int src_gpr);
    void (*emit_kmov_to_k1_wide)(ZeroCCCompiler *c, int src_gpr, int width); /* width 1 = kmovd, 2 = kmovq */
    void (*emit_kmov_from_k1)(ZeroCCCompiler *c, int dst_gpr);
    void (*emit_kmov_to_k)(ZeroCCCompiler *c, int k_dst, int src_gpr);
    void (*emit_kmov_from_k)(ZeroCCCompiler *c, int dst_gpr, int k_src);
    void (*emit_kmov_kk)(ZeroCCCompiler *c, int k_dst, int k_src);
    void (*emit_kand)(ZeroCCCompiler *c, int k_dst, int k_src1, int k_src2);
    void (*emit_kor)(ZeroCCCompiler *c, int k_dst, int k_src1, int k_src2);
    void (*emit_kxor)(ZeroCCCompiler *c, int k_dst, int k_src1, int k_src2);
    void (*emit_knot)(ZeroCCCompiler *c, int k_dst, int k_src);
    void (*emit_kortest)(ZeroCCCompiler *c, int dst_gpr, int k_src1, int k_src2, int test_type);
    void (*emit_v512_blendps)(ZeroCCCompiler *c, int dst, int src1, int src2, int k_mask);
    void (*emit_v512_blendpd)(ZeroCCCompiler *c, int dst, int src1, int src2, int k_mask);
    void (*emit_v512_mask_load)(ZeroCCCompiler *c, int dst, int base, int32_t offset, int z);
    void (*emit_v512_mask_store)(ZeroCCCompiler *c, int src, int base, int32_t offset, int pd);
    void (*emit_v512_mask_addps)(ZeroCCCompiler *c, int dst, int src1, int src2, int z);
    void (*emit_v512_mask_subps)(ZeroCCCompiler *c, int dst, int src1, int src2, int z);
    void (*emit_v512_mask_mulps)(ZeroCCCompiler *c, int dst, int src1, int src2, int z);
    void (*emit_v512_mask_divps)(ZeroCCCompiler *c, int dst, int src1, int src2, int z);
    void (*emit_v512_mask_addpd)(ZeroCCCompiler *c, int dst, int src1, int src2, int z);
    void (*emit_v512_mask_subpd)(ZeroCCCompiler *c, int dst, int src1, int src2, int z);
    void (*emit_v512_mask_mulpd)(ZeroCCCompiler *c, int dst, int src1, int src2, int z);
    void (*emit_v512_mask_divpd)(ZeroCCCompiler *c, int dst, int src1, int src2, int z);
    void (*emit_v512_cmp_mask)(ZeroCCCompiler *c, int dst_gpr, int src1, int src2, int imm_predicate, int cmp_type);
    /* AVX-512 Integer SIMD Raw Binary Emission (Sprint 202) */
    void (*emit_v512_paddd)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_psubd)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_pmulld)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_paddq)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_psubq)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_pmullq)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_pandd)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_pord)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_pxord)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_pandnd)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_paddb)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_psubb)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_paddw)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_psubw)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_pmullw)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_pminsd)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_pmaxsd)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_pminud)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_pmaxud)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_permd)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_permps)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_minps)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_maxps)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_minpd)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_maxpd)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_pminsq)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_pmaxsq)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_pminuq)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_pmaxuq)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_psllvd)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_fmadd231ph)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_comieqsh)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_comiltsh)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_comilesh)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_comigtsh)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_comigesh)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_comineqsh)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_cvtsi2sh)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_cvtsi642sh)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_cvtsh2si)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_cvtsh2si64)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_cvttsh2si)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_cvttsh2si64)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_addsh)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_subsh)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_mulsh)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_divsh)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_minsh)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_maxsh)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_sqrtsh)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_cvtss2sh)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_cvtsh2ss)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_cvtsd2sh)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_cvtsh2sd)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_fmadd132sh)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_fmsub132sh)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_fnmadd132sh)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_fnmsub132sh)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_fmaddcph)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_fcmaddcph)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_mulcph)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_cmulcph)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_maxph)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_minph)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_divph)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_mulph)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_subph)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_addph)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_cvtne2ps2bf16)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_cvtneps2bf16)(ZeroCCCompiler *c, int dst, int src, int mask_mode);
    void (*emit_v512_dpbf16ps)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_permi2b)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_permt2b)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_multishiftqb)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_permb)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_dpwssds)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_dpwssd)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_dpbusds)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_dpbusd)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_psrlvd)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_psravd)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_psllvq)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_psrlvq)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_psravq)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode);
    void (*emit_v512_cvtdq2ps)(ZeroCCCompiler *c, int dst, int src, int mask_mode);
    void (*emit_v512_cvtps2dq)(ZeroCCCompiler *c, int dst, int src, int mask_mode);
    void (*emit_v512_cvttps2dq)(ZeroCCCompiler *c, int dst, int src, int mask_mode);
    void (*emit_v512_sqrtps)(ZeroCCCompiler *c, int dst, int src, int mask_mode);
    void (*emit_v512_sqrtpd)(ZeroCCCompiler *c, int dst, int src, int mask_mode);
    void (*emit_v512_pabsd)(ZeroCCCompiler *c, int dst, int src, int mask_mode);
    void (*emit_v512_pabsq)(ZeroCCCompiler *c, int dst, int src, int mask_mode);
    void (*emit_v512_sqrtph)(ZeroCCCompiler *c, int dst, int src, int mask_mode);
    void (*emit_v512_cvtps2phx)(ZeroCCCompiler *c, int dst, int src, int mask_mode);
    void (*emit_v512_cvtph2psx)(ZeroCCCompiler *c, int dst, int src, int mask_mode);
    void (*emit_v512_cvtw2ph)(ZeroCCCompiler *c, int dst, int src, int mask_mode);
    void (*emit_v512_cvtph2w)(ZeroCCCompiler *c, int dst, int src, int mask_mode);
    void (*emit_v512_cvttph2w)(ZeroCCCompiler *c, int dst, int src, int mask_mode);
    void (*emit_v512_popcntq)(ZeroCCCompiler *c, int dst, int src, int mask_mode);
    void (*emit_v512_popcntd)(ZeroCCCompiler *c, int dst, int src, int mask_mode);
    void (*emit_v512_compressw)(ZeroCCCompiler *c, int dst, int src, int mask_mode);
    void (*emit_v512_compressb)(ZeroCCCompiler *c, int dst, int src, int mask_mode);
    void (*emit_v512_expandw)(ZeroCCCompiler *c, int dst, int src, int mask_mode);
    void (*emit_v512_expandb)(ZeroCCCompiler *c, int dst, int src, int mask_mode);
    void (*emit_v512_conflictd)(ZeroCCCompiler *c, int dst, int src, int mask_mode);
    void (*emit_v512_conflictq)(ZeroCCCompiler *c, int dst, int src, int mask_mode);
    void (*emit_v512_expandd)(ZeroCCCompiler *c, int dst, int src, int mask_mode);
    void (*emit_v512_expandq)(ZeroCCCompiler *c, int dst, int src, int mask_mode);
    void (*emit_v512_compressd)(ZeroCCCompiler *c, int dst, int src, int mask_mode);
    void (*emit_v512_compressq)(ZeroCCCompiler *c, int dst, int src, int mask_mode);
    void (*emit_v512_gather)(ZeroCCCompiler *c, int dst, int base, int idx, int scale, int op_type);
    void (*emit_v512_scatter)(ZeroCCCompiler *c, int src, int base, int idx, int scale, int op_type);
    void (*emit_v512_broadcastss)(ZeroCCCompiler *c, int dst, int base);
    void (*emit_v512_broadcastsd)(ZeroCCCompiler *c, int dst, int base);
    void (*emit_v512_round_ps)(ZeroCCCompiler *c, int dst, int src1, int src2, int rc, int op_type);
    void (*emit_v512_round_pd)(ZeroCCCompiler *c, int dst, int src1, int src2, int rc, int op_type);
    void (*emit_v512_bcast_arith)(ZeroCCCompiler *c, int dst, int src1, int base, int is_double, int op_type);
    void (*emit_vl_mask_arith)(ZeroCCCompiler *c, int dst, int src1, int src2, int z, int is_double, int op_type, int vl);
    void (*emit_vl_mask_int)(ZeroCCCompiler *c, int dst, int src1, int src2, int mask_mode, int alu, int esz, int vl);
    void (*emit_vl_cmp_mask)(ZeroCCCompiler *c, int dst_gpr, int src1, int src2, int imm_predicate, int cmp_type, int vl);
    void (*emit_vl_blend)(ZeroCCCompiler *c, int dst, int src1, int src2, int esz, int vl);
    void (*emit_vl_mask_load)(ZeroCCCompiler *c, int dst, int base, int32_t offset, int flags, int vl);
    void (*emit_vl_mask_store)(ZeroCCCompiler *c, int src, int base, int32_t offset, int flags, int vl);
    void (*emit_vl_bcast_arith)(ZeroCCCompiler *c, int dst, int src1, int base, int is_double, int op_type, int vl);
} ZeroCCBackendAVX512;

typedef struct {
    /* ARM SVE Scalable Vector Extension (Sprint 203) */
    void (*emit_sve_ptrue_asm)(ZeroCCCompiler *c, int pd, int esz, int pat, FILE *out);
    void (*emit_sve_pfalse_asm)(ZeroCCCompiler *c, int pd, FILE *out);
    void (*emit_sve_pstr_asm)(ZeroCCCompiler *c, int pn, int base, FILE *out);
    void (*emit_sve_pldr_asm)(ZeroCCCompiler *c, int pn, int base, FILE *out);
    void (*emit_sve_whilelt_asm)(ZeroCCCompiler *c, int pd, int esz, int r1, int r2, FILE *out);
    void (*emit_sve_cnt_asm)(ZeroCCCompiler *c, int rd, int esz, int pat, FILE *out);
    void (*emit_sve_ld1_asm)(ZeroCCCompiler *c, int zt, int pg, int base, int32_t offset, int esz, FILE *out);
    void (*emit_sve_st1_asm)(ZeroCCCompiler *c, int zt, int pg, int base, int32_t offset, int esz, FILE *out);
    void (*emit_sve_add_asm)(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp, FILE *out);
    void (*emit_sve_sub_asm)(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp, FILE *out);
    void (*emit_sve_mul_asm)(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp, FILE *out);
    void (*emit_sve_div_asm)(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp, FILE *out);
    void (*emit_sve_and_asm)(ZeroCCCompiler *c, int zd, int zn, int zm, FILE *out);
    void (*emit_sve_orr_asm)(ZeroCCCompiler *c, int zd, int zn, int zm, FILE *out);
    void (*emit_sve_eor_asm)(ZeroCCCompiler *c, int zd, int zn, int zm, FILE *out);
    void (*emit_sve_cmp_asm)(ZeroCCCompiler *c, int pd, int pg, int zn, int zm, int esz, int cond, int is_fp, FILE *out);
    void (*emit_sve_addv_asm)(ZeroCCCompiler *c, int zd, int pg, int zn, int esz, int is_fp, FILE *out);
    void (*emit_sve_qadd_asm)(ZeroCCCompiler *c, int zd, int zn, int zm, int esz, FILE *out);
    void (*emit_sve_qsub_asm)(ZeroCCCompiler *c, int zd, int zn, int zm, int esz, FILE *out);
    /* ARM SVE Scalable Vector Extension (Sprint 203) */
    void (*emit_sve_ptrue)(ZeroCCCompiler *c, int pd, int esz, int pat);
    void (*emit_sve_pfalse)(ZeroCCCompiler *c, int pd);
    void (*emit_sve_pstr)(ZeroCCCompiler *c, int pn, int base);
    void (*emit_sve_pldr)(ZeroCCCompiler *c, int pn, int base);
    void (*emit_sve_whilelt)(ZeroCCCompiler *c, int pd, int esz, int r1, int r2);
    void (*emit_sve_cnt)(ZeroCCCompiler *c, int rd, int esz, int pat);
    void (*emit_sve_ld1)(ZeroCCCompiler *c, int zt, int pg, int base, int32_t offset, int esz);
    void (*emit_sve_st1)(ZeroCCCompiler *c, int zt, int pg, int base, int32_t offset, int esz);
    void (*emit_sve_add)(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp);
    void (*emit_sve_sub)(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp);
    void (*emit_sve_mul)(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp);
    void (*emit_sve_div)(ZeroCCCompiler *c, int zd, int pg, int zn, int zm, int esz, int is_fp);
    void (*emit_sve_and)(ZeroCCCompiler *c, int zd, int zn, int zm);
    void (*emit_sve_orr)(ZeroCCCompiler *c, int zd, int zn, int zm);
    void (*emit_sve_eor)(ZeroCCCompiler *c, int zd, int zn, int zm);
    void (*emit_sve_cmp)(ZeroCCCompiler *c, int pd, int pg, int zn, int zm, int esz, int cond, int is_fp);
    void (*emit_sve_addv)(ZeroCCCompiler *c, int zd, int pg, int zn, int esz, int is_fp);
    void (*emit_sve_qadd)(ZeroCCCompiler *c, int zd, int zn, int zm, int esz);
    void (*emit_sve_qsub)(ZeroCCCompiler *c, int zd, int zn, int zm, int esz);
} ZeroCCBackendSVE;

typedef struct {
    /* RISC-V Vector Extension (RVV 1.0 - Sprint 204) */
    void (*emit_rvv_vsetvli_asm)(ZeroCCCompiler *c, int rd, int rs1, int esz, int lmul, FILE *out);
    void (*emit_rvv_vle_asm)(ZeroCCCompiler *c, int vd, int rs1, int esz, FILE *out);
    void (*emit_rvv_vse_asm)(ZeroCCCompiler *c, int vs3, int rs1, int esz, FILE *out);
    void (*emit_rvv_vadd_asm)(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp, FILE *out);
    void (*emit_rvv_vsub_asm)(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp, FILE *out);
    void (*emit_rvv_vmul_asm)(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp, FILE *out);
    void (*emit_rvv_vdiv_asm)(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp, FILE *out);
    void (*emit_rvv_vand_asm)(ZeroCCCompiler *c, int vd, int vs1, int vs2, FILE *out);
    void (*emit_rvv_vor_asm)(ZeroCCCompiler *c, int vd, int vs1, int vs2, FILE *out);
    void (*emit_rvv_vxor_asm)(ZeroCCCompiler *c, int vd, int vs1, int vs2, FILE *out);
    void (*emit_rvv_vcmp_asm)(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int cond, int is_fp, FILE *out);
    void (*emit_rvv_vredsum_asm)(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp, FILE *out);
    void (*emit_rvv_vmv_v_x_asm)(ZeroCCCompiler *c, int vd, int rs1, int esz, FILE *out);
    void (*emit_rvv_vfmv_v_f_asm)(ZeroCCCompiler *c, int vd, int fs1, int esz, FILE *out);
    void (*emit_rvv_vmv_x_s_asm)(ZeroCCCompiler *c, int rd, int vs2, int esz, FILE *out);
    void (*emit_rvv_vfmv_f_s_asm)(ZeroCCCompiler *c, int fd, int vs2, int esz, FILE *out);
    void (*emit_rvv_vlse_asm)(ZeroCCCompiler *c, int vd, int rs1, int rs2, int esz, FILE *out);
    void (*emit_rvv_vsse_asm)(ZeroCCCompiler *c, int vs3, int rs1, int rs2, int esz, FILE *out);
    void (*emit_rvv_vluxei_asm)(ZeroCCCompiler *c, int vd, int rs1, int vs2, int esz, FILE *out);
    void (*emit_rvv_vsuxei_asm)(ZeroCCCompiler *c, int vs3, int rs1, int vs2, int esz, FILE *out);
    void (*emit_vshufps_asm)(ZeroCCCompiler *c, int dst, int src1, int src2, int imm, FILE *out);
    void (*emit_vcvt_si2ss_asm)(ZeroCCCompiler *c, int dst, int src, FILE *out);
    void (*emit_vcvt_ss2si_asm)(ZeroCCCompiler *c, int dst, int src, FILE *out);
    /* RISC-V Vector Extension (RVV 1.0 - Sprint 204) */
    void (*emit_rvv_vsetvli)(ZeroCCCompiler *c, int rd, int rs1, int esz, int lmul);
    void (*emit_rvv_vle)(ZeroCCCompiler *c, int vd, int rs1, int esz);
    void (*emit_rvv_vse)(ZeroCCCompiler *c, int vs3, int rs1, int esz);
    void (*emit_rvv_vadd)(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp);
    void (*emit_rvv_vsub)(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp);
    void (*emit_rvv_vmul)(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp);
    void (*emit_rvv_vdiv)(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp);
    void (*emit_rvv_vand)(ZeroCCCompiler *c, int vd, int vs1, int vs2);
    void (*emit_rvv_vor)(ZeroCCCompiler *c, int vd, int vs1, int vs2);
    void (*emit_rvv_vxor)(ZeroCCCompiler *c, int vd, int vs1, int vs2);
    void (*emit_rvv_vcmp)(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int cond, int is_fp);
    void (*emit_rvv_vredsum)(ZeroCCCompiler *c, int vd, int vs1, int vs2, int esz, int is_fp);
    void (*emit_rvv_vmv_v_x)(ZeroCCCompiler *c, int vd, int rs1, int esz);
    void (*emit_rvv_vfmv_v_f)(ZeroCCCompiler *c, int vd, int fs1, int esz);
    void (*emit_rvv_vmv_x_s)(ZeroCCCompiler *c, int rd, int vs2, int esz);
    void (*emit_rvv_vfmv_f_s)(ZeroCCCompiler *c, int fd, int vs2, int esz);
    void (*emit_rvv_vlse)(ZeroCCCompiler *c, int vd, int rs1, int rs2, int esz);
    void (*emit_rvv_vsse)(ZeroCCCompiler *c, int vs3, int rs1, int rs2, int esz);
    void (*emit_rvv_vluxei)(ZeroCCCompiler *c, int vd, int rs1, int vs2, int esz);
    void (*emit_rvv_vsuxei)(ZeroCCCompiler *c, int vs3, int rs1, int vs2, int esz);
} ZeroCCBackendRVV;

typedef struct {

    /* GNU __int128 (Sprint 109): 128-bit integer ops on a (lo,hi) GPR pair.
     * NULL on backends that do not implement __int128 (the lowering rejects
     * 128-bit codegen on those targets). x86-64 only for now. */
    void (*emit_add128)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
    void (*emit_sub128)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
    void (*emit_mul128)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
    /* MUL128 with dst AND both sources spilled (Sprint 109): compute the low
     * 128 bits of a*b directly between frame slots, reading/writing memory
     * throughout. Required because MUL128 writes d partway through the
     * sequence (so d may not alias a source half) and on ISAs with a single
     * 128-bit scratch pair (x86-64) no register pair remains for the third
     * value. Implementations must use only the working registers reserved
     * around OP_MUL128 by the VREG_0/VREG_2 pseudo-intervals (rax/rdx on
     * x86-64, x0/x1 on aarch64, a0/a1 on riscv64). Offsets are frame-relative
     * (already frame-disp adjusted). NULL where unsupported. */
    void (*emit_mul128_spilled)(ZeroCCCompiler *c,
                                int32_t d_lo_off, int32_t d_hi_off,
                                int32_t a_lo_off, int32_t a_hi_off,
                                int32_t b_lo_off, int32_t b_hi_off);
    /* MUL128 with a MIX of register-pair and frame-slot operands (Sprint 109
     * 1-scratch-pair fix): needed when exactly one or two of (d, a, b) are
     * spilled and the ISA has a single 128-bit scratch pair. Each operand is
     * either REG (physical register pair in *_lo / *_hi) or MEM (frame-relative
     * displacements of the lo/hi slots), selected by the *_mem flags. */
    void (*emit_mul128_mixed)(ZeroCCCompiler *c,
                              int d_mem, int d_lo, int d_hi,
                              int a_mem, int a_lo, int a_hi,
                              int b_mem, int b_lo, int b_hi);
    /* ADD128/SUB128/AND128/OR128/XOR128 with src2 AND dst in frame slots,
     * src1 register-resident or spilled (Sprint 109 1-scratch-pair fix):
     * d = a OP b computed through a single working register (rax on
     * x86-64), b and d read/written directly from frame slots. The x86-64
     * register-form emits are two-step (`mov d, a; alu d, b`), which is NOT
     * d==b alias-safe, so the spilled-dst + spilled-src2 combination cannot
     * reuse a scratch pair in place. a_mem selects a's home (0: physical
     * registers in a_lo/a_hi; 1: frame displacements). The b/d offsets are
     * frame displacements. NULL where the backend's two scratch pairs already
     * cover these cases. */
    void (*emit_bin128_sp)(ZeroCCCompiler *c, int op, int a_mem,
                           int a_lo, int a_hi,
                           int32_t b_lo, int32_t b_hi,
                           int32_t d_lo, int32_t d_hi);
    /* Same as emit_bin128_sp for the -S assembly-text path (Sprint 109). */
    void (*emit_bin128_sp_asm)(ZeroCCCompiler *c, int op, int a_mem,
                               int a_lo, int a_hi,
                               int32_t b_lo, int32_t b_hi,
                               int32_t d_lo, int32_t d_hi, FILE *out);
    /* -S twin of emit_mul128_mixed (Sprint 109): reg/mem per operand. */
    void (*emit_mul128_mixed_asm)(ZeroCCCompiler *c,
                                  int d_mem, int d_lo, int d_hi,
                                  int a_mem, int a_lo, int a_hi,
                                  int b_mem, int b_lo, int b_hi, FILE *out);
    void (*emit_and128)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
    void (*emit_or128)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
    void (*emit_xor128)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
    void (*emit_not128)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi);
    void (*emit_neg128)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi);
    void (*emit_shl128)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi, int shift);
    void (*emit_shr128)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi, int shift);
    void (*emit_sar128)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi, int shift);
    void (*emit_cmp128)(ZeroCCCompiler *c, int a_lo, int a_hi, int b_lo, int b_hi);
    void (*emit_load128)(ZeroCCCompiler *c, int dlo, int dhi, int base, int32_t offset);
    void (*emit_store128)(ZeroCCCompiler *c, int s_lo, int s_hi, int base, int32_t offset);
    void (*emit_zext64_128)(ZeroCCCompiler *c, int dlo, int dhi, int src);
    void (*emit_sext64_128)(ZeroCCCompiler *c, int dlo, int dhi, int src);
    void (*emit_trunc128_64)(ZeroCCCompiler *c, int dst, int s_lo);

    /* Sprint 170 (rv32 i64): 64-bit integer ops on a (lo,hi) pair of 32-bit
     * GPRs. Emitted only for --target riscv32; on the 64-bit ISAs width-8
     * values stay single-register and these are NULL. The pair emitters must
     * be alias-safe for d==a and d==b (in-place compound ops) and may use
     * only the reserved t0/t2/t5 scratch (never an allocatable register).
     * DIV64/MOD64/UDIV64/UMOD64 are Phase 3 (libgcc __divdi3/__moddi3/...); they
     * are NULL until then and the lowering keeps the pre-Sprint-170 path. */
    void (*emit_add64)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
    void (*emit_sub64)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
    void (*emit_mul64)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
    void (*emit_and64)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
    void (*emit_or64)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
    void (*emit_xor64)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
    void (*emit_not64)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi);
    void (*emit_neg64)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi);
    void (*emit_shl64)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi, int cnt);
    void (*emit_shr64)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi, int cnt);
    void (*emit_sar64)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi, int cnt);
    /* CMP64: record the (lo,hi) operand pairs for flag re-materialization by
     * emit_cond_set / the jcond family (RISC-V has no flags register). */
    void (*emit_cmp64)(ZeroCCCompiler *c, int a_lo, int a_hi, int b_lo, int b_hi);
    void (*emit_mov64)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi);
    void (*emit_load64)(ZeroCCCompiler *c, int dlo, int dhi, int base, int32_t offset);
    void (*emit_store64)(ZeroCCCompiler *c, int s_lo, int s_hi, int base, int32_t offset);
    void (*emit_zext32_64)(ZeroCCCompiler *c, int dlo, int dhi, int src);
    void (*emit_sext32_64)(ZeroCCCompiler *c, int dlo, int dhi, int src);
    void (*emit_trunc64_32)(ZeroCCCompiler *c, int dst, int s_lo, int s_hi);
    void (*emit_mov64_imm)(ZeroCCCompiler *c, int dlo, int dhi, int64_t imm);
    void (*emit_div64)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
    void (*emit_mod64)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
    void (*emit_udiv64)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);
    void (*emit_umod64)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi);

    /* Sprint 170 (rv32 i64) -S (assembly-text) counterparts of the pair
     * emitters above; NULL on backends without rv32 64-bit support. */
    void (*emit_add64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);
    void (*emit_sub64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);
    void (*emit_mul64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);
    void (*emit_and64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);
    void (*emit_or64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);
    void (*emit_xor64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);
    void (*emit_not64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi, FILE *out);
    void (*emit_neg64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi, FILE *out);
    void (*emit_shl64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi, int cnt, FILE *out);
    void (*emit_shr64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi, int cnt, FILE *out);
    void (*emit_sar64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi, int cnt, FILE *out);
    void (*emit_cmp64_asm)(ZeroCCCompiler *c, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);
    void (*emit_mov64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi, FILE *out);
    void (*emit_load64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int base, int32_t offset, FILE *out);
    void (*emit_store64_asm)(ZeroCCCompiler *c, int s_lo, int s_hi, int base, int32_t offset, FILE *out);
    void (*emit_zext32_64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int src, FILE *out);
    void (*emit_sext32_64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int src, FILE *out);
    void (*emit_trunc64_32_asm)(ZeroCCCompiler *c, int dst, int s_lo, int s_hi, FILE *out);
    void (*emit_mov64_imm_asm)(ZeroCCCompiler *c, int dlo, int dhi, int64_t imm, FILE *out);
    void (*emit_div64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);
    void (*emit_mod64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);
    void (*emit_udiv64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);
    void (*emit_umod64_asm)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);

    /* GNU __int128 -S (assembly-text) counterparts of the MC emitters above.
     * NULL on backends without 128-bit support; asm_emitter.c dispatches the
     * OP_*128 ops through these so `zerocc -S` emits real code instead of the
     * `# UNKNOWN` fallback (Sprint 109 128-bit ALU fix). */
    void (*emit_add128_asm)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);
    void (*emit_sub128_asm)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);
    void (*emit_mul128_asm)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);
    /* ASM-text version of emit_mul128_spilled (Sprint 109). */
    void (*emit_mul128_spilled_asm)(ZeroCCCompiler *c,
                                    int32_t d_lo_off, int32_t d_hi_off,
                                    int32_t a_lo_off, int32_t a_hi_off,
                                    int32_t b_lo_off, int32_t b_hi_off, FILE *out);
    void (*emit_and128_asm)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);
    void (*emit_or128_asm)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);
    void (*emit_xor128_asm)(ZeroCCCompiler *c, int dlo, int dhi, int a_lo, int a_hi, int b_lo, int b_hi, FILE *out);
    void (*emit_not128_asm)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi, FILE *out);
    void (*emit_neg128_asm)(ZeroCCCompiler *c, int dlo, int dhi, int s_lo, int s_hi, FILE *out);
    void (*emit_load128_asm)(ZeroCCCompiler *c, int dlo, int dhi, int base, int32_t offset, FILE *out);
    void (*emit_store128_asm)(ZeroCCCompiler *c, int s_lo, int s_hi, int base, int32_t offset, FILE *out);
    void (*emit_trunc128_64_asm)(ZeroCCCompiler *c, int dst, int s_lo, FILE *out);
    /* Sprint 174 (rv32 i64 Phase 4): 64-bit pair signed overflow checks on rv32. */
    void (*emit_ovf_trap64)(ZeroCCCompiler *c, int rlo, int rhi, int alo, int ahi, int blo, int bhi, int width, int op);
    void (*emit_ovf_trap64_asm)(ZeroCCCompiler *c, int rlo, int rhi, int alo, int ahi, int blo, int bhi, int width, int op, FILE *out);
} ZeroCCBackendInt128;
typedef struct ZeroCCISABackend {
    ZeroCCISA isa;
    const TargetTraits *traits;  /* Target architecture & platform traits */
    const ISARegInfo *regs;
    const ISACallingConvention *conv;  /* Calling convention tables */

    /* core capability group: mandatory, embedded by value - every backend
     * must provide it. */
    ZeroCCBackendCore core;

    /* Optional capability groups: NULL-able pointers. A NULL group pointer
     * means the backend lacks the capability entirely (e.g. aarch64 has no
     * avx512 group); it replaces hundreds of zero-initialized fields. Any
     * access through an optional group must either be dominated by a
     * capability check (target ISA, traits, or a group/field NULL check) or
     * be on an IR path only that capability can produce. */
    ZeroCCBackendSIMD128 *simd128;
    ZeroCCBackendSIMD256 *simd256;
    ZeroCCBackendAVX512 *avx512;
    ZeroCCBackendSVE *sve;
    ZeroCCBackendRVV *rvv;
    ZeroCCBackendInt128 *int128;

    /* Frame pointer */
    int fp_reg;        /* Frame pointer register index */
    int sp_reg;        /* Stack pointer register index */

    /* Scratch registers for spilling (ISA-specific, non-argument/return registers) */
    int scratch_reg1;  /* First scratch register (e.g., r10 on x86, x9 on AArch64, t0 on RISC-V) */
    int scratch_reg2;  /* Second scratch register (e.g., r11 on x86, x10 on AArch64, t1 on RISC-V) */
    int fp_scratch_reg1; /* FP scratch for spilled FP src1/dest (outside the 0-7 XMM pool) */
    int fp_scratch_reg2; /* FP scratch for spilled FP src2 */

    /* 128-bit spill scratch (Sprint 109 GPR128 spill fix): up to 2 pairs of GPRs,
     * each (g128_scratch_lo[k], g128_scratch_hi[k]). These are RESERVED -- excluded
     * from both the 64-bit GPR pool and the GPR128 value pool -- so they never hold a
     * live value. A spilled REG_CLASS_GPR128 temp is reloaded into one of these (lo,hi)
     * pairs so the high half is not lost (and stored back on both slots). */
    int g128_scratch_lo[2];
    int g128_scratch_hi[2];
    int g128_scratch_pair_count;

    /* Callee-save frame reserve in bytes (ISA-specific: 48 for x86, 96 for AArch64/RISC-V) */
    int callee_save_frame_reserve;
} ZeroCCISABackend;

/* Backend registry */
extern ZeroCCISABackend x86_64_backend;
extern ZeroCCISABackend aarch64_backend;
extern ZeroCCISABackend aarch32_backend;  /* Sprint 185: ARMv7-A 32-bit */
extern ZeroCCISABackend riscv64_backend;
extern ZeroCCISABackend riscv32_backend;
const ZeroCCISABackend *zero_cc_get_backend(ZeroCCISA isa);
const ZeroCCISABackend *zero_cc_get_native_backend(void);

/* Convenience macro for compiler access */
#define BE(c) ((c)->isa_backend)

/* Frame slot addressing (Option 4: -fomit-frame-pointer). Frame-slot IR
 * operands (OP_MOV / OP_MOV_MEM / OP_LEA / OP_FLOAD / OP_FSTORE /
 * OP_PARAM_SAVE_* / spills / callee-save slots) are recorded FP-relative.
 * When the frame pointer is omitted for a fixed-frame function, slots are
 * addressed from SP with a constant delta (LoweringState.frame_delta);
 * these accessors keep every emission site uniform. Implemented in ir.c. */
int zero_cc_frame_base_reg(const ZeroCCCompiler *c);   /* fp_reg or sp_reg */
int32_t zero_cc_frame_disp_at(const ZeroCCCompiler *c, int32_t off, int32_t extra_sp);
int32_t zero_cc_frame_disp(const ZeroCCCompiler *c, int32_t off); /* off + delta */

/* Helper functions for calling convention access */
static inline int backend_get_int_arg_reg(const ZeroCCISABackend *be, int idx) {
    if (be->conv && idx < be->conv->int_arg_reg_count) {
        return be->conv->int_arg_regs[idx];
    }
    return -1;  /* Stack-passed */
}

static inline int backend_get_fp_arg_reg(const ZeroCCISABackend *be, int idx) {
    if (be->conv && idx < be->conv->fp_arg_reg_count) {
        return be->conv->fp_arg_regs[idx];
    }
    return -1;  /* Stack-passed */
}

/* ASM emission initialization functions */
void x86_init_asm_emission(ZeroCCISABackend *be);

/* Phase 3b: emit the raw trampoline stub for a capturing nested function
 * (called from the nested-compile loop in compile.h right after the
 * nested fn's body is emitted). MC paths only (JIT + raw AOT); the -S
 * path cannot represent the raw stub bytes and leaves the symbol
 * undefined (same pre-existing limitation on all three ISAs). */
void zero_cc_x86_emit_tramp_stub(ZeroCCCompiler *c, const ZeroCCFunction *nf);
void zero_cc_aarch64_emit_tramp_stub(ZeroCCCompiler *c, const ZeroCCFunction *nf);
void zero_cc_aarch32_emit_tramp_stub(ZeroCCCompiler *c, const ZeroCCFunction *nf);
void zero_cc_riscv_emit_tramp_stub(ZeroCCCompiler *c, const ZeroCCFunction *nf);

/* Sprint 99: emit the absolute jump to an already-emitted code label for
 * OP_NONLOCAL_GOTO (AOT relocations: ADR_PREL_PG_HI21/ADD_ABS_LO12_NC or
 * PCREL_HI20/PCREL_LO12_I against a local label symbol at text_offset).
 * Called from the shared MC path after the FP/SP restore. */
void zero_cc_aarch64_emit_nonlocal_goto_jump(ZeroCCCompiler *c, size_t text_offset);
void zero_cc_riscv_emit_nonlocal_goto_jump(ZeroCCCompiler *c, size_t text_offset);
void aarch64_init_asm_emission(ZeroCCISABackend *be);
void riscv64_init_asm_emission(ZeroCCISABackend *be);
/* Build the AArch32 vtable from the AArch64 table (see aarch32.c): copy the
 * shared FP/NEON infrastructure + override the 32-bit integer fields. Must be
 * called before aarch64_init_asm_emission(&aarch64_backend) fills asm pointers. */
void aarch32_init_backend(void);
/* Build the RV32 vtable from the RV64 table (see riscv32.c). Must be
 * called before riscv64_init_asm_emission(&riscv32_backend). */
void riscv32_init_backend(void);

#endif /* ZERO_CC_ISA_BACKEND_H */
