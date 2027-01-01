/* Two-Pass IR: Instruction Buffer */
#ifndef ZERO_CC_IR_H
#define ZERO_CC_IR_H

#include <stdint.h>
#include <string.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdlib.h>
#include <stdio.h>
#include "zero_cc/types/vregs.h"

/* Forward declaration */
typedef struct ZeroCCCompiler ZeroCCCompiler;


/* Call argument tracking constants. Must stay >= ZERO_CC_MAX_PARAMS so a
 * call can pass every parameter of the largest representable function. */
#define IR_CALL_MAX_ARGS 256
#define IR_CALL_MAX_SITES 1024

/* Special register constants (Joint 6.2, Sprint 1506: REG_FLAGS is distinct
 * from FLAGS_NONE (0xFF) and zero-init (0); legacy 0xFE sentinel retired in
 * Sprint 1541). */
#define REG_FLAGS  1     /* Special flag register for explicit flag dependency tracking (uint8 flags fields) */
#define FLAGS_NONE 0xFF  /* Sentinel: instruction neither sets nor reads CPU flags */

/* Sprint 155: No-temp sentinel for the 32-bit Instr temp fields, decoupled
 * from the 16-bit user temp range (0..65535) and the VREG_TAG_BIT physical
 * register range (0x40000000u..). Fits in positive int32_t. */
#define TEMP_NONE 0x7FFFFFFFu  /* "no temp" sentinel; zc_alloc_temp skips it */

/* OP_CALL_ARG pseudo-instruction: emitted immediately after OP_CALL, one per
 * argument beyond the first two (which live in OP_CALL.temp_src1/temp_src2).
 * OP_CALL_ARG carries a single call argument: temp_src1 = argument temp,
 * cond = is_fp flag (0=int, 1=FP, 2=indirect callee, 3=sret), width = stack
 * position (255 = register argument). OP_CALL_ARG instructions travel with
 * their OP_CALL in the instruction stream, eliminating the need for an
 * instr_index-keyed side table. (Sprint 151c: IR cleanup.) */
#define OP_CALL_ARG_PSEUDO 0  /* marker; real opcode assigned in Opcode enum below */
#define ZC_CALL_FLAG_SIBLING 0x01 /* alias_group flag on OP_CALL: sibling tail call (Sprint 234) */
#define ZC_CALL_FLAG_MS_ABI  0x02 /* alias_group flag on OP_CALL: Microsoft x64 calling convention */

/* ==========================================================================
 * Inline asm (GNU __asm__) - Sprint 135, Phase 1 (x86-64 AOT text path).
 *
 * The template string and operand/clobber payload travel with the OP_ASM in
 * the instruction stream (Sprint 154, Priority #10 IR cleanup - folded in
 * the same way Sprint 151c folded IRCallArgs into OP_CALL_ARG; the former
 * instr_index-keyed IRAsmArgs side table is gone).  The OP_ASM anchor packs:
 *   temp_dest = operand count (0..16)
 *   cond      = has_memory | is_goto<<1
 *   width     = goto label count (0..8)
 *   imm       = clobber mask (14-bit GPR pool mask)
 *   imm64     = template string pointer (compiler-owned storage)
 * followed by one OP_ASM_ARG per operand and one OP_ASM_LABEL per goto
 * label.  IRAsmArgs is a transient view populated by ir_asm_args_collect
 * for the emitters.
 * The operand temps are ordinary temps -
 * output r/in-out temps are DEFINED by the OP_ASM, input r temps are USED,
 * and m operands carry an ADDRESS temp (the template gets a (%reg) form).
 * Constraint subset for Phase 1: r/m (with =, + prefixes), matching digits
 * 0-7, and the x86 fixed-register letters a/b/c/d/S/D (pre-colored via the
 * same mechanism as ABI parameter slots). "memory"/"cc" and GPR-name
 * clobbers are supported; "memory" (or volatile) makes the op a full
 * memory barrier for the optimizer passes.
 * ========================================================================== */
#define IR_ASM_MAX_OPERANDS 16

/* Operand kinds for IRAsmOperand.kind */
typedef enum {
    ZC_ASM_OP_OUT_R = 0,  /* "=r" output; OP_ASM defines `temp` */
    ZC_ASM_OP_IN_R,       /* "r" input; OP_ASM uses `temp` */
    ZC_ASM_OP_INOUT_R,    /* "+r" in-out; digit is the binding index */
    ZC_ASM_OP_OUT_M,      /* "=m" output; `temp` = address, written by asm */
    ZC_ASM_OP_IN_M        /* "m" input; `temp` = address, read by asm */
} ZeroCCAsmOpKind;

typedef struct {
    uint8_t  kind;       /* ZeroCCAsmOpKind */
    uint8_t  width;      /* C width in BITS for r ops: 8/16/32/64 (0 for m) */
    int16_t  digit;      /* bound output index for IN_R (digit constraint) /
                          * INOUT_R, or -1 for a plain operand */
    int16_t  fixed_reg;  /* x86 GPR pool index for a/b/c/d/S/D, -1 otherwise */
    int32_t  temp;       /* value temp (r) / address temp (m) */
} IRAsmOperand;

#define IR_ASM_MAX_LABELS   8

/* Sprint 154: transient read view of the payload of one OP_ASM (populated
 * by ir_asm_args_collect from the anchor + its OP_ASM_ARG/OP_ASM_LABEL
 * pseudo-run).  `template_str` and `goto_label_names` point at
 * compiler-owned storage.  NOT stored anywhere - the payload lives in the
 * instruction stream. */
typedef struct {
    const char *template_str;  /* concatenated template (NUL-terminated) */
    IRAsmOperand ops[IR_ASM_MAX_OPERANDS];
    int op_count;
    uint32_t clobber_mask;     /* x86 GPR pool-index bits (0=rax 1=rbx 2=rcx
                                 * 3=rdx 4=rsi 5=rdi 6..13=r8..r15); 0 = none */
    int has_memory;            /* "memory" clobber or volatile: full memory
                                 * barrier (DCE/LICM/GVN/mem2reg respect it) */
    int is_goto;
    const char *goto_label_names[IR_ASM_MAX_LABELS];
    uint16_t goto_labels[IR_ASM_MAX_LABELS];
    int goto_label_count;
} IRAsmArgs;

/* Sprint 154: collect the payload of the OP_ASM at instr_index into `out`
 * (a stack IRAsmArgs).  Returns `out` on success, NULL if the instruction
 * is not an OP_ASM anchor.  Replaces the former ir_asm_args_find side-table
 * lookup. (Defined in ir.c - ir.h is also included with an incomplete
 * ZeroCCCompiler.) */
const IRAsmArgs *ir_asm_args_collect(const ZeroCCCompiler *c,
                                     size_t instr_index,
                                     IRAsmArgs *out);

/* Per-call metadata collected from OP_CALL_FPSLOT and OP_CALL_RANGE
 * pseudo-instructions following OP_CALL (and its OP_CALL_ARG run). */
typedef struct {
    /* Sprint 728: sized to IR_CALL_MAX_ARGS; the old 16-entry cap dropped
     * FP args 17+ and the MC consumer read past the array. */
    int32_t fp_offsets[IR_CALL_MAX_ARGS];
    uint8_t fp_kinds[IR_CALL_MAX_ARGS];
    int fp_count;
    int range_count;
    int32_t range_off;
    int range_pos;
} IRCallMeta;

void ir_call_meta_collect(const ZeroCCCompiler *c, size_t call_idx, IRCallMeta *out);

