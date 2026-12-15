#ifndef ZERO_CC_ISA_BACKEND_H
#define ZERO_CC_ISA_BACKEND_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>

/* Forward declarations */
typedef struct ZeroCCCompiler ZeroCCCompiler;
typedef struct ZeroCCType ZeroCCType;
typedef struct ZeroCCFunction ZeroCCFunction;
typedef struct TargetTraits TargetTraits;
typedef struct TargetRegDesc TargetRegDesc;
/* Extension vtables live in isa_backend_<ext>.h; include that header to use the fields. */
typedef struct ZeroCCBackendSIMD128 ZeroCCBackendSIMD128;
typedef struct ZeroCCBackendSIMD256 ZeroCCBackendSIMD256;
typedef struct ZeroCCBackendAVX512 ZeroCCBackendAVX512;
typedef struct ZeroCCBackendSVE ZeroCCBackendSVE;
typedef struct ZeroCCBackendRVV ZeroCCBackendRVV;
typedef struct ZeroCCBackendInt128 ZeroCCBackendInt128;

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
    /* Sprint 492 (S-D): dst = src1 OP $imm (OP_ADD/SUB/AND/OR/XOR/SHL/SHR/SAR
     * with temp_src2 == TEMP_NONE), and CMP against $imm. NULL on backends
     * without immediate forms; only x86-64 sets them this sprint. */
    void (*emit_alu_imm_asm)(ZeroCCCompiler *c, uint16_t op, int dst, int src1, int64_t imm, FILE *out);
    void (*emit_cmp_imm_asm)(ZeroCCCompiler *c, int src1, int64_t imm, FILE *out);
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
    /* Sprint 492 (S-D): immediate-form ALU/CMP (folded MOV_IMM src2).
     * Sprint 538 (S-D part 2): non-x86 backends set these too;
     * alu_imm_encodable is the fold gate's per-target range predicate
     * (op is OP_ADD/SUB/AND/OR/XOR/SHL/SHR/SAR/CMP). A backend that
     * sets emit_alu_imm must set the predicate and both asm twins. */
    void (*emit_alu_imm)(ZeroCCCompiler *c, uint16_t op, int dst, int src1, int64_t imm);
    void (*emit_cmp_imm)(ZeroCCCompiler *c, int src1, int64_t imm);
    bool (*alu_imm_encodable)(ZeroCCCompiler *c, uint16_t op, int64_t imm);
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
    /* Sprint 574: 128-bit CAS (OP_ATOMIC_CMPXCHG width 16). Operand
     * pairs are GPR128 temps; a *_disp of INT32_MAX means the register
     * form, otherwise the operand home is the frame slot at that
     * displacement (lo half; hi half at disp-8) and the register
     * arguments are placeholders. dst_disp likewise selects storing
     * the actual pair back to its spill slot. Only x86-64
     * (cmpxchg16b) and AArch64 (ldaxp/stlxp) implement it; lowering
     * never emits width 16 elsewhere. */
    void (*emit_atomic_cmpxchg128)(ZeroCCCompiler *c, int dst_lo, int dst_hi,
                                   int addr_reg, int exp_lo, int exp_hi,
                                   int des_lo, int des_hi,
                                   int32_t dst_disp, int32_t addr_disp,
                                   int32_t exp_disp, int32_t des_disp);
    void (*emit_atomic_cmpxchg128_asm)(ZeroCCCompiler *c, int dst_lo, int dst_hi,
                                       int addr_reg, int exp_lo, int exp_hi,
                                       int des_lo, int des_hi,
                                       int32_t dst_disp, int32_t addr_disp,
                                       int32_t exp_disp, int32_t des_disp,
                                       FILE *out);
    void (*emit_atomic_xchg)(ZeroCCCompiler *c, int dst_reg, int addr_reg, int val_reg, int width);
    void (*emit_mfence)(ZeroCCCompiler *c);
    /* Sprint 539: text-twin atomic emission. op is the IR opcode
     * (OP_ATOMIC_* / OP_MFENCE); val is val/expected, desired only for
     * cmpxchg forms. NULL leaves the op unemitted (pre-539 behavior). */
    void (*emit_atomic_asm)(ZeroCCCompiler *c, int op, int dst_reg, int addr_reg,
                            int val_reg, int desired_reg, int width, FILE *out);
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
#define BE(c) ((c)->tgt.isa_backend)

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
 * path emits the text twin below (Sprint 569, isa/tramp_asm.c). */
void zero_cc_x86_emit_tramp_stub(ZeroCCCompiler *c, const ZeroCCFunction *nf);
void zero_cc_aarch64_emit_tramp_stub(ZeroCCCompiler *c, const ZeroCCFunction *nf);
void zero_cc_aarch32_emit_tramp_stub(ZeroCCCompiler *c, const ZeroCCFunction *nf);
void zero_cc_riscv_emit_tramp_stub(ZeroCCCompiler *c, const ZeroCCFunction *nf);
void zero_cc_emit_tramp_stub_asm(ZeroCCCompiler *c, const ZeroCCFunction *nf);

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