/* Opcode definitions; OP__COUNT is the sentinel, not an opcode. */
typedef enum {
    /* Data Movement (10) */
    OP_NOP = 0,
    OP_MOV_IMM,        /* move immediate value to register */
    OP_MOV_MEM,        /* store register to stack slot */
    OP_MOV,            /* load from stack slot to register */
    OP_MOV_REG,        /* move register to register */
    OP_LEA,            /* load effective address from stack slot */
    OP_PUSH,           /* push register to stack */
    OP_POP,            /* pop register from stack */

    /* Arithmetic (10) */
    OP_ADD_IMM,        /* add immediate to register */
    OP_SUB_IMM,        /* subtract immediate from register */
    OP_ADD,            /* add two registers */
    OP_SUB,            /* subtract two registers */
    OP_MUL,            /* signed multiply two registers */
    OP_OVF_TRAP,       /* zero_san v1: signed-integer-overflow trap after signed add/sub/mul */
    OP_DIV,            /* signed divide by register */
    OP_MOD,            /* signed modulo (remainder of division) */
    OP_NEG,            /* negate register */
    OP_INC,            /* increment register */
    OP_DEC,            /* decrement register */

    /* Logical (8) */
    OP_AND,            /* bitwise AND two registers */
    OP_OR,             /* bitwise OR two registers */
    OP_XOR,            /* bitwise XOR two registers */
    OP_NOT,            /* bitwise NOT register */
    OP_LNOT,           /* logical NOT (test + sete + movzx) */
    OP_SHL,            /* shift left register by register */
    OP_SHR,            /* shift right register by register (unsigned) */
    OP_SAR,            /* shift right register by register (signed) */

    /* Comparison (2) */
    OP_CMP,            /* compare src1, src2; sets flags */
    OP_COND_SET,       /* set dst based on flags and condition code */

    /* Control Flow (7) */
    OP_JMP,            /* jmp label */
    OP_JE,             /* je label */
    OP_JNE,            /* jne label */
    OP_JL,             /* jl label */
    OP_JLE,            /* jle label */
    OP_JG,             /* jg label */
    OP_JCOND,          /* conditional jump with explicit flags */
    /* Jump with label index (for break/continue/goto) */
    OP_JMP_LABEL,      /* jmp [label_idx] - break/continue/goto */

    /* Function (4) */
    OP_CALL,           /* call function. temp_dest = total argument count,
                        * temp_src1/temp_src2 = argument temps 0/1, remaining
                        * arguments in OP_CALL_ARG pseudo-instructions that
                        * follow in the stream. imm64 = function name (NULL
                        * for indirect calls). label_idx = FP register arg
                        * count (variadic FP register count). */
    OP_CALL_INDIRECT,  /* call through register */
    OP_RET,            /* return from function */
    /* Frame Management (5) */
    OP_PROLOGUE,       /* function prologue (frame setup) */
    OP_EPILOGUE,       /* callee-save loads; return sequence */
    OP_DEAD,           /* dead instruction (removed by DCE) */
    OP_PARAM_SAVE_INT, /* save integer argument register to stack slot */
    OP_PARAM_SAVE_FP,  /* save floating-point argument register to stack slot */
    OP_PARAM_LOAD,     /* load argument register directly into virtual register (frameless leaf) */
    OP_VARIADIC_SPILL, /* spill variadic argument registers to stack */

    /* Special (8) */
    OP_LABEL,          /* label marker */
    OP_DEREF,          /* load value from pointer address */
    OP_LOAD_BYTE,      /* load byte with zero-extension */
    OP_CMP_ZERO,       /* compare register with zero */
    OP_STACK_ALIGN,    /* align stack pointer */
    OP_CVTTSD2SI,      /* convert float to integer (truncate) */
    OP_CVTSI2SD,       /* convert integer to float */
    OP_LOAD_16,        /* load 16-bit value with zero-extension */
    OP_LOAD_32,        /* load 32-bit value */
    OP_STORE_BYTE,     /* store byte to address */
    OP_STORE_16,       /* store 16-bit value to address */
    OP_STORE_32,       /* store 32-bit value to address */
    OP_STORE_64,       /* store 64-bit value to address */
    OP_VLA_ALLOC,      /* allocate variable-length array on stack */
    OP_CALLEE_SAVE_STORES, /* emit callee-saved register stores */
    OP_CALLEE_SAVE_LOADS,  /* emit callee-saved register loads */
    OP_ATOMIC_XADD,         /* atomic exchange and add */
    OP_ATOMIC_CMPXCHG,      /* atomic compare and exchange (returns old value) */
    OP_ATOMIC_CMPXCHG_BOOL, /* atomic compare and exchange (returns success) */
    OP_ATOMIC_XCHG,         /* atomic exchange */
    OP_MFENCE,              /* memory fence (serialization) */
    OP_TRAP,                /* __builtin_trap / __builtin_unreachable: emit a
                             * target-specific illegal/trap instruction */
    OP_SEMIHOSTING,         /* ARM/RISC-V semihosting call: dest = call(src1=op, src2=arg) */
    OP_SYSCALL,             /* OS syscall intrinsic (zero_rt OS boundary).
                             * Arguments (number + up to 6 operands) are packed
                             * like OP_CALL: temp_dest = arg_count, first two
                             * in temp_src1/src2, the rest in OP_CALL_ARG
                             * pseudo-instructions. The result is in VREG_0
                             * (rax). Clobbers like a call. */
    OP_CLONE,               /* OS clone intrinsic (zero_rt thread boundary).
                             * Arguments are packed like OP_CALL: temp_dest =
                             * arg_count, first two in temp_src1/src2, the rest
                             * in OP_CALL_ARG pseudo-instructions that follow
                             * in the stream. Emits clone syscall and child
                             * startup trampoline. */
    OP_CALL_ARG,            /* Call argument pseudo-instruction (Sprint 151c).
                             * Emitted immediately after OP_CALL/OP_SYSCALL/
                             * OP_CLONE, one per argument beyond the first two.
                             * temp_src1 = argument temp, cond = is_fp class,
                             * width = stack position (255 = register arg).
                             * Travels with its call in the instruction
                             * stream; not a standalone instruction. */
    /* SIMD/Vector operations (32) */
    OP_VADDSS,     /* scalar single-precision add */
    OP_VSUBSS,     /* scalar single-precision sub */
    OP_VMULSS,     /* scalar single-precision mul */
    OP_VDIVSS,     /* scalar single-precision div */
    OP_VADDSD,     /* scalar double-precision add */
    OP_VSUBSD,     /* scalar double-precision sub */
    OP_VMULSD,     /* scalar double-precision mul */
    OP_VDIVSD,     /* scalar double-precision div */
    OP_VMOV,       /* vector move (128-bit) */
    OP_VMOVSS,     /* scalar single-precision move */
    OP_VMOVSD,     /* scalar double-precision move */
    OP_VLOAD,      /* vector load from memory */
    OP_VSTORE,     /* vector store to memory */
    OP_VLOADSS,    /* load scalar single */
    OP_VLOADSD,    /* load scalar double */
    OP_VSTORESS,   /* store scalar single */
    OP_VSTORESD,   /* store scalar double */
    OP_VCVT_SI2SS, /* scalar int to single */
    OP_VCVT_SS2SI, /* scalar single to int */
    OP_VCVT_SI2SD, /* scalar int to double */
    OP_VCVT_SD2SI, /* scalar double to int */
    OP_VCMPSS,     /* scalar single comparison */
    OP_VCMPSD,     /* scalar double comparison */
    OP_VAND,       /* vector bitwise AND */
    OP_VOR,        /* vector bitwise OR */
    OP_VXOR,       /* vector bitwise XOR */
    OP_VSHUF,      /* vector shuffle */
    OP_VANDN,      /* vector bitwise AND NOT */
    OP_VORPS,      /* orps (merge) */
    OP_VSUBPS,     /* subps (packed) */
    OP_VMULPS,     /* mulps (packed) */
    OP_VADDPS,     /* addps (packed single) */
    OP_VDIVPS,     /* divps (packed single) */
    OP_VSUBPD,     /* subpd (packed double) */
    OP_VMULPD,     /* mulpd (packed double) */
    OP_VADDPD,     /* addpd (packed double) */
    OP_VDIVPD,     /* divpd (packed double) */
    OP_VMOVAPS,    /* movaps (aligned packed single) */
    OP_VMOVAPD,    /* movapd (aligned packed double) */
    OP_VANDPS,     /* andps (packed single) */
    OP_VXORPS,     /* xorps (packed single) */
    OP_VSHUFPS,    /* shufps (shuffle packed single) */
    OP_VPADDB,     /* paddb (packed 8-bit integer add) */
    OP_VPSUBB,     /* psubb (packed 8-bit integer subtract) */
    OP_VPADDW,     /* paddw (packed 16-bit integer add) */
    OP_VPSUBW,     /* psubw (packed 16-bit integer subtract) */
    OP_VPMULLW,    /* pmullw (packed 16-bit integer multiply) */
    OP_VPADDD,     /* paddd (packed 32-bit integer add) */
    OP_VPSUBD,     /* psubd (packed 32-bit integer subtract) */
    OP_VPMULLD,    /* pmulld (packed 32-bit integer multiply) */
    OP_V256_LOAD,      /* 256-bit vector load */
    OP_V256_STORE,     /* 256-bit vector store */
    OP_V256_ADDPS,     /* 256-bit packed single add */
    OP_V256_SUBPS,     /* 256-bit packed single sub */
    OP_V256_MULPS,     /* 256-bit packed single mul */
    OP_V256_DIVPS,     /* 256-bit packed single div */
    OP_V256_ADDPD,     /* 256-bit packed double add */
    OP_V256_SUBPD,     /* 256-bit packed double sub */
    OP_V256_MULPD,     /* 256-bit packed double mul */
    OP_V256_DIVPD,     /* 256-bit packed double div */
    OP_V256_ANDPS,     /* 256-bit packed bitwise AND */
    OP_V256_VORPS,     /* 256-bit packed bitwise OR */
    OP_V256_VXORPS,    /* 256-bit packed bitwise XOR */
    OP_V256_ZEROUPPER, /* vzeroupper (clear upper 128 bits) */
    /* 256-bit AVX2 integer SIMD operations */
    OP_V256_PADDB,     /* 256-bit packed 8-bit int add */
    OP_V256_PSUBB,     /* 256-bit packed 8-bit int sub */
    OP_V256_PADDW,     /* 256-bit packed 16-bit int add */
    OP_V256_PSUBW,     /* 256-bit packed 16-bit int sub */
    OP_V256_PMULLW,    /* 256-bit packed 16-bit int mul */
    OP_V256_PADDD,     /* 256-bit packed 32-bit int add */
    OP_V256_PSUBD,     /* 256-bit packed 32-bit int sub */
    OP_V256_PMULLD,    /* 256-bit packed 32-bit int mul */
    OP_V256_PADDQ,     /* 256-bit packed 64-bit int add */
    OP_V256_PSUBQ,     /* 256-bit packed 64-bit int sub */
    OP_V256_PAND,      /* 256-bit packed bitwise AND */
    OP_V256_POR,       /* 256-bit packed bitwise OR */
    OP_V256_PXOR,      /* 256-bit packed bitwise XOR */
    /* 512-bit AVX-512 vector operations */
    OP_V512_LOAD,      /* 512-bit vector load */
    OP_V512_STORE,     /* 512-bit vector store */
    OP_V512_ADDPS,     /* 512-bit packed single add */
    OP_V512_SUBPS,     /* 512-bit packed single sub */
    OP_V512_MULPS,     /* 512-bit packed single mul */
    OP_V512_DIVPS,     /* 512-bit packed single div */
    OP_V512_ADDPD,     /* 512-bit packed double add */
    OP_V512_SUBPD,     /* 512-bit packed double sub */
    OP_V512_MULPD,     /* 512-bit packed double mul */
    OP_V512_DIVPD,     /* 512-bit packed double div */
    OP_V512_ANDPS,     /* 512-bit packed bitwise AND */
    OP_V512_VORPS,     /* 512-bit packed bitwise OR */
    OP_V512_VXORPS,    /* 512-bit packed bitwise XOR */
    /* AVX-512 Opmask / Predication operations */
    OP_KMOVW_TO_K1,    /* move scalar mask to %k1 */
    OP_KMOVW_FROM_K1,  /* move %k1 to scalar mask */
    OP_KMOVW_TO_K,     /* move scalar mask to %k<imm> */
    OP_KMOVW_FROM_K,   /* move %k<src1> to scalar mask */
    OP_KMOVW_KK,       /* move %k<src1> to %k<dest> */
    OP_KANDW,          /* bitwise AND of k registers */
    OP_KORW,           /* bitwise OR of k registers */
    OP_KXORW,          /* bitwise XOR of k registers */
    OP_KNOTW,          /* bitwise NOT of k register */
    OP_KORTESTW,       /* kortestw test of k registers */
    OP_V512_BLENDPS,   /* 512-bit masked blend float */
    OP_V512_BLENDPD,   /* 512-bit masked blend double */
    OP_V512_MASK_LOAD, /* 512-bit masked vector load */
    OP_V512_MASK_STORE,/* 512-bit masked vector store */
    OP_V512_MASK_ADDPS,/* 512-bit masked single add */
    OP_V512_MASK_SUBPS,/* 512-bit masked single sub */
    OP_V512_MASK_MULPS,/* 512-bit masked single mul */
    OP_V512_MASK_DIVPS,/* 512-bit masked single div */
    OP_V512_MASK_ADDPD,/* 512-bit masked double add */
    OP_V512_MASK_SUBPD,/* 512-bit masked double sub */
    OP_V512_MASK_MULPD,/* 512-bit masked double mul */
    OP_V512_MASK_DIVPD,/* 512-bit masked double div */
    OP_V512_CMP_MASK,  /* 512-bit compare producing mask */
    /* AVX-512 Integer SIMD operations (Sprint 202) */
    OP_V512_PADDD,     /* 512-bit packed 32-bit int add */
    OP_V512_PSUBD,     /* 512-bit packed 32-bit int sub */
    OP_V512_PMULLD,    /* 512-bit packed 32-bit int mul */
    OP_V512_PADDQ,     /* 512-bit packed 64-bit int add */
    OP_V512_PSUBQ,     /* 512-bit packed 64-bit int sub */
    OP_V512_PMULLQ,    /* 512-bit packed 64-bit int mul */
    OP_V512_PANDD,     /* 512-bit packed bitwise AND */
    OP_V512_PORD,      /* 512-bit packed bitwise OR */
    OP_V512_PXORD,     /* 512-bit packed bitwise XOR */
    OP_V512_PANDND,    /* 512-bit packed bitwise AND NOT */
    OP_V512_PADDB,     /* 512-bit packed 8-bit int add */
    OP_V512_PSUBB,     /* 512-bit packed 8-bit int sub */
    OP_V512_PADDW,     /* 512-bit packed 16-bit int add */
    OP_V512_PSUBW,     /* 512-bit packed 16-bit int sub */
    OP_V512_PMULLW,    /* 512-bit packed 16-bit int mul */
    OP_V512_PMINSD,    /* Sprint 277 */
    OP_V512_PMAXSD,    /* Sprint 277 */
    OP_V512_PMINUD,    /* Sprint 277 */
    OP_V512_PMAXUD,    /* Sprint 277 */
    OP_V512_PMAXUB,    /* Sprint 708 */
    OP_V512_PERMD,    /* Sprint 277 */
    OP_V512_PERMPS,    /* Sprint 277 */
    /* AVX-512 extensions: float/double min/max, 64-bit int min/max, CD, expand/compress (Sprint 278) */
    OP_V512_MINPS,     /* 512-bit packed single min */
    OP_V512_MAXPS,     /* 512-bit packed single max */
    OP_V512_MINPD,     /* 512-bit packed double min */
    OP_V512_MAXPD,     /* 512-bit packed double max */
    OP_V512_PMINSQ,    /* 512-bit packed int64 signed min */
    OP_V512_PMAXSQ,    /* 512-bit packed int64 signed max */
    OP_V512_PMINUQ,    /* 512-bit packed int64 unsigned min */
    OP_V512_PMAXUQ,    /* 512-bit packed int64 unsigned max */
    OP_V512_PSLLVD,  /* AVX-512 vpsllvd */
    OP_V512_PSRLVD,  /* AVX-512 vpsrlvd */
    OP_V512_PSRAVD,  /* AVX-512 vpsravd */
    OP_V512_PSLLVQ,  /* AVX-512 vpsllvq */
    OP_V512_PSRLVQ,  /* AVX-512 vpsrlvq */
    OP_V512_PSRAVQ,  /* AVX-512 vpsravq */
    OP_V512_CVTDQ2PS,  /* AVX-512 vcvtdq2ps */
    OP_V512_CVTPS2DQ,  /* AVX-512 vcvtps2dq */
    OP_V512_CVTTPS2DQ,  /* AVX-512 vcvttps2dq */
    OP_V512_SQRTPS,  /* AVX-512 vsqrtps */
    OP_V512_SQRTPD,  /* AVX-512 vsqrtpd */
    OP_V512_PABSD,  /* AVX-512 vpabsd */
    OP_V512_PABSQ,  /* AVX-512 vpabsq */
    OP_V512_FMADD231PH,  /* AVX-512 vfmadd231ph */
    OP_V512_COMIEQSH,  /* AVX-512 FP16 scalar vcomish / GPR conversion */
    OP_V512_COMILTSH,  /* AVX-512 FP16 scalar vcomish / GPR conversion */
    OP_V512_COMILESH,  /* AVX-512 FP16 scalar vcomish / GPR conversion */
    OP_V512_COMIGTSH,  /* AVX-512 FP16 scalar vcomish / GPR conversion */
    OP_V512_COMIGESH,  /* AVX-512 FP16 scalar vcomish / GPR conversion */
    OP_V512_COMINEQSH,  /* AVX-512 FP16 scalar vcomish / GPR conversion */
    OP_V512_CVTSI2SH,  /* AVX-512 FP16 scalar vcomish / GPR conversion */
    OP_V512_CVTSI642SH,  /* AVX-512 FP16 scalar vcomish / GPR conversion */
    OP_V512_CVTSH2SI,  /* AVX-512 FP16 scalar vcomish / GPR conversion */
    OP_V512_CVTSH2SI64,  /* AVX-512 FP16 scalar vcomish / GPR conversion */
    OP_V512_CVTTSH2SI,  /* AVX-512 FP16 scalar vcomish / GPR conversion */
    OP_V512_CVTTSH2SI64,  /* AVX-512 FP16 scalar vcomish / GPR conversion */
    OP_V512_ADDSH,  /* AVX-512 vaddsh (scalar, xmm width) */
    OP_V512_SUBSH,  /* AVX-512 vsubsh (scalar, xmm width) */
    OP_V512_MULSH,  /* AVX-512 vmulsh (scalar, xmm width) */
    OP_V512_DIVSH,  /* AVX-512 vdivsh (scalar, xmm width) */
    OP_V512_MINSH,  /* AVX-512 vminsh (scalar, xmm width) */
    OP_V512_MAXSH,  /* AVX-512 vmaxsh (scalar, xmm width) */
    OP_V512_SQRTSH,  /* AVX-512 vsqrtsh (scalar, xmm width) */
    OP_V512_CVTSS2SH,  /* AVX-512 vcvtss2sh (scalar, xmm width) */
    OP_V512_CVTSH2SS,  /* AVX-512 vcvtsh2ss (scalar, xmm width) */
    OP_V512_CVTSD2SH,  /* AVX-512 vcvtsd2sh (scalar, xmm width) */
    OP_V512_CVTSH2SD,  /* AVX-512 vcvtsh2sd (scalar, xmm width) */
    OP_V512_FMADD132SH,  /* AVX-512 vfmadd132sh (scalar, xmm width) */
    OP_V512_FMSUB132SH,  /* AVX-512 vfmsub132sh (scalar, xmm width) */
    OP_V512_FNMADD132SH,  /* AVX-512 vfnmadd132sh (scalar, xmm width) */
    OP_V512_FNMSUB132SH,  /* AVX-512 vfnmsub132sh (scalar, xmm width) */
    OP_V512_FMADDCPH,  /* AVX-512 vfmaddcph */
    OP_V512_FCMADDCPH,  /* AVX-512 vfcmaddcph */
    OP_V512_MULCPH,  /* AVX-512 vfmulcph */
    OP_V512_CMULCPH,  /* AVX-512 vfcmulcph */
    OP_V512_SQRTPH,  /* AVX-512 vsqrtph */
    OP_V512_CVTPS2PHX,  /* AVX-512 vcvtps2phx */
    OP_V512_CVTPH2PSX,  /* AVX-512 vcvtph2psx */
    OP_V512_CVTW2PH,  /* AVX-512 vcvtw2ph */
    OP_V512_CVTPH2W,  /* AVX-512 vcvtph2w */
    OP_V512_CVTTPH2W,  /* AVX-512 vcvttph2w */
    OP_V512_MAXPH,  /* AVX-512 vmaxph */
    OP_V512_MINPH,  /* AVX-512 vminph */
    OP_V512_DIVPH,  /* AVX-512 vdivph */
    OP_V512_MULPH,  /* AVX-512 vmulph */
    OP_V512_SUBPH,  /* AVX-512 vsubph */
    OP_V512_ADDPH,  /* AVX-512 vaddph */
    OP_V512_CVTNE2PS2BF16,  /* AVX-512 vcvtne2ps2bf16 */
    OP_V512_CVTNEPS2BF16,  /* AVX-512 vcvtneps2bf16 */
    OP_V512_DPBF16PS,  /* AVX-512 vdpbf16ps */
    OP_V512_COMPRESSW,  /* AVX-512 vpcompressw */
    OP_V512_COMPRESSB,  /* AVX-512 vpcompressb */
    OP_V512_PERMI2B,  /* AVX-512 vpermi2b */
    OP_V512_PERMT2B,  /* AVX-512 vpermt2b */
    OP_V512_EXPANDW,  /* AVX-512 vpexpandw */
    OP_V512_EXPANDB,  /* AVX-512 vpexpandb */
    OP_V512_MULTISHIFTQB,  /* AVX-512 vpmultishiftqb */
    OP_V512_PERMB,  /* AVX-512 vpermb */
    OP_V512_DPWSSDS,  /* AVX-512 vpdpwssds */
    OP_V512_DPWSSD,  /* AVX-512 vpdpwssd */
    OP_V512_DPBUSDS,  /* AVX-512 vpdpbusds */
    OP_V512_DPBUSD,  /* AVX-512 vpdpbusd */
    OP_V512_POPCNTQ,  /* AVX-512 vpopcntq */
    OP_V512_POPCNTD,  /* AVX-512 vpopcntd */
    OP_V512_CONFLICTD, /* 512-bit packed int32 conflict detection */
    OP_V512_CONFLICTQ, /* 512-bit packed int64 conflict detection */
    OP_V512_EXPANDD,   /* 512-bit packed int32 expand */
    OP_V512_EXPANDQ,   /* 512-bit packed int64 expand */
    OP_V512_COMPRESSD, /* 512-bit packed int32 compress */
    OP_V512_COMPRESSQ, /* 512-bit packed int64 compress */
    OP_V512_GATHERDPS, /* 512-bit gather float with 32-bit indices */
    OP_V512_SCATTERDPS,/* 512-bit scatter float with 32-bit indices */
    OP_V512_PGATHERDD, /* 512-bit gather int32 with 32-bit indices */
    OP_V512_PSCATTERDD,/* 512-bit scatter int32 with 32-bit indices */
    OP_V512_GATHERQPD, /* 512-bit gather double with 64-bit indices */
    OP_V512_SCATTERQPD,/* 512-bit scatter double with 64-bit indices */
    OP_V512_PGATHERQQ, /* 512-bit gather int64 with 64-bit indices */
    OP_V512_PSCATTERQQ,/* 512-bit scatter int64 with 64-bit indices */
    OP_V512_BROADCASTSS, /* 512-bit broadcast single float */
    OP_V512_BROADCASTSD, /* 512-bit broadcast double */
    OP_V512_ADDPS_ROUND, /* 512-bit packed single add with rounding/SAE */
    OP_V512_SUBPS_ROUND, /* 512-bit packed single sub with rounding/SAE */
    OP_V512_MULPS_ROUND, /* 512-bit packed single mul with rounding/SAE */
    OP_V512_DIVPS_ROUND, /* 512-bit packed single div with rounding/SAE */
    OP_V512_ADDPD_ROUND, /* 512-bit packed double add with rounding/SAE */
    OP_V512_SUBPD_ROUND, /* 512-bit packed double sub with rounding/SAE */
    OP_V512_MULPD_ROUND, /* 512-bit packed double mul with rounding/SAE */
    OP_V512_DIVPD_ROUND, /* 512-bit packed double div with rounding/SAE */
    OP_V512_ADDPS_BCAST, /* 512-bit packed single add with embedded broadcast */
    OP_V512_SUBPS_BCAST, /* 512-bit packed single sub with embedded broadcast */
    OP_V512_MULPS_BCAST, /* 512-bit packed single mul with embedded broadcast */
    OP_V512_DIVPS_BCAST, /* 512-bit packed single div with embedded broadcast */
    OP_V512_ADDPD_BCAST, /* 512-bit packed double add with embedded broadcast */
    OP_V512_SUBPD_BCAST, /* 512-bit packed double sub with embedded broadcast */
    OP_V512_MULPD_BCAST, /* 512-bit packed double mul with embedded broadcast */
    OP_V512_DIVPD_BCAST, /* 512-bit packed double div with embedded broadcast */
    /* ARM SVE Scalable Vector Extension Opcodes (Sprint 203) */
    OP_SVE_PTRUE,      /* sve ptrue predicate */
    OP_SVE_PFALSE,     /* sve pfalse predicate */
    OP_SVE_WHILELT,    /* sve whilelt predicate */
    OP_SVE_CNT,        /* sve cnt element count */
    OP_SVE_LD1,        /* sve predicated load */
    OP_SVE_ST1,        /* sve predicated store */
    OP_SVE_ADD,        /* sve vector add (int or fp) */
    OP_SVE_SUB,        /* sve vector sub (int or fp) */
    OP_SVE_MUL,        /* sve vector mul (int or fp) */
    OP_SVE_DIV,        /* sve vector div (fp) */
    OP_SVE_AND,        /* sve vector bitwise and */
    OP_SVE_ORR,        /* sve vector bitwise orr */
    OP_SVE_EOR,        /* sve vector bitwise eor */
    OP_SVE_CMP,        /* sve vector compare to predicate */
    OP_SVE_ADDV,       /* sve reduction across vector */
    OP_SVE_QADD,       /* sve2 saturating add */
    OP_SVE_QSUB,       /* sve2 saturating sub */
    /* RISC-V Vector Extension Opcodes (RVV 1.0 - Sprint 204) */
    OP_RVV_VSETVLI,    /* rvv vector length setup */
    OP_RVV_VLE,        /* rvv unit-stride load */
    OP_RVV_VSE,        /* rvv unit-stride store */
    OP_RVV_VADD,       /* rvv vector add (int or fp) */
    OP_RVV_VSUB,       /* rvv vector sub (int or fp) */
    OP_RVV_VMUL,       /* rvv vector mul (int or fp) */
    OP_RVV_VDIV,       /* rvv vector div (int or fp) */
    OP_RVV_VAND,       /* rvv vector bitwise and */
    OP_RVV_VOR,        /* rvv vector bitwise or */
    OP_RVV_VXOR,       /* rvv vector bitwise xor */
    OP_RVV_VCMP,       /* rvv vector compare (int or fp) */
    OP_RVV_VREDSUM,    /* rvv reduction across vector (int or fp) */
    OP_RVV_VMV_V_X,    /* rvv broadcast integer scalar to vector */
    OP_RVV_VFMV_V_F,   /* rvv broadcast float scalar to vector */
    OP_RVV_VMV_X_S,    /* rvv extract scalar integer from vector element 0 */
    OP_RVV_VFMV_F_S,   /* rvv extract scalar float from vector element 0 */
    OP_RVV_VLSE,       /* rvv strided load */
    OP_RVV_VSSE,       /* rvv strided store */
    OP_RVV_VLUXEI,     /* rvv unordered indexed load */
    OP_RVV_VSUXEI,     /* rvv unordered indexed store */
    /* Floating-point operations (8) */
    OP_FMOV_IMM,       /* load floating-point literal */
    OP_FLOAD,          /* load float from stack slot */
    OP_FSTORE,         /* store float to stack slot */
    OP_FADD,           /* floating-point add */
    OP_FSUB,           /* floating-point subtract */
    OP_FMUL,           /* floating-point multiply */
    OP_FDIV,           /* floating-point divide */
    OP_FMOV,           /* move floating-point value */
    /* RIP-relative addressing (2) */
    OP_LEA_RIP,        /* load effective address (position-independent) */
    OP_MOV_GLOBAL,     /* load global variable (position-independent) */

    /* C99 width extension (6) - appended so existing enum values are stable */
    OP_SEXT8,          /* in-place sign-extend lower 8 bits of temp_src1 */
    OP_SEXT16,         /* in-place sign-extend lower 16 bits of temp_src1 */
    OP_SEXT32,         /* in-place sign-extend lower 32 bits of temp_src1 */
    OP_ZEXT8,          /* in-place zero-extend lower 8 bits of temp_src1 */
    OP_ZEXT16,         /* in-place zero-extend lower 16 bits of temp_src1 */
    OP_ZEXT32,         /* in-place zero-extend lower 32 bits of temp_src1 */

    /* C11 atomic bitwise RMW (3) - appended so existing enum values are stable.
     * dest = pre-update memory snapshot, temp_src1 = address, temp_src2 = value,
     * imm = access width (1/2/4/8). The backend snapshots [addr] into dest,
     * then atomically updates memory in place (x86-64: lock or/and/xor),
     * matching the GCC __atomic_fetch_or/and/xor pattern. */
    OP_ATOMIC_OR,      /* atomic in-place OR; returns pre-update value */
    OP_ATOMIC_AND,     /* atomic in-place AND; returns pre-update value */
    OP_ATOMIC_XOR,     /* atomic in-place XOR; returns pre-update value */

    /* Static TLS (appended so existing enum values are stable) */
    OP_TLS_LEA,        /* dest = address of a _Thread_local static variable.
                        * imm64 holds the variable name (const char*). AOT
                        * x86-64 (initial-exec): movq %fs:0 + leaq $var@tpoff
                        * (dst) with an R_X86_64_TPOFF32 relocation. -S
                        * emits the same idiom. JIT mode never emits this
                        * op - TLS variables are plain globals (OP_MOV_GLOBAL)
                        * in the data section. */

    /* Scalar single<->double conversion (appended so existing enum values
     * are stable). Needed by the per-lane GNU vector lowering: a 4-byte
     * float lane is promoted to the compiler's double-width FP model for
     * the lane op, then demoted before the width-correct store.
     * x86-64: cvtss2sd / cvtsd2ss; AArch64: fcvt d,s / fcvt s,d;
     * RISC-V: fcvt.d.s / fcvt.s.d. */
    OP_CVTSS2SD,       /* dest (sd) = (double) src (ss) */
    OP_CVTSD2SS,       /* dest (ss) = (float) src (sd) */

    /* Computed goto & label address (GNU extensions) */
    OP_JMP_INDIRECT,   /* jmp through register temp_src1 */
    OP_LEA_LABEL,      /* temp_dest = address of label_idx */

    /* Non-local jumps (__builtin_setjmp / __builtin_longjmp) */
    OP_SETJMP,         /* save FP/PC/SP to [temp_src1], VREG_0 = 0 (or val on resume) */
    OP_LONGJMP,        /* restore FP/SP from [temp_src1], VREG_0 = temp_src2, jmp PC */

    /* Sprint 99: nonlocal goto (goto to a label in an ancestor function). */
    OP_NONLOCAL_GOTO,  /* restore (FP, SP) = (temp_src1, temp_src2), jump to the
                        * label (imm64 = target function index, label_idx = the
                        * label's IR index in that function's namespace) */

    /* GNU __int128 (Sprint 109): 128-bit integer ops. A 128-bit value lives in
     * a REG_CLASS_GPR128 temp (low half = regalloc_get_reg_for_temp, high half
     * = regalloc_get_reg_hi_for_temp). For each op the (lo,hi) pair is read
     * from the named temps; 64-bit address/result temps use the single-reg
     * accessors. Division/modulo are lowered to a __udivti3/__divti3 libgcc
     * call (no dedicated op). */
    OP_ADD128,         /* dest = src1 + src2 (128-bit, unsigned carry) */
    OP_SUB128,         /* dest = src1 - src2 (128-bit, unsigned borrow) */
    OP_MUL128,         /* dest = src1 * src2 (128x128 -> low 128 bits) */
    OP_AND128,         /* dest = src1 & src2 */
    OP_OR128,          /* dest = src1 | src2 */
    OP_XOR128,         /* dest = src1 ^ src2 */
    OP_NOT128,         /* dest = ~src1 */
    OP_NEG128,         /* dest = -src1 (two's complement) */
    OP_SHL128,         /* dest = src1 << src2 (src2 = shift count, 0..127) */
    OP_SHR128,         /* dest = src1 >> src2 (logical, unsigned) */
    OP_SAR128,         /* dest = src1 >> src2 (arithmetic, signed) */
    OP_CMP128,         /* compare src1, src2 (128-bit); sets flags for OP_COND_SET */
    OP_MOV128,         /* dest (128) = src1 (128) */
    OP_LOAD128,        /* dest (128) = *(128-bit *)src1 (address) */
    OP_STORE128,       /* *(128-bit *)src2 (address) = src1 (128) */
    OP_ZEXT64_128,     /* dest (128) = (u128)src1 (64-bit, zero-extended; hi=0) */
    OP_SEXT64_128,     /* dest (128) = (s128)src1 (64-bit, sign-extended) */
    OP_TRUNC128_64,    /* dest (64) = low 64 bits of src1 (128) */
    OP_MOV128_IMM,     /* dest (128) = {0, imm64} (hi=0, lo=imm64) */
    OP_LO128,          /* dest (64) = low 64 bits of src1 (128) */
    OP_HI128,          /* dest (64) = high 64 bits of src1 (128) */
    OP_MK128,          /* dest (128) = {hi64 = src2, lo64 = src1} */

    /* Sprint 170 (rv32 i64): 64-bit integer ops on a 32-bit target. A 64-bit
     * value lives in ONE REG_CLASS_GPR64 temp = a (lo,hi) pair of 32-bit GPRs
     * (lo = regalloc_get_reg_for_temp, hi = regalloc_get_reg_hi_for_temp).
     * Emitted ONLY when --target riscv32; on the 64-bit ISAs width-8 values
     * stay single-register and use the plain ops. Each lowers to a (lo,hi)
     * decomposition built from 32-bit RV32I/M primitives. */
    OP_ADD64,          /* dest = src1 + src2 (64-bit, unsigned carry into hi) */
    OP_SUB64,          /* dest = src1 - src2 (64-bit, unsigned borrow into hi) */
    OP_MUL64,          /* dest = src1 * src2 (64x64 -> low 64 bits) */
    OP_AND64,          /* dest = src1 & src2 (per-half) */
    OP_OR64,           /* dest = src1 | src2 (per-half) */
    OP_XOR64,          /* dest = src1 ^ src2 (per-half) */
    OP_NOT64,          /* dest = ~src1 (per-half) */
    OP_NEG64,          /* dest = -src1 (two's complement, 64-bit) */
    OP_SHL64,          /* dest = src1 << src2 (src2 = count, 0..63) */
    OP_SHR64,          /* dest = src1 >> src2 (logical) */
    OP_SAR64,          /* dest = src1 >> src2 (arithmetic) */
    OP_CMP64,          /* compare src1, src2 (64-bit); cond = signedness<<1|cc */
    OP_MOV64,          /* dest (64) = src1 (64) */
    OP_LOAD64,         /* dest (64) = *(64-bit *)src1 (address) */
    OP_STORE64,        /* *(64-bit *)src2 (address) = src1 (64) */
    OP_ZEXT32_64,      /* dest (64) = (u64)src1 (32-bit, zero-extended; hi=0) */
    OP_SEXT32_64,      /* dest (64) = (s64)src1 (32-bit, sign-extended) */
    OP_TRUNC64_32,     /* dest (32) = low 32 bits of src1 (64) */
    OP_HI64,           /* dest (32) = high 32 bits of src1 (64) */
    OP_MK64,           /* dest (64) = {hi32 = src2, lo32 = src1} */
    OP_MOV64_IMM,      /* dest (64) = imm64 */
    OP_DIV64,          /* dest = src1 / src2 (signed 64-bit, trunc toward 0) */
    OP_MOD64,          /* dest = src1 % src2 (signed 64-bit remainder) */
    OP_UDIV64,         /* dest = src1 / src2 (unsigned 64-bit) */
    OP_UMOD64,         /* dest = src1 % src2 (unsigned 64-bit) */

    /* Sprint 115m: raw 4-byte (single-precision) FP access for the real
     * SysV/AArch64/RISC-V ABI float boundary: the LOW 32 bits of the FP
     * register hold the float pattern (upper bits undefined), with NO
     * double-width scalar-model conversion - unlike OP_VLOADSS/OP_VSTORESS,
     * which widen/narrow to/from the model double (x86/RV64 hold every
     * scalar float as a 64-bit double in the register). Used at external
     * call boundaries for plain `float` params/returns and `float _Complex`
     * halves (csinf(1.0F+2.0iF) was mis-marshaled as doubles). */
    OP_VLOADSS_RAW,    /* dest (low32) = *(32-bit *)src1, zero-extended (no widen) */
    OP_VSTORESS_RAW,   /* *(32-bit *)src2 (address) = low 32 bits of src1 (no narrow) */
    OP_CVTTSD2SS,      /* dest (ss, low32) = (float) src1 (sd): model double -> ABI float */

    /* GNU inline asm (Sprint 135, Phase 1): a non-empty __asm__ template.
     * Sprint 154: the operand/clobber payload travels with the anchor in
     * the instruction stream: temp_dest = operand count, cond =
     * has_memory | is_goto<<1, width = goto label count, imm = clobber
     * mask (14-bit GPR pool mask), imm64 = template string pointer.
     * Followed by one OP_ASM_ARG per operand and one OP_ASM_LABEL per
     * goto label (see below). Always a side effect (never DCE-able); a
     * full memory barrier when has_memory. */
    OP_ASM,
    /* Sprint 154: inline-asm operand pseudo-instruction (folded in the
     * same way Sprint 151c folded IRCallArgs into OP_CALL_ARG).  Emitted
     * immediately after its OP_ASM anchor, one per operand, in template
     * order.  temp_src1 = operand temp (value for r ops, address for m
     * ops), cond = ZeroCCAsmOpKind, width = C width in bits (0 for m),
     * imm = matching digit (-1 for a plain operand), label_idx =
     * fixed_reg+1 (0 = none, 1..14 = x86 GPR pool index).  Travels with
     * its OP_ASM in the instruction stream; not a standalone instruction. */
    OP_ASM_ARG,
    /* Sprint 154: inline-asm goto-label pseudo-instruction.  Emitted
     * immediately after the OP_ASM_ARG run, one per %l[label] name.  imm64
     * = pointer to the label name (parser asm-stmt storage), label_idx =
     * the resolved IR label index. */
    OP_ASM_LABEL,

    /* Advanced SIMD Vector Reductions (Sprint 210) */
    OP_V128_HADD,      /* 128-bit horizontal vector add reduction */
    OP_V128_HMIN,      /* 128-bit horizontal vector min reduction */
    OP_V128_HMAX,      /* 128-bit horizontal vector max reduction */
    OP_V128_LOAD_STRIDED,  /* 128-bit strided vector load from memory */
    OP_V128_STORE_STRIDED, /* 128-bit strided vector store to memory */
    OP_V128_GATHER,        /* 128-bit indexed vector gather load (dest=vec_data, src1=base_gpr, src2=vec_idx, imm=esz) */
    OP_V128_SCATTER,       /* 128-bit indexed vector scatter store (dest=vec_data, src1=base_gpr, src2=vec_idx, imm=esz) */
    OP_V128_CMP,           /* 128-bit vector comparison (dest=vec_mask, src1=vec1, src2=vec2, cond=cc, imm=esz, imm64=is_fp) */
    OP_V128_SELECT,        /* 128-bit vector blend/select (dest=vec_res, src1=vec_true, src2=vec_false, imm64=vec_mask, imm=esz) */
    OP_VMINPS,         /* 128-bit packed single min */
    OP_VMAXPS,         /* 128-bit packed single max */
    OP_VMINPD,         /* 128-bit packed double min */
    OP_VMAXPD,         /* 128-bit packed double max */
    OP_VPMINSD,        /* 128-bit packed int32 min */
    OP_VPMAXSD,        /* 128-bit packed int32 max */
    OP_RVV_VREDMIN,    /* rvv min reduction across vector */
    OP_RVV_VREDMAX,    /* rvv max reduction across vector */
    OP_SVE_SMINV,      /* sve signed min reduction */
    OP_SVE_SMAXV,      /* sve signed max reduction */
    OP_SVE_FMINV,      /* sve float min reduction */
    OP_SVE_FMAXV,      /* sve float max reduction */
    OP_SVE_PSTORE, OP_SVE_PLOAD, /* sve predicate Pn (cond) spill to and fill from [src1] */
    OP_ASAN_CHECK,     /* target-side AddressSanitizer memory access check */
    /* AVX-512VL 128-bit & 256-bit Vector Length Extensions (Sprint 286) */
    OP_V128_MASK_ADDPS,
    OP_V128_MASK_SUBPS,
    OP_V128_MASK_MULPS,
    OP_V128_MASK_DIVPS,
    OP_V128_MASK_ADDPD,
    OP_V128_MASK_SUBPD,
    OP_V128_MASK_MULPD,
    OP_V128_MASK_DIVPD,
    OP_V256_MASK_ADDPS,
    OP_V256_MASK_SUBPS,
    OP_V256_MASK_MULPS,
    OP_V256_MASK_DIVPS,
    OP_V256_MASK_ADDPD,
    OP_V256_MASK_SUBPD,
    OP_V256_MASK_MULPD,
    OP_V256_MASK_DIVPD,
    /* AVX-512VL masked integer arith/logic/min/max/abs (epi32/epi64).
     * .cond = mask mode (1 = merge from dest, 2 = zeroing); .imm packs the
     * ALU op (low 4 bits: 0 add, 1 sub, 2 mul, 4 and, 5 or, 6 xor, 7 andnot,
     * 8 mins, 9 maxs, 10 minu, 11 maxu, 13 abs) and element size (bit 4 set
     * = 8-byte lanes, else 4). temp_src2 is TEMP_NONE for abs. */
    OP_V128_MASK_PINT,
    OP_V256_MASK_PINT,
    /* AVX-512VL compares producing an opmask in a scalar temp and masked
     * integer blends (k1 preloaded via OP_KMOVW_TO_K1).
     * CMP_MASK: temp_dest = scalar mask, src1/src2 = vectors,
     *   .imm = predicate (0 eq, 1 lt, 6 gt), .cond = cmp_type
     *   (2 epi32, 3 epu32, 4 epi64, 5 epu64).
     * BLEND: temp_dest = vector, src1 = a (kept lanes), src2 = b (selected),
     *   .imm = element size (4 or 8). */
    OP_V128_CMP_MASK,
    OP_V256_CMP_MASK,
    OP_V128_BLEND,
    OP_V256_BLEND,
    /* AVX-512VL masked loads/stores (k1 preloaded via OP_KMOVW_TO_K1).
     * LOAD: temp_dest = vector (preloaded with merge source unless zeroing),
     *   temp_src1 = pointer, .imm = byte offset, .cond packs
     *   bit0 = zeroing, bit1 = 64-bit lanes, bit2 = integer (vmovdqu32/64
     *   vs vmovups/upd).
     * STORE: temp_src1 = pointer, temp_src2 = vector, .cond packs
     *   bit0 = 64-bit lanes, bit1 = integer. */
    OP_V128_MASK_LOAD,
    OP_V256_MASK_LOAD,
    OP_V128_MASK_STORE,
    OP_V256_MASK_STORE,
    OP_V128_ADDPS_BCAST,
    OP_V128_SUBPS_BCAST,
    OP_V128_MULPS_BCAST,
    OP_V128_DIVPS_BCAST,
    OP_V128_ADDPD_BCAST,
    OP_V128_SUBPD_BCAST,
    OP_V128_MULPD_BCAST,
    OP_V128_DIVPD_BCAST,
    OP_V256_ADDPS_BCAST,
    OP_V256_SUBPS_BCAST,
    OP_V256_MULPS_BCAST,
    OP_V256_DIVPS_BCAST,
    OP_V256_ADDPD_BCAST,
    OP_V256_SUBPD_BCAST,
    OP_V256_MULPD_BCAST,
    OP_V256_DIVPD_BCAST,

    /* x87 80-bit extended-precision ops for long-double ABI interop (x86-64
     * System V passes long double args on the stack as 80-bit extended and
     * returns _Complex long double in ST0:ST1). Appended to preserve existing
     * opcode values. The implicit x87 stack must be balanced: FLD pushes and
     * FSTP pops. temp_dest is TEMP_NONE; the frame-relative offset is in imm64. */
    OP_FLD_M64REAL,    /* fld m64real [fp + offset]: load 64-bit double as 80-bit */
    OP_FSTP_M64REAL,   /* fstp m64real [fp + offset]: store ST0 as 64-bit double */
    OP_FSTP_M80REAL,   /* fstp m80real [fp + offset]: store ST0 as 80-bit extended */
    OP_CALL_FPSLOT,    /* Call FP/vector arg spill slot: cond = kind (0=scalar, ZC_FPSLOT_V128/V256/V512), imm64 = positive frame offset */
    OP_CALL_RANGE,     /* Call range memory arg: width = range_pos, imm = range_count, imm64 = range_off */
    OP_FLD_M80REAL,    /* Sprint 524: fld m80real [fp + offset]: load 80-bit extended as ST0 (va_arg long double) */
    OP_SVE_BIC,        /* Sprint 578: sve predicated bitwise clear */
    OP_SVE_SEL,        /* Sprint 578: sve predicate select */
    OP_SVE_UMAXV,      /* Sprint 578: sve unsigned max reduction */
    OP_SVE_UMINV,      /* Sprint 578: sve unsigned min reduction */
    OP_SVE_SHIFT,      /* Sprint 580: sve predicated shift (imm64 kind 0 lsl 1 lsr 2 asr, +4 wide) */
    OP_SVE_MINMAX,     /* Sprint 580: sve predicated min/max (imm64 kind 0..7) */
    OP_SVE_MLA,        /* Sprint 580: sve predicated multiply-accumulate, dest is accumulator */
    OP_SVE_UNARY,      /* Sprint 580: sve predicated unary (abs/neg/cls/clz/cnt, imm64 kind) */
    OP_SVE_MULH,       /* Sprint 580: sve predicated multiply-high (imm64 kind 0 signed 1 unsigned) */
    OP_SVE_REV,        /* Sprint 580: sve unpredicated lane reverse */
    OP_RVV_VREM,       /* Sprint 619: rvv vector remainder (imm64 0 signed, 2 unsigned) */
    OP_V128_LOAD_WIDEN,  /* Sprint 619: load 4 narrow ints (imm=stride, imm64=esz|sign<<8), extend to dword lanes */
    OP_V128_STORE_NARROW,/* Sprint 619: store low bytes of 4 dword lanes (imm=stride, imm64=esz) */
    OP_SVE_DUP,        /* Sprint 646: sve broadcast scalar to all lanes (imm=esz code, imm64=1 fp source) */
    OP_V512_MADD52LO,  /* Sprint 661: AVX-512IFMA vpmadd52luq, dest is accumulator */
    OP_X86_CMOV_GT,   /* Signed flags: dst = greater ? src2 : src1 (x86-64 GPRs). */
    OP_V128_MULHI,     /* Sprint 657: dword-lane multiply-high (imm=1 unsigned) */
    OP_V128_SHR_IMM,   /* Sprint 657: dword-lane shift right (imm=shift|(arith<<8)) */
    OP_X86_ROL64_IMM, /* x86 GPR dst = rotate-left src1 by imm (1..63). */
    OP_X86_STMXCSR,   /* x86 store of current MXCSR to private m32 at src1. */
    OP_X86_DUP_F64,   /* x86 broadcast low binary64 bits into two lanes. */
    OP_AARCH64_READ_FPCR, /* AArch64 read current FP control register to GPR. */
    OP_AARCH64_LD1_F64X2, /* Load two binary64 lanes, or broadcast one if imm=1. */
    OP_AARCH64_ST1_F64X2, /* Store two binary64 elements, 8-byte alignment. */
    OP_SVE_LD1_WIDEN,  /* Sprint 680: ld1b/ld1sb/ld1h/ld1sh {z.s}, p0/z: narrow load widened to dword lanes (imm64=esz|sign<<8) */
    OP_SVE_ST1_NARROW, /* Sprint 680: st1b/st1h {z.s}, p0: store low bytes of dword lanes (imm64=esz) */
    OP_RVV_VLE_WIDEN,  /* Sprint 680: fractional-LMUL vle8/vle16 + vsext/vzext.vf4/vf2 to dword lanes (imm64=esz|sign<<8) */
    OP_RVV_VSE_NARROW, /* Sprint 680: vnsrl narrowing + vse8/vse16 of dword lanes (imm64=esz) */
    OP_AARCH64_LOOP_IDIOM, /* Internal byte fill/copy: dst base, optional src base, count, fill byte. */
    OP_X86_SSE2_PAIR, /* 128-bit packed integer binary op; imm is ZcSse2PairOp. */
    OP_FSTP_M32REAL,   /* x87 single-rounding store: ST0 to binary32 [frame + imm64]. */
    OP_X87_BIN_POP,   /* ST1 = ST1 op ST0 and pop, imm64 is ZcX87BinOp. */
    OP_X87_CMP_POP2,  /* Compare ST0 with ST1, set flags, then pop both. */
    OP_VOLATILE_LOAD128, /* observable 16-byte object read into a GPR pair */
    OP_X86_CRYPTO128,  /* Sprint 1591: AES-NI/PCLMUL 128-bit op; imm = ZcCrypto128Op | imm8<<4. */
    OP__COUNT          /* sentinel: number of opcodes (not an opcode) */
} Opcode;

typedef enum {
    ZC_X87_ADD, ZC_X87_SUB, ZC_X87_MUL, ZC_X87_DIV, ZC_X87_BIN_COUNT
} ZcX87BinOp;

typedef enum {
    ZC_SSE2_CMPLT_W = 1,
    ZC_SSE2_UNPACKLO_B,
    ZC_SSE2_MIN_W,
    ZC_SSE2_PACKUS_W,
    ZC_SSE2_PAIR_COUNT
} ZcSse2PairOp;

/* Sprint 1591: OP_X86_CRYPTO128 sub-operations. The imm8 forms
 * (AESKEYGENASSIST, PCLMULQDQ) carry their immediate in imm >> 4
 * (imm is int16_t, so the kind takes the low 4 bits);
 * the unary forms (AESIMC, AESKEYGENASSIST) pass src2 == src1. */
typedef enum {
    ZC_CRYPTO_AESENC = 1,
    ZC_CRYPTO_AESENCLAST,
    ZC_CRYPTO_AESDEC,
    ZC_CRYPTO_AESDECLAST,
    ZC_CRYPTO_AESIMC,
    ZC_CRYPTO_AESKEYGENASSIST,
    ZC_CRYPTO_PCLMULQDQ,
    ZC_CRYPTO128_COUNT
} ZcCrypto128Op;

#define OP_SVE_UADDV OP_SVE_ADDV

/* Condition codes for OP_COND_SET */
#define CC_LT  0  /* signed less than */
#define CC_LE  1  /* signed less or equal */
#define CC_GT  2  /* signed greater */
#define CC_GE  3  /* signed greater or equal */
/* Float-safe (CF/ZF-only) variants, x86 remap for OP_CMP with FP operands
 * (C12): this host class (WSL2) comisd/ucomisd sets CF/ZF but not SF/OF,
 * so the signed CCs misbehave on float compares. For ordered values CF/ZF
 * encode the total order; these map to setb/setbe/seta/setae (gcc's choice
 * for double compares). Never emitted by the lowering - remap only. */
#define CC_FLT_LT 6  /* setb  (CF)             */
#define CC_FLT_LE 7  /* setbe (CF or ZF)       */
#define CC_FLT_GT 8  /* seta  (CF=0 and ZF=0)  */
#define CC_FLT_GE 9  /* setae (CF=0)           */
#define CC_EQ  4  /* equal */
#define CC_NE  5  /* not equal */

#include "zero_cc/ir/ir_opcode_names.h"

#include "zero_cc/ir/ir_opcode_class.h"

/* Packed instruction structure (Sprint 151: temp fields widened to
 * uint32_t so a function may churn beyond the 16-bit id space during
 * lowering/optimization; opt_temp_renumber compacts them back to <=65534
 * before register allocation) */
typedef struct __attribute__((packed)) {
    uint16_t op;          /* Operation code */
    uint32_t temp_dest;   /* Destination temp (TEMP_NONE if none) */
    uint32_t temp_src1;   /* Source temp 1 (TEMP_NONE if none) */
    uint32_t temp_src2;   /* Source temp 2 (TEMP_NONE if none) */
    uint8_t  cond;        /* Condition code for OP_COND_SET (0-5) */
    uint8_t  flags_out;   /* Flags output register (REG_FLAGS or FLAGS_NONE) */
    uint8_t  flags_in;    /* Flags input register (REG_FLAGS or FLAGS_NONE) */
    uint8_t  alias_group; /* Alias group for restrict pointer tracking (0 = unconstrained) */
    uint8_t  width;       /* C99 result width: 0=none, 1/2/4=sign-extend, 8+1/2/4=zero-extend */
    uint8_t  call_fp_regs;   /* OP_CALL: FP register arg count for %al (0..8) */
    uint8_t  call_ret_size;  /* OP_CALL: 9-16B struct/complex return size (0 = scalar) */
    int16_t  imm;         /* Immediate value (-32768 to 32767) */
    int64_t  imm64;       /* 64-bit immediate value */
    uint16_t label_idx;   /* Label index for jumps (0-65535) */
    uint32_t line;        /* 1-based source line */
    uint16_t col;         /* 1-based source column */
} Instr;

/* Late ILP32 JCOND consumes the adjacent CMP64's allocated operand pair
 * snapshot. Keep both temps in IR for analysis, but do not reload them as
 * scalar operands at the branch. No other JCOND uses the width field. */
static inline bool ir_is_pair_jcond(const Instr *in) {
    return in->op == OP_JCOND && in->width == 8;
}

/* IR Access Functions - Arena-based (per-compiler-instance) */


/* Get instruction buffer (for live range analysis) */
const Instr *ir_get_buffer(const ZeroCCCompiler *c);

/* Allocate the next function-local temp id, skipping the TEMP_NONE (0x7FFFFFFF)
 * sentinel so a churned 32-bit id space (Sprint 151) can never collide with
 * the "no temp" marker. Use this instead of c->ir.next_temp_id++ when the id
 * may reach/exceed the old 16-bit space. (Defined in ir.c - ir.h is also
 * included with an incomplete ZeroCCCompiler.) */
int zc_alloc_temp(ZeroCCCompiler *c);

/* Emit instruction - O(1) amortized */
void ir_emit(ZeroCCCompiler *c, Instr instr);

/* Label and jump instructions */
void ir_emit_label(ZeroCCCompiler *c, uint16_t label_idx);
void ir_emit_jmp(ZeroCCCompiler *c, uint16_t label_idx);
void ir_emit_je(ZeroCCCompiler *c, uint32_t temp_cond, uint16_t label_idx);
void ir_emit_jcond(ZeroCCCompiler *c, uint32_t temp_cond, uint16_t label_idx);

/* Reset for next function - O(1), reuses memory */
void ir_reset(ZeroCCCompiler *c);

/* Clear IR buffer after machine code emission */
void ir_clear(ZeroCCCompiler *c);

/* Debug: Dump IR to file */
void ir_dump(const ZeroCCCompiler *c, FILE *f);
void ir_dump_producer_tag_ids(const ZeroCCCompiler *c, const char *name, FILE *f);

/* Get instruction count */
size_t ir_get_count(const ZeroCCCompiler *c);

/* Sprint 523: whole-function temp use/definition counts.
 * One pass over the current function's IR counting, per temp id, reads
 * (temp_src1/temp_src2) and definitions (temp_dest). Packed pseudo-op
 * fields are NOT definitions: OP_CALL/OP_SYSCALL/OP_CLONE pack their
 * argument count and OP_ASM its operand count into temp_dest, so those
 * ops never count as defining that small integer. OP_NOP/OP_DEAD carry
 * stale fields and count as neither. OP_ASM_ARG's temp_src1 counts as a
 * read even for output operands (conservative: it can only refuse a
 * deletion, never permit a wrong one).
 * This replaces forward scans that stopped at the first apparent
 * redefinition: a use reached by jumping over that redefinition, a
 * loop-carried use, or a packed count equal to the temp id truncated
 * such scans and could delete a live definition. Callers that mutate
 * the IR while consulting the counts must decrement/increment the
 * entries their mutation affects. Returns false (counts zeroed) when
 * the temp id space is implausibly large; callers must then refuse
 * the transform rather than guess. */
typedef struct {
    uint32_t *uses; /* indexed by temp id, size entries */
    uint32_t *defs;
    uint32_t size;
} ZeroCCIRTempCounts;

bool zero_cc_ir_temp_counts(const ZeroCCCompiler *c, ZeroCCIRTempCounts *out);
void zero_cc_ir_temp_counts_free(ZeroCCIRTempCounts *counts);
static inline uint32_t zero_cc_ir_temp_uses(const ZeroCCIRTempCounts *counts, uint32_t temp) {
    return (counts && temp < counts->size) ? counts->uses[temp] : 0;
}
static inline uint32_t zero_cc_ir_temp_defs(const ZeroCCIRTempCounts *counts, uint32_t temp) {
    return (counts && temp < counts->size) ? counts->defs[temp] : 0;
}

/* Access instruction by index */
Instr* ir_get(ZeroCCCompiler *c, size_t idx);

/* Mark the most recently emitted instruction with a C99 result width so the
 * MC layer extends the 64-bit result to true N-bit wrap semantics:
 * w in {1,2,4} = sign-extend, w in {9,10,12} = zero-extend. */
static inline void ir_mark_last_width(ZeroCCCompiler *c, uint8_t w) {
    size_t n = ir_get_count(c);
    if (n > 0) ir_get(c, n - 1)->width = w;
}

static inline void ir_mark_last_unsigned(ZeroCCCompiler *c, uint8_t u) {
    size_t n = ir_get_count(c);
    if (n > 0) ir_get(c, n - 1)->cond = u;
}

/* Sprint 118 (type-system hardening #1, slice 1): per-temp value-type tags.
 *
 * The IR is untyped: type currently flows through side channels (the C99
 * width marks on defining instructions, `expr.is_float`,
 * `expr.is_128`). Each temp id carries a tag recording the semantic
 * type of the value it holds, stamped at lowering from the AST node's
 * TypeInfo (the frontend's verdict - independent of the lowering's own UAC
 * analysis) so the side-channel conventions become CHECKABLE invariants:
 *   - tools/type_tag_verifier.py (persistent gate) cross-checks width
 *     marks, OP_OVF_TRAP metadata, FP ops and 128-bit ops against the tags;
 *   - lower_expr() asserts flag/tag agreement per expression.
 * Slice 1 is emission + verification only: no codegen or optimizer reads
 * the tags (slice 2 converts the side channels to read them).
 *
 * Keyed by temp id (not instruction index) so optimizer passes that insert,
 * remove, or move instructions never need to remap the table - each temp
 * id is allocated exactly once per function and its value type is fixed at
 * allocation.
 *
 * Sprint 1527 (Joint 6 ratchet): the packed tag is the temp's TypeRef -
 * one named boundary type for the class+width verdict, instead of a bare
 * uint8_t re-derived at each reader - and the table grows with temp ids.
 * There is no 65535 cap: a churned function whose lowering allocates past
 * the old 16-bit budget keeps tags for renumber pooling and codegen
 * readers (the compacted ids renumber produces still fit the budget). */
typedef uint8_t ZcTypeRef;
enum {
    ZC_TAGCLS_NONE   = 0, /* no claim: untyped temp (address, flag, fixed vreg,
                             or the node carried no TypeInfo) */
    ZC_TAGCLS_INT    = 1, /* signed integer, width in the width bits */
    ZC_TAGCLS_UINT   = 2, /* unsigned integer, width in the width bits */
    ZC_TAGCLS_FLOAT  = 3, /* double-width FP model (float, double, __float128) */
    ZC_TAGCLS_INT128 = 4, /* GNU __int128 (lo,hi) GPR128 pair */
    ZC_TAGCLS_UINT128= 5, /* unsigned __int128 */
    ZC_TAGCLS_PTR    = 6, /* pointer / address-form value (incl. decays,
                             struct rvalues, function addrs) */
    ZC_TAGCLS_COMPLEX= 7, /* C99 _Complex: address-form (temp holds a pointer to
                             the {re,im} storage), width bits = ELEMENT size in
                             bytes (4 = float/32-bit element, 8 = double/64-bit) */
    ZC_TAGCLS_VECTOR = 8, /* GNU __vector_size__: address-form, width bits =
                             ELEMENT size in bytes (1/2/4/8/16 per lane) */
};
enum { /* width bits (tag >> 4) & 0x7 */
    ZC_TAGW_1  = 0,
    ZC_TAGW_2  = 1,
    ZC_TAGW_4  = 2,
    ZC_TAGW_8  = 3,
    ZC_TAGW_16 = 4,
};

#define ZC_TAG_NONE   ((ZcTypeRef)0u)
#define ZC_TAG_INT(w)  ((ZcTypeRef)(ZC_TAGCLS_INT  | ((w) << 4)))
#define ZC_TAG_UINT(w) ((ZcTypeRef)(ZC_TAGCLS_UINT | ((w) << 4)))
#define ZC_TAG_FLOAT(w) ((ZcTypeRef)(ZC_TAGCLS_FLOAT | ((w) << 4)))
#define ZC_TAG_INT128  ((ZcTypeRef)(ZC_TAGCLS_INT128  | (ZC_TAGW_16 << 4)))
#define ZC_TAG_UINT128 ((ZcTypeRef)(ZC_TAGCLS_UINT128| (ZC_TAGW_16 << 4)))
#define ZC_TAG_PTR     ((ZcTypeRef)(ZC_TAGCLS_PTR))
/* Address-form aggregate tags: the width bits carry the ELEMENT size so the
 * tag records the element width the frontend resolved (Sprint 120, slice 3 -
 * these were ZC_TAG_PTR, indistinguishable from a plain pointer, so the
 * verifier could not check the Sprint 115l complex-esz / 113 vector-lane
 * bug class). */
#define ZC_TAG_COMPLEX(w) ((ZcTypeRef)(ZC_TAGCLS_COMPLEX| ((w) << 4)))
#define ZC_TAG_VECTOR(w)  ((ZcTypeRef)(ZC_TAGCLS_VECTOR | ((w) << 4)))

static inline uint8_t zc_tag_class(ZcTypeRef tag) { return (uint8_t)(tag & 0xFu); }
static inline uint8_t zc_tag_width_code(ZcTypeRef tag) { return (uint8_t)((tag >> 4) & 0x7u); }
/* Bytes for the width code (0 = not a byte-width class). */
static inline int zc_tag_width_bytes(ZcTypeRef tag) {
    static const int zc_tag_wb[8] = {1, 2, 4, 8, 16, 0, 0, 0};
    return zc_tag_wb[(tag >> 4) & 0x7u];
}

/* Read the TypeRef for temp id (ZC_TAG_NONE for untagged). Any temp id
 * the allocator can produce may carry a tag; the table grows on stamp. */
ZcTypeRef zc_temp_tag(const ZeroCCCompiler *c, uint32_t id);
/* Stamp temp id with a TypeRef (grows the table as needed; keeps the
 * high-water mark for the -dump-ir table). Allocation failure leaves the
 * temp untagged - the table is advisory, never fatal. */
void zc_temp_tag_set(ZeroCCCompiler *c, uint32_t id, ZcTypeRef tag);
/* Reset the table for the next function (called from ir_reset). Capacity
 * is retained for reuse. */
void zc_temp_tags_reset(ZeroCCCompiler *c);
/* Release the table (compiler teardown). */
void zc_temp_tags_free(ZeroCCCompiler *c);

/* ------------------------------------------------------------------
 * Sprint 119 (type-system hardening #1, slice 2): codegen-side tag
 * readers. The temp tag is the frontend's verdict on the value's TYPE
 * and is the single source of truth for type-derived codegen
 * decisions; the legacy instruction side channels (C99 width mark,
 * [u] div mark, OVF check-width field) are consulted only where the
 * tag cannot answer:
 *
 *  - The C99 width mark is an op PARAMETER ("canonicalize this op's
 *    result to N bits"), not a type claim: it also carries bitfield
 *    bit widths (3..7) the byte-width tag format cannot express, and
 *    it is fresher than a lifetime tag on a temp id reused past the
 *    32768 threshold (lower_stmt_if). A PRESENT mark therefore always
 *    wins for the extend decision. The tag drives the extend in exactly
 *    one gap the mark leaves: the zero_san slot-steal, where the ALU
 *    op's mark lands on the following OP_OVF_TRAP and the (unmarked)
 *    ALU result is canonicalized from the tag, deferred PAST the check
 *    (clean-value invariant: the check sees the raw 64-bit result and
 *    the ALU-set flags; on values that survive the check the deferred
 *    extend is a provable no-op). Other unmarked ops stay unextended:
 *    canonicalization there is pre-canonicalized (an in-place
 *    SEXTn/ZEXTn right after) or restored by the narrow load/store
 *    discipline.
 *  - DIV/MOD signedness is the UAC result type; the mark IS the UAC
 *    verdict emitted at the producer site, so a present mark wins
 *    (legacy behavior). The tag fills the silent-mark gap - and only
 *    at width >= 4 (C promotion: a sub-int division is a signed int
 *    division, and the LHS-type tag compound-assign stamps on its op
 *    temp is the assignment type, not the division type).
 *  - The OVF check width is the check's own metadata; the tag is
 *    consulted only when it agrees with the field (I2), which is what
 *    makes the tag a safe source there.
 *
 * Verifier invariants I1/I2/I8 (tools/type_tag_verifier.py) gate that
 * the tag and the marks agree wherever both speak; I9 (slice 2)
 * reports the unmarked narrow-op population (OVF-deferred /
 * pre-canonicalized / load-store-discipline) as a coverage stat.
 * ------------------------------------------------------------------ */

/* Ops whose result can leave the C99 N-bit range and must be
 * canonicalized (sign/zero-extended) to the dest's width. Copy,
 * address, compare, COND_SET (0/1), already-canonizing ops (LOAD_16/
 * 32/BYTE, LNOT, SEXTn/ZEXTn) and FP/128 ops are excluded. */
static inline int zc_op_can_define_narrow_int(uint16_t op) {
    switch ((Opcode)op) {
        case OP_ADD: case OP_SUB: case OP_MUL: case OP_DIV: case OP_MOD:
        case OP_AND: case OP_OR: case OP_XOR: case OP_NOT: case OP_NEG:
        case OP_SHL: case OP_SHR: case OP_SAR:
        case OP_ADD_IMM: case OP_SUB_IMM: case OP_INC: case OP_DEC:
            return 1;
        case OP_NOP: case OP_MOV_IMM: case OP_MOV_MEM: case OP_MOV: case OP_MOV_REG: case OP_LEA:
        case OP_PUSH: case OP_POP: case OP_OVF_TRAP: case OP_LNOT: case OP_CMP: case OP_COND_SET: case OP_X86_ROL64_IMM: case OP_X86_CMOV_GT: case OP_X86_STMXCSR: case OP_X86_DUP_F64: case OP_AARCH64_READ_FPCR: case OP_AARCH64_LD1_F64X2: case OP_AARCH64_ST1_F64X2: case OP_AARCH64_LOOP_IDIOM:
        case OP_JMP: case OP_JE: case OP_JNE: case OP_JL: case OP_JLE: case OP_JG:
        case OP_JCOND: case OP_JMP_LABEL: case OP_CALL: case OP_CALL_INDIRECT: case OP_RET: case OP_PROLOGUE:
        case OP_EPILOGUE: case OP_DEAD: case OP_PARAM_SAVE_INT: case OP_PARAM_SAVE_FP: case OP_PARAM_LOAD: case OP_VARIADIC_SPILL:
        case OP_LABEL: case OP_DEREF: case OP_LOAD_BYTE: case OP_CMP_ZERO: case OP_STACK_ALIGN: case OP_CVTTSD2SI:
        case OP_CVTSI2SD: case OP_LOAD_16: case OP_LOAD_32: case OP_STORE_BYTE: case OP_STORE_16: case OP_STORE_32:
        case OP_STORE_64: case OP_VLA_ALLOC: case OP_CALLEE_SAVE_STORES: case OP_CALLEE_SAVE_LOADS: case OP_ATOMIC_XADD: case OP_ATOMIC_CMPXCHG:
        case OP_ATOMIC_CMPXCHG_BOOL: case OP_ATOMIC_XCHG: case OP_MFENCE: case OP_TRAP: case OP_SEMIHOSTING: case OP_SYSCALL:
        case OP_CLONE: case OP_CALL_ARG: case OP_CALL_FPSLOT: case OP_CALL_RANGE: case OP_VADDSS: case OP_VSUBSS: case OP_VMULSS: case OP_VDIVSS:
        case OP_VADDSD: case OP_VSUBSD: case OP_VMULSD: case OP_VDIVSD: case OP_VMOV: case OP_VMOVSS:
        case OP_VMOVSD: case OP_VLOAD: case OP_VSTORE: case OP_VLOADSS: case OP_VLOADSD: case OP_VSTORESS:
        case OP_VSTORESD: case OP_VCVT_SI2SS: case OP_VCVT_SS2SI: case OP_VCVT_SI2SD: case OP_VCVT_SD2SI: case OP_VCMPSS:
        case OP_VCMPSD: case OP_VAND: case OP_VOR: case OP_VXOR: case OP_VSHUF: case OP_VANDN:
        case OP_VORPS: case OP_VSUBPS: case OP_VMULPS: case OP_VADDPS: case OP_VDIVPS: case OP_VSUBPD:
        case OP_VMULPD: case OP_VADDPD: case OP_VDIVPD: case OP_VMOVAPS: case OP_VMOVAPD: case OP_VANDPS:
        case OP_VXORPS: case OP_VSHUFPS: case OP_VPADDB: case OP_VPSUBB: case OP_X86_SSE2_PAIR: case OP_X86_CRYPTO128: case OP_VPADDW: case OP_VPSUBW:
        case OP_VPMULLW: case OP_VPADDD: case OP_VPSUBD: case OP_VPMULLD: case OP_V256_LOAD: case OP_V256_STORE:
        case OP_V256_ADDPS: case OP_V256_SUBPS: case OP_V256_MULPS: case OP_V256_DIVPS: case OP_V256_ADDPD: case OP_V256_SUBPD:
        case OP_V256_MULPD: case OP_V256_DIVPD: case OP_V256_ANDPS: case OP_V256_VORPS: case OP_V256_VXORPS: case OP_V256_ZEROUPPER:
        case OP_V256_PADDB: case OP_V256_PSUBB: case OP_V256_PADDW: case OP_V256_PSUBW: case OP_V256_PMULLW: case OP_V256_PADDD:
        case OP_V256_PSUBD: case OP_V256_PMULLD: case OP_V256_PADDQ: case OP_V256_PSUBQ: case OP_V256_PAND: case OP_V256_POR:
        case OP_V256_PXOR: case OP_V512_LOAD: case OP_V512_STORE: case OP_V512_ADDPS: case OP_V512_SUBPS: case OP_V512_MULPS:
        case OP_V512_DIVPS: case OP_V512_ADDPD: case OP_V512_SUBPD: case OP_V512_MULPD: case OP_V512_DIVPD: case OP_V512_ANDPS:
        case OP_V512_VORPS: case OP_V512_VXORPS: case OP_KMOVW_TO_K1: case OP_KMOVW_FROM_K1: case OP_KMOVW_TO_K: case OP_KMOVW_FROM_K:
        case OP_KMOVW_KK: case OP_KANDW: case OP_KORW: case OP_KXORW: case OP_KNOTW: case OP_KORTESTW:
        case OP_V512_BLENDPS: case OP_V512_BLENDPD: case OP_V512_MASK_LOAD: case OP_V512_MASK_STORE: case OP_V512_MASK_ADDPS: case OP_V512_MASK_SUBPS:
        case OP_V512_MASK_MULPS: case OP_V512_MASK_DIVPS: case OP_V512_MASK_ADDPD: case OP_V512_MASK_SUBPD: case OP_V512_MASK_MULPD: case OP_V512_MASK_DIVPD:
        case OP_V512_CMP_MASK: case OP_V512_PADDD: case OP_V512_PSUBD: case OP_V512_PMULLD: case OP_V512_PADDQ: case OP_V512_PSUBQ:
        case OP_V512_PMULLQ: case OP_V512_PANDD: case OP_V512_PORD: case OP_V512_PXORD: case OP_V512_PANDND: case OP_V512_PADDB:
        case OP_V512_PSUBB: case OP_V512_PADDW: case OP_V512_PSUBW: case OP_V512_PMULLW: case OP_V512_PMINSD: case OP_V512_PMAXSD:
        case OP_V512_PMINUD: case OP_V512_PMAXUD: case OP_V512_PMAXUB: case OP_V512_PERMD: case OP_V512_PERMPS: case OP_V512_MINPS: case OP_V512_MAXPS:
        case OP_V512_MINPD: case OP_V512_MAXPD: case OP_V512_PMINSQ: case OP_V512_PMAXSQ: case OP_V512_PMINUQ: case OP_V512_PMAXUQ:
        case OP_V512_PSLLVD: case OP_V512_PSRLVD: case OP_V512_PSRAVD: case OP_V512_PSLLVQ: case OP_V512_PSRLVQ: case OP_V512_PSRAVQ:
        case OP_V512_CVTDQ2PS: case OP_V512_CVTPS2DQ: case OP_V512_CVTTPS2DQ: case OP_V512_SQRTPS: case OP_V512_SQRTPD: case OP_V512_PABSD:
        case OP_V512_PABSQ: case OP_V512_FMADD231PH: case OP_V512_COMIEQSH: case OP_V512_COMILTSH: case OP_V512_COMILESH: case OP_V512_COMIGTSH:
        case OP_V512_COMIGESH: case OP_V512_COMINEQSH: case OP_V512_CVTSI2SH: case OP_V512_CVTSI642SH: case OP_V512_CVTSH2SI: case OP_V512_CVTSH2SI64:
        case OP_V512_CVTTSH2SI: case OP_V512_CVTTSH2SI64: case OP_V512_ADDSH: case OP_V512_SUBSH: case OP_V512_MULSH: case OP_V512_DIVSH:
        case OP_V512_MINSH: case OP_V512_MAXSH: case OP_V512_SQRTSH: case OP_V512_CVTSS2SH: case OP_V512_CVTSH2SS: case OP_V512_CVTSD2SH:
        case OP_V512_CVTSH2SD: case OP_V512_FMADD132SH: case OP_V512_FMSUB132SH: case OP_V512_FNMADD132SH: case OP_V512_FNMSUB132SH: case OP_V512_FMADDCPH:
        case OP_V512_FCMADDCPH: case OP_V512_MULCPH: case OP_V512_CMULCPH: case OP_V512_SQRTPH: case OP_V512_CVTPS2PHX: case OP_V512_CVTPH2PSX:
        case OP_V512_CVTW2PH: case OP_V512_CVTPH2W: case OP_V512_CVTTPH2W: case OP_V512_MAXPH: case OP_V512_MINPH: case OP_V512_DIVPH:
        case OP_V512_MULPH: case OP_V512_SUBPH: case OP_V512_ADDPH: case OP_V512_CVTNE2PS2BF16: case OP_V512_CVTNEPS2BF16: case OP_V512_DPBF16PS:
        case OP_V512_COMPRESSW: case OP_V512_COMPRESSB: case OP_V512_PERMI2B: case OP_V512_PERMT2B: case OP_V512_EXPANDW: case OP_V512_EXPANDB:
        case OP_V512_MULTISHIFTQB: case OP_V512_PERMB: case OP_V512_DPWSSDS: case OP_V512_DPWSSD: case OP_V512_DPBUSDS: case OP_V512_MADD52LO: case OP_V512_DPBUSD:
        case OP_V512_POPCNTQ: case OP_V512_POPCNTD: case OP_V512_CONFLICTD: case OP_V512_CONFLICTQ: case OP_V512_EXPANDD: case OP_V512_EXPANDQ:
        case OP_V512_COMPRESSD: case OP_V512_COMPRESSQ: case OP_V512_GATHERDPS: case OP_V512_SCATTERDPS: case OP_V512_PGATHERDD: case OP_V512_PSCATTERDD:
        case OP_V512_GATHERQPD: case OP_V512_SCATTERQPD: case OP_V512_PGATHERQQ: case OP_V512_PSCATTERQQ: case OP_V512_BROADCASTSS: case OP_V512_BROADCASTSD:
        case OP_V512_ADDPS_ROUND: case OP_V512_SUBPS_ROUND: case OP_V512_MULPS_ROUND: case OP_V512_DIVPS_ROUND: case OP_V512_ADDPD_ROUND: case OP_V512_SUBPD_ROUND:
        case OP_V512_MULPD_ROUND: case OP_V512_DIVPD_ROUND: case OP_V512_ADDPS_BCAST: case OP_V512_SUBPS_BCAST: case OP_V512_MULPS_BCAST: case OP_V512_DIVPS_BCAST:
        case OP_V512_ADDPD_BCAST: case OP_V512_SUBPD_BCAST: case OP_V512_MULPD_BCAST: case OP_V512_DIVPD_BCAST: case OP_SVE_PTRUE: case OP_SVE_PFALSE:
        case OP_SVE_WHILELT: case OP_SVE_CNT: case OP_SVE_LD1: case OP_SVE_LD1_WIDEN: case OP_SVE_ST1: case OP_SVE_ST1_NARROW: case OP_SVE_ADD: case OP_SVE_SUB:
        case OP_SVE_MUL: case OP_SVE_DIV: case OP_SVE_AND: case OP_SVE_ORR: case OP_SVE_EOR: case OP_SVE_BIC: case OP_SVE_SEL: case OP_SVE_SHIFT: case OP_SVE_MINMAX: case OP_SVE_MLA: case OP_SVE_UNARY: case OP_SVE_MULH: case OP_SVE_REV: case OP_SVE_DUP: case OP_SVE_CMP:
        case OP_SVE_ADDV: case OP_SVE_QADD: case OP_SVE_QSUB: case OP_RVV_VSETVLI: case OP_RVV_VLE: case OP_RVV_VLE_WIDEN: case OP_RVV_VSE: case OP_RVV_VSE_NARROW:
        case OP_RVV_VADD: case OP_RVV_VSUB: case OP_RVV_VMUL: case OP_RVV_VDIV: case OP_RVV_VREM: case OP_RVV_VAND: case OP_RVV_VOR:
        case OP_RVV_VXOR: case OP_RVV_VCMP: case OP_RVV_VREDSUM: case OP_RVV_VMV_V_X: case OP_RVV_VFMV_V_F: case OP_RVV_VMV_X_S:
        case OP_RVV_VFMV_F_S: case OP_RVV_VLSE: case OP_RVV_VSSE: case OP_RVV_VLUXEI: case OP_RVV_VSUXEI: case OP_FMOV_IMM:
        case OP_FLOAD: case OP_FSTORE: case OP_FADD: case OP_FSUB: case OP_FMUL: case OP_FDIV:
        case OP_FMOV: case OP_LEA_RIP: case OP_MOV_GLOBAL: case OP_SEXT8: case OP_SEXT16: case OP_SEXT32:
        case OP_ZEXT8: case OP_ZEXT16: case OP_ZEXT32: case OP_ATOMIC_OR: case OP_ATOMIC_AND: case OP_ATOMIC_XOR:
        case OP_TLS_LEA: case OP_CVTSS2SD: case OP_CVTSD2SS: case OP_JMP_INDIRECT: case OP_LEA_LABEL: case OP_SETJMP:
        case OP_LONGJMP: case OP_NONLOCAL_GOTO: case OP_ADD128: case OP_SUB128: case OP_MUL128: case OP_AND128:
        case OP_OR128: case OP_XOR128: case OP_NOT128: case OP_NEG128: case OP_SHL128: case OP_SHR128:
        case OP_SAR128: case OP_CMP128: case OP_MOV128: case OP_LOAD128: case OP_VOLATILE_LOAD128: case OP_STORE128: case OP_ZEXT64_128:
        case OP_SEXT64_128: case OP_TRUNC128_64: case OP_MOV128_IMM: case OP_LO128: case OP_HI128: case OP_MK128:
        case OP_ADD64: case OP_SUB64: case OP_MUL64: case OP_AND64: case OP_OR64: case OP_XOR64:
        case OP_NOT64: case OP_NEG64: case OP_SHL64: case OP_SHR64: case OP_SAR64: case OP_CMP64:
        case OP_MOV64: case OP_LOAD64: case OP_STORE64: case OP_ZEXT32_64: case OP_SEXT32_64: case OP_TRUNC64_32:
        case OP_HI64: case OP_MK64: case OP_MOV64_IMM: case OP_DIV64: case OP_MOD64: case OP_UDIV64:
        case OP_UMOD64: case OP_VLOADSS_RAW: case OP_VSTORESS_RAW: case OP_CVTTSD2SS: case OP_ASM: case OP_ASM_ARG:
        case OP_ASM_LABEL: case OP_V128_HADD: case OP_V128_HMIN: case OP_V128_HMAX: case OP_V128_LOAD_STRIDED: case OP_V128_LOAD_WIDEN: case OP_V128_MULHI: case OP_V128_SHR_IMM: case OP_V128_STORE_STRIDED: case OP_V128_STORE_NARROW:
        case OP_V128_GATHER: case OP_V128_SCATTER: case OP_V128_CMP: case OP_V128_SELECT: case OP_VMINPS: case OP_VMAXPS:
        case OP_VMINPD: case OP_VMAXPD: case OP_VPMINSD: case OP_VPMAXSD: case OP_RVV_VREDMIN: case OP_RVV_VREDMAX:
        case OP_SVE_SMINV: case OP_SVE_SMAXV: case OP_SVE_UMAXV: case OP_SVE_UMINV: case OP_SVE_FMINV: case OP_SVE_FMAXV: case OP_SVE_PSTORE: case OP_SVE_PLOAD:
        case OP_ASAN_CHECK: case OP_V128_MASK_ADDPS: case OP_V128_MASK_SUBPS: case OP_V128_MASK_MULPS: case OP_V128_MASK_DIVPS: case OP_V128_MASK_ADDPD:
        case OP_V128_MASK_SUBPD: case OP_V128_MASK_MULPD: case OP_V128_MASK_DIVPD: case OP_V256_MASK_ADDPS: case OP_V256_MASK_SUBPS: case OP_V256_MASK_MULPS:
        case OP_V256_MASK_DIVPS: case OP_V256_MASK_ADDPD: case OP_V256_MASK_SUBPD: case OP_V256_MASK_MULPD: case OP_V256_MASK_DIVPD: case OP_V128_MASK_PINT:
        case OP_V256_MASK_PINT: case OP_V128_CMP_MASK: case OP_V256_CMP_MASK: case OP_V128_BLEND: case OP_V256_BLEND: case OP_V128_MASK_LOAD:
        case OP_V256_MASK_LOAD: case OP_V128_MASK_STORE: case OP_V256_MASK_STORE: case OP_V128_ADDPS_BCAST: case OP_V128_SUBPS_BCAST: case OP_V128_MULPS_BCAST:
        case OP_V128_DIVPS_BCAST: case OP_V128_ADDPD_BCAST: case OP_V128_SUBPD_BCAST: case OP_V128_MULPD_BCAST: case OP_V128_DIVPD_BCAST: case OP_V256_ADDPS_BCAST:
        case OP_V256_SUBPS_BCAST: case OP_V256_MULPS_BCAST: case OP_V256_DIVPS_BCAST: case OP_V256_ADDPD_BCAST: case OP_V256_SUBPD_BCAST: case OP_V256_MULPD_BCAST:
        case OP_V256_DIVPD_BCAST: case OP_FLD_M64REAL: case OP_FLD_M80REAL: case OP_FSTP_M64REAL: case OP_FSTP_M80REAL: case OP_FSTP_M32REAL: case OP_X87_BIN_POP: case OP_X87_CMP_POP2:
            return 0;
        case OP__COUNT: break;
    }
    return 0;
}

/* C99 wrap-extend decision for an instruction's result (slice 2).
 * Returns 1 and sets *w_out (bytes or bit width) / *sign_out (1 =
 * sign-extend) when the result must be canonicalized; 0 = no extend.
 *
 * Mark-first (see the note above); the tag fills exactly ONE gap the
 * mark leaves: the zero_san slot-steal, where an unmarked narrow-class
 * ALU op is immediately followed by an OP_OVF_TRAP on the same temp
 * (the ALU's own mark landed on the trap instead). There the tag drives
 * the extend, deferred past the check by the trap's frame. Other
 * unmarked ops stay unextended - the lowering contract is that
 * canonicalization is either marked, pre-canonicalized (an in-place
 * SEXTn/ZEXTn right after), or restored by the narrow load/store
 * discipline; widening the gap-fill beyond the trap case would emit
 * redundant extends across the inlined-parameter population (see I9).
 */

/* The instruction's C99 width mark (a per-op parameter: byte widths
 * 1/2/4 signed or 8+1/2/4 unsigned, plus bitfield bit widths 3..7).
 * `w & 7` strips the zero-extend flag; w==0 (mark 8/16) is a width-8
 * no-op the emitter absorbs. Ops that repurpose temp_dest or width for
 * non-width-mark metadata (OP_OVF_TRAP, OP_CALL, OP_SYSCALL, OP_CLONE,
 * OP_CALL_ARG, OP_ASM, OP_ASM_ARG, OP_ASM_LABEL) are excluded. */
static inline int zc_mark_extend(const Instr *instr, int *w_out, int *sign_out) {
    if (!instr || instr->temp_dest == TEMP_NONE) return 0;
    if (instr->width == 0) return 0;
    if (instr->op == OP_OVF_TRAP || instr->op == OP_ASAN_CHECK || instr->op == OP_CALL ||
        instr->op == OP_SYSCALL || instr->op == OP_CLONE ||
        instr->op == OP_CALL_ARG || instr->op == OP_CALL_FPSLOT || instr->op == OP_CALL_RANGE || instr->op == OP_ASM ||
        instr->op == OP_ASM_ARG || instr->op == OP_ASM_LABEL) {
        return 0;
    }
    *w_out = (int)(instr->width & 7);
    *sign_out = (instr->width < 8) ? 1 : 0;
    return 1;
}

/* `v` as the emitters would leave it in the destination after the C width
 * mark. Constant folders must apply this before they drop the mark. */
static inline int64_t zc_mark_apply(const Instr *instr, int64_t v) {
    int w = 0, sign = 0;
    if (!zc_mark_extend(instr, &w, &sign) || w == 0) return v;
    int bits = (w == 1 || w == 2 || w == 4) ? w * 8 : w;
    uint64_t mask = (UINT64_C(1) << bits) - 1, r = (uint64_t)v & mask;
    if (sign && (r >> (bits - 1))) r |= ~mask;
    return (int64_t)r;
}

/* The tag-driven extend for an UNmarked narrow-class ALU op on a
 * tagged int/uint temp of width 1/2/4 (w==8 needs no extend). Used
 * only for the OVF-adjacent deferral (see zc_mark_extend's note). */
static inline int zc_tag_extend(const ZeroCCCompiler *c, const Instr *instr,
                                int *w_out, int *sign_out) {
    if (!instr || instr->temp_dest == TEMP_NONE || instr->width != 0) return 0;
    if (!zc_op_can_define_narrow_int(instr->op)) return 0;
    ZcTypeRef tag = zc_temp_tag(c, instr->temp_dest);
    uint8_t cls = zc_tag_class(tag);
    if (cls != ZC_TAGCLS_INT && cls != ZC_TAGCLS_UINT) return 0;
    int w = zc_tag_width_bytes(tag);
    if (w != 1 && w != 2 && w != 4) return 0;
    *w_out = w;
    *sign_out = (cls == ZC_TAGCLS_INT) ? 1 : 0;
    return 1;
}

/* Is this DIV/MOD unsigned? The UAC result type decides, and the mark
 * is the UAC verdict emitted at the producer site - so a PRESENT mark
 * (the [u] cond mark or the zero-extend width flag) always wins, exactly
 * as in the legacy code. When the mark is silent (a compound-assign /
 * desugared div whose operands the width inference couldn't classify),
 * the dest tag decides - but only at width >= 4: C integer promotion
 * means a sub-int division is a signed int division, and the LHS-type
 * tag that compound-assign stamps on its op temp (e.g. UINT(1) for
 * `unsigned char x; x /= y;`) is the assignment type, not the division
 * type (c-torture execute/20030128-1.c). */
static inline int zc_div_is_unsigned(const ZeroCCCompiler *c, const Instr *instr) {
    if (instr->cond != 0 || instr->width != 0) {
        return (instr->cond != 0 || instr->width > 8) ? 1 : 0;
    }
    ZcTypeRef tag = zc_temp_tag(c, instr->temp_dest);
    if (zc_tag_width_bytes(tag) < 4) return 0;
    uint8_t cls = zc_tag_class(tag);
    if (cls == ZC_TAGCLS_UINT) return 1;
    if (cls == ZC_TAGCLS_INT) return 0;
    return 0;
}

/* OP_OVF_TRAP check width (4 or 8): tag-first from the checked temp
 * (invariant I2: it must be a signed int of exactly the check width),
 * falling back to the instruction's check-width field. The tag is
 * trusted only when it AGREES with the field: the checked temp can
 * carry an assignment-expression stamp of a different width (a
 * `long l = a + b;` where the int add's check is width 4 but the
 * lvalue's tag says 8), and the field is the check width by
 * construction - agreement (I2) is what makes the tag a safe source. */
static inline int zc_ovf_trap_width(const ZeroCCCompiler *c, const Instr *instr) {
    ZcTypeRef tag = zc_temp_tag(c, instr->temp_dest);
    if (zc_tag_class(tag) == ZC_TAGCLS_INT) {
        int w = zc_tag_width_bytes(tag);
        if ((w == 4 || w == 8) && w == (int)instr->width) return w;
    }
    return (int)instr->width;
}

/* Does `nx` (the instruction right after a narrow result op)
 * canonicalize the same temp in-place via SEXTn/ZEXTn - the
 * compound-assign / narrow-local-store pattern (unmarked ALU op +
 * SEXT32 + 64-bit slot store)? Matches on temp, direction (SEXT <->
 * INT tag, ZEXT <-> UINT tag) and width (n == tagged width): a wider,
 * narrower or opposite-direction extend is not a canonicalization of
 * this value. In-place extends set temp_dest == temp_src1 == temp. */
static inline int zc_next_canonicalizes(const ZeroCCCompiler *c, const Instr *nx,
                                        uint32_t temp) {
    if (!nx || temp == TEMP_NONE) return 0;
    if (nx->temp_dest != temp || nx->temp_src1 != temp) return 0;
    int w = 0, sign = 0;
    switch (nx->op) {
        case OP_SEXT8:  w = 1; sign = 1; break;
        case OP_SEXT16: w = 2; sign = 1; break;
        case OP_SEXT32: w = 4; sign = 1; break;
        case OP_ZEXT8:  w = 1; sign = 0; break;
        case OP_ZEXT16: w = 2; sign = 0; break;
        case OP_ZEXT32: w = 4; sign = 0; break;
        default: return 0;
    }
    ZcTypeRef tag = zc_temp_tag(c, temp);
    return zc_tag_width_bytes(tag) == w &&
           ((sign && zc_tag_class(tag) == ZC_TAGCLS_INT) ||
            (!sign && zc_tag_class(tag) == ZC_TAGCLS_UINT));
}

/* Insert instruction at specific index (shifts existing instructions) */
void ir_insert_at(ZeroCCCompiler *c, size_t idx, Instr instr);

/* IR emit and insert helpers live in ir_emit_inline.h (include it where used). */

#endif /* ZERO_CC_IR_H */

/* Debug: Print IR count */
