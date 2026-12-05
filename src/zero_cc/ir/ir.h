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


/* Special register constants */
#define REG_FLAGS 255  /* Special flag register for explicit flag dependency tracking */

/* Call argument tracking constants. Must stay >= ZERO_CC_MAX_PARAMS so a
 * call can pass every parameter of the largest representable function. */
#define IR_CALL_MAX_ARGS 256
#define IR_CALL_MAX_SITES 1024

/* Special register constants */
#define REG_FLAGS 255  /* Special flag register for explicit flag dependency tracking (uint8 flags fields) */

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

/* Opcode definitions - 51 opcodes */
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
} Opcode;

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

/* Helper: Get opcode name for debugging */
static inline const char* ir_opcode_name(Opcode op) {
    switch (op) {
        case OP_NOP: return "NOP";
        case OP_MOV_IMM: return "MOV_IMM";
        case OP_MOV_MEM: return "MOV_MEM";
        case OP_MOV: return "MOV";
        case OP_MOV_REG: return "MOV_REG";
        case OP_LEA: return "LEA";
        case OP_PUSH: return "PUSH";
        case OP_POP: return "POP";
        case OP_ADD_IMM: return "ADD_IMM";
        case OP_SUB_IMM: return "SUB_IMM";
        case OP_ADD: return "ADD";
        case OP_SUB: return "SUB";
        case OP_MUL: return "MUL";
        case OP_OVF_TRAP: return "OVF_TRAP";
        case OP_DIV: return "DIV";
        case OP_MOD: return "MOD";
        case OP_NEG: return "NEG";
        case OP_SEXT8: return "SEXT8";
        case OP_SEXT16: return "SEXT16";
        case OP_SEXT32: return "SEXT32";
        case OP_ZEXT8: return "ZEXT8";
        case OP_ZEXT16: return "ZEXT16";
        case OP_ZEXT32: return "ZEXT32";
        case OP_INC: return "INC";
        case OP_DEC: return "DEC";
        case OP_AND: return "AND";
        case OP_OR: return "OR";
        case OP_XOR: return "XOR";
        case OP_NOT: return "NOT";
        case OP_LNOT: return "LNOT";
        case OP_SHL: return "SHL";
        case OP_SHR: return "SHR";
        case OP_SAR: return "SAR";
        case OP_CMP: return "CMP";
        case OP_COND_SET: return "COND_SET";
        case OP_JMP: return "JMP";
        case OP_JE: return "JE";
        case OP_JNE: return "JNE";
        case OP_JL: return "JL";
        case OP_JLE: return "JLE";
        case OP_JG: return "JG";
        case OP_JCOND: return "JCOND";
        case OP_JMP_LABEL: return "JMP_LABEL";
        case OP_CALL: return "CALL";
        case OP_CALL_INDIRECT: return "CALL_INDIRECT";
        case OP_RET: return "RET";
        case OP_PROLOGUE: return "PROLOGUE";
        case OP_EPILOGUE: return "EPILOGUE";
        case OP_DEAD: return "DEAD";
        case OP_PARAM_SAVE_INT: return "PARAM_SAVE_INT";
        case OP_PARAM_SAVE_FP: return "PARAM_SAVE_FP";
        case OP_VARIADIC_SPILL: return "VARIADIC_SPILL";
        case OP_LABEL: return "LABEL";
        case OP_DEREF: return "DEREF";
        case OP_LOAD_BYTE: return "LOAD_BYTE";
        case OP_CMP_ZERO: return "CMP_ZERO";
        case OP_STACK_ALIGN: return "STACK_ALIGN";
        case OP_CVTTSD2SI: return "CVTTSD2SI";
        case OP_CVTSI2SD: return "CVTSI2SD";
        case OP_LOAD_16: return "LOAD_16";
        case OP_LOAD_32: return "LOAD_32";
        case OP_STORE_BYTE: return "STORE_BYTE";
        case OP_STORE_16: return "STORE_16";
        case OP_STORE_32: return "STORE_32";
        case OP_STORE_64: return "STORE_64";
        case OP_VLA_ALLOC: return "VLA_ALLOC";
        case OP_ATOMIC_XADD: return "ATOMIC_XADD";
        case OP_ATOMIC_OR: return "ATOMIC_OR";
        case OP_ATOMIC_AND: return "ATOMIC_AND";
        case OP_ATOMIC_XOR: return "ATOMIC_XOR";
        case OP_ATOMIC_CMPXCHG: return "ATOMIC_CMPXCHG";
        case OP_SYSCALL: return "SYSCALL";
        case OP_CLONE: return "CLONE";
        case OP_ATOMIC_CMPXCHG_BOOL: return "ATOMIC_CMPXCHG_BOOL";
        case OP_ATOMIC_XCHG: return "ATOMIC_XCHG";
        case OP_MFENCE: return "MFENCE";
        case OP_TRAP: return "TRAP";
        case OP_SEMIHOSTING: return "SEMIHOSTING";
        case OP_FMOV_IMM: return "FMOV_IMM";
        case OP_FLOAD: return "FLOAD";
        case OP_FSTORE: return "FSTORE";
        case OP_FADD: return "FADD";
        case OP_FSUB: return "FSUB";
        case OP_FMUL: return "FMUL";
        case OP_FDIV: return "FDIV";
        case OP_FLD_M64REAL: return "FLD_M64REAL";
        case OP_FSTP_M64REAL: return "FSTP_M64REAL";
        case OP_FSTP_M80REAL: return "FSTP_M80REAL";
        case OP_FMOV: return "FMOV";
        case OP_VADDSS: return "VADDSS";
        case OP_VSUBSS: return "VSUBSS";
        case OP_VMULSS: return "VMULSS";
        case OP_VDIVSS: return "VDIVSS";
        case OP_VADDSD: return "VADDSD";
        case OP_VSUBSD: return "VSUBSD";
        case OP_VMULSD: return "VMULSD";
        case OP_VDIVSD: return "VDIVSD";
        case OP_VMOV: return "VMOV";
        case OP_VMOVSS: return "VMOVSS";
        case OP_VMOVSD: return "VMOVSD";
        case OP_VLOAD: return "VLOAD";
        case OP_VSTORE: return "VSTORE";
        case OP_VLOADSS: return "VLOADSS";
        case OP_VLOADSD: return "VLOADSD";
        case OP_VSTORESS: return "VSTORESS";
        case OP_VSTORESD: return "VSTORESD";
        case OP_VCVT_SI2SS: return "VCVT_SI2SS";
        case OP_VCVT_SS2SI: return "VCVT_SS2SI";
        case OP_VCVT_SI2SD: return "VCVT_SI2SD";
        case OP_VCVT_SD2SI: return "VCVT_SD2SI";
        case OP_CVTSS2SD: return "CVTSS2SD";
        case OP_CVTSD2SS: return "CVTSD2SS";
        case OP_VCMPSS: return "VCMPSS";
        case OP_VCMPSD: return "VCMPSD";
        case OP_VAND: return "VAND";
        case OP_VOR: return "VOR";
        case OP_VXOR: return "VXOR";
        case OP_VSHUF: return "VSHUF";
        case OP_VANDN: return "VANDN";
        case OP_VORPS: return "VORPS";
        case OP_VSUBPS: return "VSUBPS";
        case OP_VMULPS: return "VMULPS";
        case OP_VADDPS: return "VADDPS";
        case OP_VDIVPS: return "VDIVPS";
        case OP_VSUBPD: return "VSUBPD";
        case OP_VMULPD: return "VMULPD";
        case OP_VADDPD: return "VADDPD";
        case OP_VDIVPD: return "VDIVPD";
        case OP_VMOVAPS: return "VMOVAPS";
        case OP_VMOVAPD: return "VMOVAPD";
        case OP_VANDPS: return "VANDPS";
        case OP_VXORPS: return "VXORPS";
        case OP_VSHUFPS: return "VSHUFPS";
        case OP_VPADDB: return "VPADDB";
        case OP_VPSUBB: return "VPSUBB";
        case OP_VPADDW: return "VPADDW";
        case OP_VPSUBW: return "VPSUBW";
        case OP_VPMULLW: return "VPMULLW";
        case OP_VPADDD: return "VPADDD";
        case OP_VPSUBD: return "VPSUBD";
        case OP_VPMULLD: return "VPMULLD";
        case OP_V256_LOAD: return "V256_LOAD";
        case OP_V256_STORE: return "V256_STORE";
        case OP_V256_ADDPS: return "V256_ADDPS";
        case OP_V256_SUBPS: return "V256_SUBPS";
        case OP_V256_MULPS: return "V256_MULPS";
        case OP_V256_DIVPS: return "V256_DIVPS";
        case OP_V256_ADDPD: return "V256_ADDPD";
        case OP_V256_SUBPD: return "V256_SUBPD";
        case OP_V256_MULPD: return "V256_MULPD";
        case OP_V256_DIVPD: return "V256_DIVPD";
        case OP_V256_ANDPS: return "V256_ANDPS";
        case OP_V256_VORPS: return "V256_VORPS";
        case OP_V256_VXORPS: return "V256_VXORPS";
        case OP_V256_ZEROUPPER: return "V256_ZEROUPPER";
        case OP_V256_PADDB: return "V256_PADDB";
        case OP_V256_PSUBB: return "V256_PSUBB";
        case OP_V256_PADDW: return "V256_PADDW";
        case OP_V256_PSUBW: return "V256_PSUBW";
        case OP_V256_PMULLW: return "V256_PMULLW";
        case OP_V256_PADDD: return "V256_PADDD";
        case OP_V256_PSUBD: return "V256_PSUBD";
        case OP_V256_PMULLD: return "V256_PMULLD";
        case OP_V256_PADDQ: return "V256_PADDQ";
        case OP_V256_PSUBQ: return "V256_PSUBQ";
        case OP_V256_PAND: return "V256_PAND";
        case OP_V256_POR: return "V256_POR";
        case OP_V256_PXOR: return "V256_PXOR";
        case OP_V512_LOAD: return "V512_LOAD";
        case OP_V512_STORE: return "V512_STORE";
        case OP_V512_ADDPS: return "V512_ADDPS";
        case OP_V512_SUBPS: return "V512_SUBPS";
        case OP_V512_MULPS: return "V512_MULPS";
        case OP_V512_DIVPS: return "V512_DIVPS";
        case OP_V512_ADDPD: return "V512_ADDPD";
        case OP_V512_SUBPD: return "V512_SUBPD";
        case OP_V512_MULPD: return "V512_MULPD";
        case OP_V512_DIVPD: return "V512_DIVPD";
        case OP_V512_ANDPS: return "V512_ANDPS";
        case OP_V512_VORPS: return "V512_VORPS";
        case OP_V512_VXORPS: return "V512_VXORPS";
        case OP_KMOVW_TO_K1: return "KMOVW_TO_K1";
        case OP_KMOVW_FROM_K1: return "KMOVW_FROM_K1";
        case OP_KMOVW_TO_K: return "KMOVW_TO_K";
        case OP_KMOVW_FROM_K: return "KMOVW_FROM_K";
        case OP_KMOVW_KK: return "KMOVW_KK";
        case OP_KANDW: return "KANDW";
        case OP_KORW: return "KORW";
        case OP_KXORW: return "KXORW";
        case OP_KNOTW: return "KNOTW";
        case OP_KORTESTW: return "KORTESTW";
        case OP_V512_BLENDPS: return "V512_BLENDPS";
        case OP_V512_BLENDPD: return "V512_BLENDPD";
        case OP_V512_MASK_LOAD: return "V512_MASK_LOAD";
        case OP_V512_MASK_STORE: return "V512_MASK_STORE";
        case OP_V512_MASK_ADDPS: return "V512_MASK_ADDPS";
        case OP_V512_MASK_SUBPS: return "V512_MASK_SUBPS";
        case OP_V512_MASK_MULPS: return "V512_MASK_MULPS";
        case OP_V512_MASK_DIVPS: return "V512_MASK_DIVPS";
        case OP_V512_MASK_ADDPD: return "V512_MASK_ADDPD";
        case OP_V512_MASK_SUBPD: return "V512_MASK_SUBPD";
        case OP_V512_MASK_MULPD: return "V512_MASK_MULPD";
        case OP_V512_MASK_DIVPD: return "V512_MASK_DIVPD";
        case OP_V512_CMP_MASK: return "V512_CMP_MASK";
        case OP_V512_PADDD: return "V512_PADDD";
        case OP_V512_PSUBD: return "V512_PSUBD";
        case OP_V512_PMULLD: return "V512_PMULLD";
        case OP_V512_PADDQ: return "V512_PADDQ";
        case OP_V512_PSUBQ: return "V512_PSUBQ";
        case OP_V512_PMULLQ: return "V512_PMULLQ";
        case OP_V512_PANDD: return "V512_PANDD";
        case OP_V512_PORD: return "V512_PORD";
        case OP_V512_PXORD: return "V512_PXORD";
        case OP_V512_PANDND: return "V512_PANDND";
        case OP_V512_PADDB: return "V512_PADDB";
        case OP_V512_PSUBB: return "V512_PSUBB";
        case OP_V512_PADDW: return "V512_PADDW";
        case OP_V512_PSUBW: return "V512_PSUBW";
        case OP_V512_PMULLW: return "V512_PMULLW";
        case OP_V512_PMINSD: return "V512_PMINSD";
        case OP_V512_PMAXSD: return "V512_PMAXSD";
        case OP_V512_PMINUD: return "V512_PMINUD";
        case OP_V512_PMAXUD: return "V512_PMAXUD";
        case OP_V512_PERMD: return "V512_PERMD";
        case OP_V512_PERMPS: return "V512_PERMPS";
        case OP_V512_MINPS: return "V512_MINPS";
        case OP_V512_MAXPS: return "V512_MAXPS";
        case OP_V512_MINPD: return "V512_MINPD";
        case OP_V512_MAXPD: return "V512_MAXPD";
        case OP_V512_PMINSQ: return "V512_PMINSQ";
        case OP_V512_PMAXSQ: return "V512_PMAXSQ";
        case OP_V512_PMINUQ: return "V512_PMINUQ";
        case OP_V512_PMAXUQ: return "V512_PMAXUQ";
        case OP_V512_PSLLVD: return "V512_PSLLVD";
        case OP_V512_PSRLVD: return "V512_PSRLVD";
        case OP_V512_PSRAVD: return "V512_PSRAVD";
        case OP_V512_PSLLVQ: return "V512_PSLLVQ";
        case OP_V512_PSRLVQ: return "V512_PSRLVQ";
        case OP_V512_PSRAVQ: return "V512_PSRAVQ";
        case OP_V512_CVTDQ2PS: return "V512_CVTDQ2PS";
        case OP_V512_CVTPS2DQ: return "V512_CVTPS2DQ";
        case OP_V512_CVTTPS2DQ: return "V512_CVTTPS2DQ";
        case OP_V512_SQRTPS: return "V512_SQRTPS";
        case OP_V512_SQRTPD: return "V512_SQRTPD";
        case OP_V512_PABSD: return "V512_PABSD";
        case OP_V512_PABSQ: return "V512_PABSQ";
        case OP_V512_FMADD231PH: return "V512_FMADD231PH";
        case OP_V512_COMIEQSH: return "V512_COMIEQSH";
        case OP_V512_COMILTSH: return "V512_COMILTSH";
        case OP_V512_COMILESH: return "V512_COMILESH";
        case OP_V512_COMIGTSH: return "V512_COMIGTSH";
        case OP_V512_COMIGESH: return "V512_COMIGESH";
        case OP_V512_COMINEQSH: return "V512_COMINEQSH";
        case OP_V512_CVTSI2SH: return "V512_CVTSI2SH";
        case OP_V512_CVTSI642SH: return "V512_CVTSI642SH";
        case OP_V512_CVTSH2SI: return "V512_CVTSH2SI";
        case OP_V512_CVTSH2SI64: return "V512_CVTSH2SI64";
        case OP_V512_CVTTSH2SI: return "V512_CVTTSH2SI";
        case OP_V512_CVTTSH2SI64: return "V512_CVTTSH2SI64";
        case OP_V512_ADDSH: return "V512_ADDSH";
        case OP_V512_SUBSH: return "V512_SUBSH";
        case OP_V512_MULSH: return "V512_MULSH";
        case OP_V512_DIVSH: return "V512_DIVSH";
        case OP_V512_MINSH: return "V512_MINSH";
        case OP_V512_MAXSH: return "V512_MAXSH";
        case OP_V512_SQRTSH: return "V512_SQRTSH";
        case OP_V512_CVTSS2SH: return "V512_CVTSS2SH";
        case OP_V512_CVTSH2SS: return "V512_CVTSH2SS";
        case OP_V512_CVTSD2SH: return "V512_CVTSD2SH";
        case OP_V512_CVTSH2SD: return "V512_CVTSH2SD";
        case OP_V512_FMADD132SH: return "V512_FMADD132SH";
        case OP_V512_FMSUB132SH: return "V512_FMSUB132SH";
        case OP_V512_FNMADD132SH: return "V512_FNMADD132SH";
        case OP_V512_FNMSUB132SH: return "V512_FNMSUB132SH";
        case OP_V512_FMADDCPH: return "V512_FMADDCPH";
        case OP_V512_FCMADDCPH: return "V512_FCMADDCPH";
        case OP_V512_MULCPH: return "V512_MULCPH";
        case OP_V512_CMULCPH: return "V512_CMULCPH";
        case OP_V512_SQRTPH: return "V512_SQRTPH";
        case OP_V512_MAXPH: return "V512_MAXPH";
        case OP_V512_MINPH: return "V512_MINPH";
        case OP_V512_DIVPH: return "V512_DIVPH";
        case OP_V512_MULPH: return "V512_MULPH";
        case OP_V512_SUBPH: return "V512_SUBPH";
        case OP_V512_ADDPH: return "V512_ADDPH";
        case OP_V512_CVTNE2PS2BF16: return "V512_CVTNE2PS2BF16";
        case OP_V512_CVTNEPS2BF16: return "V512_CVTNEPS2BF16";
        case OP_V512_CVTPS2PHX: return "V512_CVTPS2PHX";
        case OP_V512_CVTPH2PSX: return "V512_CVTPH2PSX";
        case OP_V512_CVTW2PH: return "V512_CVTW2PH";
        case OP_V512_CVTPH2W: return "V512_CVTPH2W";
        case OP_V512_CVTTPH2W: return "V512_CVTTPH2W";
        case OP_V512_DPBF16PS: return "V512_DPBF16PS";
        case OP_V512_COMPRESSW: return "V512_COMPRESSW";
        case OP_V512_COMPRESSB: return "V512_COMPRESSB";
        case OP_V512_PERMI2B: return "V512_PERMI2B";
        case OP_V512_PERMT2B: return "V512_PERMT2B";
        case OP_V512_EXPANDW: return "V512_EXPANDW";
        case OP_V512_EXPANDB: return "V512_EXPANDB";
        case OP_V512_MULTISHIFTQB: return "V512_MULTISHIFTQB";
        case OP_V512_PERMB: return "V512_PERMB";
        case OP_V512_DPWSSDS: return "V512_DPWSSDS";
        case OP_V512_DPWSSD: return "V512_DPWSSD";
        case OP_V512_DPBUSDS: return "V512_DPBUSDS";
        case OP_V512_DPBUSD: return "V512_DPBUSD";
        case OP_V512_POPCNTQ: return "V512_POPCNTQ";
        case OP_V512_POPCNTD: return "V512_POPCNTD";
        case OP_V512_CONFLICTD: return "V512_CONFLICTD";
        case OP_V512_CONFLICTQ: return "V512_CONFLICTQ";
        case OP_V512_EXPANDD: return "V512_EXPANDD";
        case OP_V512_EXPANDQ: return "V512_EXPANDQ";
        case OP_V512_COMPRESSD: return "V512_COMPRESSD";
        case OP_V512_COMPRESSQ: return "V512_COMPRESSQ";
        case OP_V512_GATHERDPS: return "V512_GATHERDPS";
        case OP_V512_SCATTERDPS: return "V512_SCATTERDPS";
        case OP_V512_PGATHERDD: return "V512_PGATHERDD";
        case OP_V512_PSCATTERDD: return "V512_PSCATTERDD";
        case OP_V512_GATHERQPD: return "V512_GATHERQPD";
        case OP_V512_SCATTERQPD: return "V512_SCATTERQPD";
        case OP_V512_PGATHERQQ: return "V512_PGATHERQQ";
        case OP_V512_PSCATTERQQ: return "V512_PSCATTERQQ";
        case OP_V512_BROADCASTSS: return "V512_BROADCASTSS";
        case OP_V512_BROADCASTSD: return "V512_BROADCASTSD";
        case OP_V512_ADDPS_ROUND: return "V512_ADDPS_ROUND";
        case OP_V512_SUBPS_ROUND: return "V512_SUBPS_ROUND";
        case OP_V512_MULPS_ROUND: return "V512_MULPS_ROUND";
        case OP_V512_DIVPS_ROUND: return "V512_DIVPS_ROUND";
        case OP_V512_ADDPD_ROUND: return "V512_ADDPD_ROUND";
        case OP_V512_SUBPD_ROUND: return "V512_SUBPD_ROUND";
        case OP_V512_MULPD_ROUND: return "V512_MULPD_ROUND";
        case OP_V512_DIVPD_ROUND: return "V512_DIVPD_ROUND";
        case OP_V512_ADDPS_BCAST: return "V512_ADDPS_BCAST";
        case OP_V512_SUBPS_BCAST: return "V512_SUBPS_BCAST";
        case OP_V512_MULPS_BCAST: return "V512_MULPS_BCAST";
        case OP_V512_DIVPS_BCAST: return "V512_DIVPS_BCAST";
        case OP_V512_ADDPD_BCAST: return "V512_ADDPD_BCAST";
        case OP_V512_SUBPD_BCAST: return "V512_SUBPD_BCAST";
        case OP_V512_MULPD_BCAST: return "V512_MULPD_BCAST";
        case OP_V512_DIVPD_BCAST: return "V512_DIVPD_BCAST";
        case OP_SVE_PTRUE: return "SVE_PTRUE"; case OP_SVE_PFALSE: return "SVE_PFALSE";
        case OP_SVE_WHILELT: return "SVE_WHILELT";
        case OP_SVE_CNT: return "SVE_CNT";
        case OP_SVE_LD1: return "SVE_LD1";
        case OP_SVE_ST1: return "SVE_ST1";
        case OP_SVE_ADD: return "SVE_ADD"; case OP_SVE_SUB: return "SVE_SUB";
        case OP_SVE_MUL: return "SVE_MUL"; case OP_SVE_DIV: return "SVE_DIV";
        case OP_SVE_AND: return "SVE_AND";
        case OP_SVE_ORR: return "SVE_ORR";
        case OP_SVE_EOR: return "SVE_EOR";
        case OP_SVE_CMP: return "SVE_CMP";
        case OP_SVE_ADDV: return "SVE_ADDV";
        case OP_SVE_QADD: return "SVE_QADD";
        case OP_SVE_QSUB: return "SVE_QSUB";
        case OP_RVV_VSETVLI: return "RVV_VSETVLI";
        case OP_RVV_VLE: return "RVV_VLE";
        case OP_RVV_VSE: return "RVV_VSE";
        case OP_RVV_VADD: return "RVV_VADD";
        case OP_RVV_VSUB: return "RVV_VSUB";
        case OP_RVV_VMUL: return "RVV_VMUL";
        case OP_RVV_VDIV: return "RVV_VDIV";
        case OP_RVV_VAND: return "RVV_VAND";
        case OP_RVV_VOR: return "RVV_VOR";
        case OP_RVV_VXOR: return "RVV_VXOR";
        case OP_RVV_VCMP: return "RVV_VCMP";
        case OP_RVV_VREDSUM: return "RVV_VREDSUM";
        case OP_RVV_VMV_V_X: return "RVV_VMV_V_X";
        case OP_RVV_VFMV_V_F: return "RVV_VFMV_V_F";
        case OP_RVV_VMV_X_S: return "RVV_VMV_X_S";
        case OP_RVV_VFMV_F_S: return "RVV_VFMV_F_S";
        case OP_RVV_VLSE: return "RVV_VLSE";
        case OP_RVV_VSSE: return "RVV_VSSE";
        case OP_RVV_VLUXEI: return "RVV_VLUXEI";
        case OP_RVV_VSUXEI: return "RVV_VSUXEI";
        case OP_LEA_RIP: return "LEA_RIP";
        case OP_MOV_GLOBAL: return "MOV_GLOBAL";
        case OP_JMP_INDIRECT: return "JMP_INDIRECT";
        case OP_LEA_LABEL: return "LEA_LABEL";
        case OP_SETJMP: return "SETJMP";
        case OP_LONGJMP: return "LONGJMP";
        case OP_NONLOCAL_GOTO: return "NONLOCAL_GOTO";
        case OP_ADD128: return "ADD128";
        case OP_SUB128: return "SUB128";
        case OP_MUL128: return "MUL128";
        case OP_AND128: return "AND128";
        case OP_OR128: return "OR128";
        case OP_XOR128: return "XOR128";
        case OP_NOT128: return "NOT128";
        case OP_NEG128: return "NEG128";
        case OP_SHL128: return "SHL128";
        case OP_SHR128: return "SHR128";
        case OP_SAR128: return "SAR128";
        case OP_CMP128: return "CMP128";
        case OP_MOV128: return "MOV128";
        case OP_LOAD128: return "LOAD128";
        case OP_STORE128: return "STORE128";
        case OP_ZEXT64_128: return "ZEXT64_128";
        case OP_SEXT64_128: return "SEXT64_128";
        case OP_TRUNC128_64: return "TRUNC128_64";
        case OP_MOV128_IMM: return "MOV128_IMM";
        case OP_LO128: return "LO128";
        case OP_HI128: return "HI128";
        case OP_MK128: return "MK128";
        case OP_ADD64: return "ADD64";
        case OP_SUB64: return "SUB64";
        case OP_MUL64: return "MUL64";
        case OP_AND64: return "AND64";
        case OP_OR64: return "OR64";
        case OP_XOR64: return "XOR64";
        case OP_NOT64: return "NOT64";
        case OP_NEG64: return "NEG64";
        case OP_SHL64: return "SHL64";
        case OP_SHR64: return "SHR64";
        case OP_SAR64: return "SAR64";
        case OP_CMP64: return "CMP64";
        case OP_MOV64: return "MOV64";
        case OP_LOAD64: return "LOAD64";
        case OP_STORE64: return "STORE64";
        case OP_ZEXT32_64: return "ZEXT32_64";
        case OP_SEXT32_64: return "SEXT32_64";
        case OP_TRUNC64_32: return "TRUNC64_32";
        case OP_HI64: return "HI64";
        case OP_MK64: return "MK64";
        case OP_MOV64_IMM: return "MOV64_IMM";
        case OP_DIV64: return "DIV64";
        case OP_MOD64: return "MOD64";
        case OP_UDIV64: return "UDIV64";
        case OP_UMOD64: return "UMOD64";
        case OP_VLOADSS_RAW: return "VLOADSS_RAW";
        case OP_VSTORESS_RAW: return "VSTORESS_RAW";
        case OP_CVTTSD2SS: return "CVTTSD2SS";
        case OP_ASM: return "ASM";
        case OP_ASM_ARG: return "ASM_ARG";
        case OP_ASM_LABEL: return "ASM_LABEL";
        case OP_V128_HADD: return "V128_HADD";
        case OP_V128_HMIN: return "V128_HMIN";
        case OP_V128_HMAX: return "V128_HMAX";
        case OP_V128_LOAD_STRIDED: return "V128_LOAD_STRIDED";
        case OP_V128_STORE_STRIDED: return "V128_STORE_STRIDED";
        case OP_V128_GATHER: return "V128_GATHER";
        case OP_V128_SCATTER: return "V128_SCATTER";
        case OP_V128_CMP: return "V128_CMP";
        case OP_V128_SELECT: return "V128_SELECT";
        case OP_VMINPS: return "VMINPS";
        case OP_VMAXPS: return "VMAXPS";
        case OP_VMINPD: return "VMINPD";
        case OP_VMAXPD: return "VMAXPD";
        case OP_VPMINSD: return "VPMINSD";
        case OP_VPMAXSD: return "VPMAXSD";
        case OP_RVV_VREDMIN: return "RVV_VREDMIN";
        case OP_RVV_VREDMAX: return "RVV_VREDMAX";
        case OP_SVE_SMINV: return "SVE_SMINV";
        case OP_SVE_SMAXV: return "SVE_SMAXV";
        case OP_SVE_FMINV: return "SVE_FMINV";
        case OP_SVE_FMAXV: return "SVE_FMAXV";
        case OP_SVE_PSTORE: return "SVE_PSTORE"; case OP_SVE_PLOAD: return "SVE_PLOAD";
        case OP_ASAN_CHECK: return "ASAN_CHECK";
        case OP_V128_MASK_ADDPS: return "V128_MASK_ADDPS";
        case OP_V128_MASK_SUBPS: return "V128_MASK_SUBPS";
        case OP_V128_MASK_MULPS: return "V128_MASK_MULPS";
        case OP_V128_MASK_DIVPS: return "V128_MASK_DIVPS";
        case OP_V128_MASK_ADDPD: return "V128_MASK_ADDPD";
        case OP_V128_MASK_SUBPD: return "V128_MASK_SUBPD";
        case OP_V128_MASK_MULPD: return "V128_MASK_MULPD";
        case OP_V128_MASK_DIVPD: return "V128_MASK_DIVPD";
        case OP_V256_MASK_ADDPS: return "V256_MASK_ADDPS";
        case OP_V256_MASK_SUBPS: return "V256_MASK_SUBPS";
        case OP_V256_MASK_MULPS: return "V256_MASK_MULPS";
        case OP_V256_MASK_DIVPS: return "V256_MASK_DIVPS";
        case OP_V256_MASK_ADDPD: return "V256_MASK_ADDPD";
        case OP_V256_MASK_SUBPD: return "V256_MASK_SUBPD";
        case OP_V256_MASK_MULPD: return "V256_MASK_MULPD";
        case OP_V256_MASK_DIVPD: return "V256_MASK_DIVPD";
        case OP_V128_MASK_PINT: return "V128_MASK_PINT";
        case OP_V256_MASK_PINT: return "V256_MASK_PINT";
        case OP_V128_CMP_MASK: return "V128_CMP_MASK";
        case OP_V256_CMP_MASK: return "V256_CMP_MASK";
        case OP_V128_BLEND: return "V128_BLEND";
        case OP_V256_BLEND: return "V256_BLEND";
        case OP_V128_MASK_LOAD: return "V128_MASK_LOAD";
        case OP_V256_MASK_LOAD: return "V256_MASK_LOAD";
        case OP_V128_MASK_STORE: return "V128_MASK_STORE";
        case OP_V256_MASK_STORE: return "V256_MASK_STORE";
        case OP_V128_ADDPS_BCAST: return "V128_ADDPS_BCAST";
        case OP_V128_SUBPS_BCAST: return "V128_SUBPS_BCAST";
        case OP_V128_MULPS_BCAST: return "V128_MULPS_BCAST";
        case OP_V128_DIVPS_BCAST: return "V128_DIVPS_BCAST";
        case OP_V128_ADDPD_BCAST: return "V128_ADDPD_BCAST";
        case OP_V128_SUBPD_BCAST: return "V128_SUBPD_BCAST";
        case OP_V128_MULPD_BCAST: return "V128_MULPD_BCAST";
        case OP_V128_DIVPD_BCAST: return "V128_DIVPD_BCAST";
        case OP_V256_ADDPS_BCAST: return "V256_ADDPS_BCAST";
        case OP_V256_SUBPS_BCAST: return "V256_SUBPS_BCAST";
        case OP_V256_MULPS_BCAST: return "V256_MULPS_BCAST";
        case OP_V256_DIVPS_BCAST: return "V256_DIVPS_BCAST";
        case OP_V256_ADDPD_BCAST: return "V256_ADDPD_BCAST";
        case OP_V256_SUBPD_BCAST: return "V256_SUBPD_BCAST";
        case OP_V256_MULPD_BCAST: return "V256_MULPD_BCAST";
        case OP_V256_DIVPD_BCAST: return "V256_DIVPD_BCAST";
        default: return "UNKNOWN";
    }
}

/* Check if opcode is a floating-point operation */
static inline bool ir_opcode_is_float(Opcode op) {
    switch (op) {
        case OP_FMOV_IMM:
        case OP_FLOAD:
        case OP_FSTORE:
        case OP_FADD:
        case OP_FSUB:
        case OP_FMUL:
        case OP_FDIV:
        case OP_FMOV:
        case OP_CVTSI2SD:  /* int -> float conversion */
        case OP_CVTTSD2SI: /* float -> int conversion (truncate) */
        case OP_CVTSS2SD:  /* single -> double (vector float-lane lowering) */
        case OP_CVTSD2SS:  /* double -> single (vector float-lane lowering) */
        case OP_VLOADSS:   /* scalar 4-byte load: result is a float temp (XMM pool) */
        case OP_VLOADSD:   /* scalar 8-byte load: result is a float temp (XMM pool) */
        case OP_VLOADSS_RAW: /* raw 4-byte float load (ABI boundary, XMM pool) */
        case OP_CVTTSD2SS:   /* double -> single (ABI float boundary) */
        case OP_VADDSS: case OP_VSUBSS: case OP_VMULSS: case OP_VDIVSS:
        case OP_VADDSD: case OP_VSUBSD: case OP_VMULSD: case OP_VDIVSD:
        case OP_VMOVSS: case OP_VMOVSD:
        case OP_VSTORESS: case OP_VSTORESD: case OP_VSTORESS_RAW:
        case OP_VCVT_SI2SS: case OP_VCVT_SS2SI:
        case OP_VCVT_SI2SD: case OP_VCVT_SD2SI:
        case OP_VCMPSS: case OP_VCMPSD:
            return true;
        default:
            return false;
    }
}

/* Check if opcode is a SIMD (packed vector) operation */
static inline bool ir_opcode_is_simd(Opcode op) {
    switch (op) {
        case OP_VMOV:
        case OP_VLOAD: case OP_VSTORE:
        case OP_VAND: case OP_VOR: case OP_VXOR:
        case OP_VSHUF: case OP_VANDN:
        case OP_VORPS: case OP_VSUBPS: case OP_VMULPS:
        case OP_VADDPS: case OP_VDIVPS:
        case OP_VSUBPD: case OP_VMULPD: case OP_VADDPD: case OP_VDIVPD:
        case OP_VMOVAPS: case OP_VMOVAPD:
        case OP_VANDPS: case OP_VXORPS: case OP_VSHUFPS:
        case OP_VPADDB: case OP_VPSUBB:
        case OP_VPADDW: case OP_VPSUBW: case OP_VPMULLW:
        case OP_VPADDD: case OP_VPSUBD: case OP_VPMULLD:
        case OP_V256_LOAD: case OP_V256_STORE:
        case OP_V256_ADDPS: case OP_V256_SUBPS: case OP_V256_MULPS: case OP_V256_DIVPS:
        case OP_V256_ADDPD: case OP_V256_SUBPD: case OP_V256_MULPD: case OP_V256_DIVPD:
        case OP_V256_ANDPS: case OP_V256_VORPS: case OP_V256_VXORPS: case OP_V256_ZEROUPPER:
        case OP_V256_PADDB: case OP_V256_PSUBB:
        case OP_V256_PADDW: case OP_V256_PSUBW: case OP_V256_PMULLW:
        case OP_V256_PADDD: case OP_V256_PSUBD: case OP_V256_PMULLD:
        case OP_V256_PADDQ: case OP_V256_PSUBQ:
        case OP_V256_PAND: case OP_V256_POR: case OP_V256_PXOR:
        case OP_V512_LOAD: case OP_V512_STORE:
        case OP_V512_ADDPS: case OP_V512_SUBPS: case OP_V512_MULPS: case OP_V512_DIVPS:
        case OP_V512_ADDPD: case OP_V512_SUBPD: case OP_V512_MULPD: case OP_V512_DIVPD:
        case OP_V512_ANDPS: case OP_V512_VORPS: case OP_V512_VXORPS:
        case OP_V512_MASK_LOAD: case OP_V512_MASK_STORE:
        case OP_V512_BLENDPS: case OP_V512_BLENDPD:
        case OP_V512_MASK_ADDPS: case OP_V512_MASK_SUBPS: case OP_V512_MASK_MULPS: case OP_V512_MASK_DIVPS:
        case OP_V512_MASK_ADDPD: case OP_V512_MASK_SUBPD: case OP_V512_MASK_MULPD: case OP_V512_MASK_DIVPD:
        case OP_V512_PADDD: case OP_V512_PSUBD: case OP_V512_PMULLD:
        case OP_V512_PADDQ: case OP_V512_PSUBQ: case OP_V512_PMULLQ:
        case OP_V512_PANDD: case OP_V512_PORD: case OP_V512_PXORD: case OP_V512_PANDND:
        case OP_V512_PADDB: case OP_V512_PSUBB:
        case OP_V512_PADDW: case OP_V512_PSUBW: case OP_V512_PMULLW:
        case OP_V128_MASK_ADDPS: case OP_V128_MASK_SUBPS: case OP_V128_MASK_MULPS: case OP_V128_MASK_DIVPS:
        case OP_V128_MASK_ADDPD: case OP_V128_MASK_SUBPD: case OP_V128_MASK_MULPD: case OP_V128_MASK_DIVPD:
        case OP_V256_MASK_ADDPS: case OP_V256_MASK_SUBPS: case OP_V256_MASK_MULPS: case OP_V256_MASK_DIVPS:
        case OP_V256_MASK_ADDPD: case OP_V256_MASK_SUBPD: case OP_V256_MASK_MULPD: case OP_V256_MASK_DIVPD:
        case OP_V128_MASK_PINT: case OP_V256_MASK_PINT:
        case OP_V128_BLEND: case OP_V256_BLEND:
        case OP_V128_MASK_LOAD: case OP_V256_MASK_LOAD:
        case OP_V128_MASK_STORE: case OP_V256_MASK_STORE:
        case OP_V128_ADDPS_BCAST: case OP_V128_SUBPS_BCAST: case OP_V128_MULPS_BCAST: case OP_V128_DIVPS_BCAST:
        case OP_V128_ADDPD_BCAST: case OP_V128_SUBPD_BCAST: case OP_V128_MULPD_BCAST: case OP_V128_DIVPD_BCAST:
        case OP_V256_ADDPS_BCAST: case OP_V256_SUBPS_BCAST: case OP_V256_MULPS_BCAST: case OP_V256_DIVPS_BCAST:
        case OP_V256_ADDPD_BCAST: case OP_V256_SUBPD_BCAST: case OP_V256_MULPD_BCAST: case OP_V256_DIVPD_BCAST:
        case OP_V512_PMINSD:
        case OP_V512_PMAXSD:
        case OP_V512_PMINUD:
        case OP_V512_PMAXUD:
        case OP_V512_PERMD:
        case OP_V512_PERMPS:
        case OP_V512_MINPS: case OP_V512_MAXPS: case OP_V512_MINPD: case OP_V512_MAXPD:
        case OP_V512_PMINSQ: case OP_V512_PMAXSQ: case OP_V512_PMINUQ: case OP_V512_PMAXUQ:
        case OP_V512_CONFLICTD: case OP_V512_CONFLICTQ:
        case OP_V512_PSLLVD: case OP_V512_PSRLVD: case OP_V512_PSRAVD: case OP_V512_PSLLVQ: case OP_V512_PSRLVQ: case OP_V512_PSRAVQ: case OP_V512_CVTDQ2PS: case OP_V512_CVTPS2DQ: case OP_V512_CVTTPS2DQ: case OP_V512_SQRTPS: case OP_V512_SQRTPD: case OP_V512_PABSD: case OP_V512_PABSQ:
        case OP_V512_FMADD231PH:
        case OP_V512_COMIEQSH:
        case OP_V512_COMILTSH:
        case OP_V512_COMILESH:
        case OP_V512_COMIGTSH:
        case OP_V512_COMIGESH:
        case OP_V512_COMINEQSH:
        case OP_V512_CVTSI2SH:
        case OP_V512_CVTSI642SH:
        case OP_V512_CVTSH2SI:
        case OP_V512_CVTSH2SI64:
        case OP_V512_CVTTSH2SI:
        case OP_V512_CVTTSH2SI64:
        case OP_V512_ADDSH:
        case OP_V512_SUBSH:
        case OP_V512_MULSH:
        case OP_V512_DIVSH:
        case OP_V512_MINSH:
        case OP_V512_MAXSH:
        case OP_V512_SQRTSH:
        case OP_V512_CVTSS2SH:
        case OP_V512_CVTSH2SS:
        case OP_V512_CVTSD2SH:
        case OP_V512_CVTSH2SD:
        case OP_V512_FMADD132SH:
        case OP_V512_FMSUB132SH:
        case OP_V512_FNMADD132SH:
        case OP_V512_FNMSUB132SH:
        case OP_V512_FMADDCPH:
        case OP_V512_FCMADDCPH:
        case OP_V512_MULCPH:
        case OP_V512_CMULCPH:
        case OP_V512_SQRTPH:
        case OP_V512_CVTPS2PHX:
        case OP_V512_CVTPH2PSX:
        case OP_V512_CVTW2PH:
        case OP_V512_CVTPH2W:
        case OP_V512_CVTTPH2W:
        case OP_V512_MAXPH:
        case OP_V512_MINPH:
        case OP_V512_DIVPH:
        case OP_V512_MULPH:
        case OP_V512_SUBPH:
        case OP_V512_ADDPH:
        case OP_V512_CVTNE2PS2BF16:
        case OP_V512_CVTNEPS2BF16:
        case OP_V512_DPBF16PS:
        case OP_V512_COMPRESSW:
        case OP_V512_COMPRESSB:
        case OP_V512_PERMI2B:
        case OP_V512_PERMT2B:
        case OP_V512_EXPANDW:
        case OP_V512_EXPANDB:
        case OP_V512_MULTISHIFTQB:
        case OP_V512_PERMB:
        case OP_V512_DPWSSDS:
        case OP_V512_DPWSSD:
        case OP_V512_DPBUSDS:
        case OP_V512_DPBUSD:
        case OP_V512_POPCNTQ:
        case OP_V512_POPCNTD:
        case OP_V512_EXPANDD: case OP_V512_EXPANDQ:
        case OP_V512_COMPRESSD: case OP_V512_COMPRESSQ:
        case OP_V512_GATHERDPS: case OP_V512_SCATTERDPS:
        case OP_V512_PGATHERDD: case OP_V512_PSCATTERDD:
        case OP_V512_GATHERQPD: case OP_V512_SCATTERQPD:
        case OP_V512_PGATHERQQ: case OP_V512_PSCATTERQQ:
        case OP_V512_BROADCASTSS: case OP_V512_BROADCASTSD:
        case OP_V512_ADDPS_ROUND: case OP_V512_SUBPS_ROUND: case OP_V512_MULPS_ROUND: case OP_V512_DIVPS_ROUND:
        case OP_V512_ADDPD_ROUND: case OP_V512_SUBPD_ROUND: case OP_V512_MULPD_ROUND: case OP_V512_DIVPD_ROUND:
        case OP_V512_ADDPS_BCAST: case OP_V512_SUBPS_BCAST: case OP_V512_MULPS_BCAST: case OP_V512_DIVPS_BCAST:
        case OP_V512_ADDPD_BCAST: case OP_V512_SUBPD_BCAST: case OP_V512_MULPD_BCAST: case OP_V512_DIVPD_BCAST:
        case OP_SVE_LD1: case OP_SVE_ST1: case OP_SVE_PSTORE: case OP_SVE_PLOAD:
        case OP_SVE_ADD: case OP_SVE_SUB: case OP_SVE_MUL: case OP_SVE_DIV:
        case OP_SVE_AND: case OP_SVE_ORR: case OP_SVE_EOR:
        case OP_SVE_CMP: case OP_SVE_ADDV:
        case OP_SVE_QADD: case OP_SVE_QSUB:
        case OP_RVV_VSETVLI: case OP_RVV_VLE: case OP_RVV_VSE:
        case OP_RVV_VADD: case OP_RVV_VSUB: case OP_RVV_VMUL: case OP_RVV_VDIV:
        case OP_RVV_VAND: case OP_RVV_VOR: case OP_RVV_VXOR:
        case OP_RVV_VCMP: case OP_RVV_VREDSUM:
        case OP_RVV_VMV_V_X: case OP_RVV_VFMV_V_F: case OP_RVV_VMV_X_S: case OP_RVV_VFMV_F_S:
        case OP_RVV_VLSE: case OP_RVV_VSSE: case OP_RVV_VLUXEI: case OP_RVV_VSUXEI:
        case OP_V128_HADD: case OP_V128_HMIN: case OP_V128_HMAX:
        case OP_V128_LOAD_STRIDED: case OP_V128_STORE_STRIDED:
        case OP_V128_GATHER: case OP_V128_SCATTER:
        case OP_V128_CMP: case OP_V128_SELECT:
        case OP_VMINPS: case OP_VMAXPS: case OP_VMINPD: case OP_VMAXPD:
        case OP_VPMINSD: case OP_VPMAXSD:
        case OP_RVV_VREDMIN: case OP_RVV_VREDMAX:
        case OP_SVE_SMINV: case OP_SVE_SMAXV: case OP_SVE_FMINV: case OP_SVE_FMAXV:
            return true;
        default:
            return false;
    }
}

/* True for IR ops whose x86-64 emission is exclusively EVEX-encoded
 * (the AVX-512 and AVX512VL mask/blend/broadcast families). A vector
 * temp touched only by these ops may be allocated an extended vector
 * register (xmm16-xmm31); any other op forces the low register file,
 * whose legacy SSE / VEX encodings cannot name registers above 15. */
static inline bool ir_opcode_is_evex_vec(Opcode op) {
    switch (op) {
        case OP_V128_ADDPD_BCAST: case OP_V128_ADDPS_BCAST: case OP_V128_BLEND: case OP_V128_CMP_MASK:
        case OP_V128_DIVPD_BCAST: case OP_V128_DIVPS_BCAST: case OP_V128_MASK_ADDPD: case OP_V128_MASK_ADDPS:
        case OP_V128_MASK_DIVPD: case OP_V128_MASK_DIVPS: case OP_V128_MASK_LOAD: case OP_V128_MASK_MULPD:
        case OP_V128_MASK_MULPS: case OP_V128_MASK_PINT: case OP_V128_MASK_STORE: case OP_V128_MASK_SUBPD:
        case OP_V128_MASK_SUBPS: case OP_V128_MULPD_BCAST: case OP_V128_MULPS_BCAST: case OP_V128_SUBPD_BCAST:
        case OP_V128_SUBPS_BCAST: case OP_V256_ADDPD_BCAST: case OP_V256_ADDPS_BCAST: case OP_V256_BLEND:
        case OP_V256_CMP_MASK: case OP_V256_DIVPD_BCAST: case OP_V256_DIVPS_BCAST: case OP_V256_MASK_ADDPD:
        case OP_V256_MASK_ADDPS: case OP_V256_MASK_DIVPD: case OP_V256_MASK_DIVPS: case OP_V256_MASK_LOAD:
        case OP_V256_MASK_MULPD: case OP_V256_MASK_MULPS: case OP_V256_MASK_PINT: case OP_V256_MASK_STORE:
        case OP_V256_MASK_SUBPD: case OP_V256_MASK_SUBPS: case OP_V256_MULPD_BCAST: case OP_V256_MULPS_BCAST:
        case OP_V256_SUBPD_BCAST: case OP_V256_SUBPS_BCAST: case OP_V512_ADDPD: case OP_V512_ADDPD_BCAST:
        case OP_V512_ADDPD_ROUND: case OP_V512_ADDPH: case OP_V512_ADDPS: case OP_V512_ADDPS_BCAST:
        case OP_V512_ADDPS_ROUND: case OP_V512_ADDSH: case OP_V512_ANDPS: case OP_V512_BLENDPD:
        case OP_V512_BLENDPS: case OP_V512_BROADCASTSD: case OP_V512_BROADCASTSS: case OP_V512_CMP_MASK:
        case OP_V512_CMULCPH: case OP_V512_COMIEQSH: case OP_V512_COMIGESH: case OP_V512_COMIGTSH:
        case OP_V512_COMILESH: case OP_V512_COMILTSH: case OP_V512_COMINEQSH: case OP_V512_COMPRESSB:
        case OP_V512_COMPRESSD: case OP_V512_COMPRESSQ: case OP_V512_COMPRESSW: case OP_V512_CONFLICTD:
        case OP_V512_CONFLICTQ: case OP_V512_CVTDQ2PS: case OP_V512_CVTNE2PS2BF16: case OP_V512_CVTNEPS2BF16:
        case OP_V512_CVTPH2PSX: case OP_V512_CVTPH2W: case OP_V512_CVTPS2DQ: case OP_V512_CVTPS2PHX:
        case OP_V512_CVTSD2SH: case OP_V512_CVTSH2SD: case OP_V512_CVTSH2SI: case OP_V512_CVTSH2SI64:
        case OP_V512_CVTSH2SS: case OP_V512_CVTSI2SH: case OP_V512_CVTSI642SH: case OP_V512_CVTSS2SH:
        case OP_V512_CVTTPH2W: case OP_V512_CVTTPS2DQ: case OP_V512_CVTTSH2SI: case OP_V512_CVTTSH2SI64:
        case OP_V512_CVTW2PH: case OP_V512_DIVPD: case OP_V512_DIVPD_BCAST: case OP_V512_DIVPD_ROUND:
        case OP_V512_DIVPH: case OP_V512_DIVPS: case OP_V512_DIVPS_BCAST: case OP_V512_DIVPS_ROUND:
        case OP_V512_DIVSH: case OP_V512_DPBF16PS: case OP_V512_DPBUSD: case OP_V512_DPBUSDS:
        case OP_V512_DPWSSD: case OP_V512_DPWSSDS: case OP_V512_EXPANDB: case OP_V512_EXPANDD:
        case OP_V512_EXPANDQ: case OP_V512_EXPANDW: case OP_V512_FCMADDCPH: case OP_V512_FMADD132SH:
        case OP_V512_FMADD231PH: case OP_V512_FMADDCPH: case OP_V512_FMSUB132SH: case OP_V512_FNMADD132SH:
        case OP_V512_FNMSUB132SH: case OP_V512_GATHERDPS: case OP_V512_GATHERQPD: case OP_V512_LOAD:
        case OP_V512_MASK_ADDPD: case OP_V512_MASK_ADDPS: case OP_V512_MASK_DIVPD: case OP_V512_MASK_DIVPS:
        case OP_V512_MASK_LOAD: case OP_V512_MASK_MULPD: case OP_V512_MASK_MULPS: case OP_V512_MASK_STORE:
        case OP_V512_MASK_SUBPD: case OP_V512_MASK_SUBPS: case OP_V512_MAXPD: case OP_V512_MAXPH:
        case OP_V512_MAXPS: case OP_V512_MAXSH: case OP_V512_MINPD: case OP_V512_MINPH:
        case OP_V512_MINPS: case OP_V512_MINSH: case OP_V512_MULCPH: case OP_V512_MULPD:
        case OP_V512_MULPD_BCAST: case OP_V512_MULPD_ROUND: case OP_V512_MULPH: case OP_V512_MULPS:
        case OP_V512_MULPS_BCAST: case OP_V512_MULPS_ROUND: case OP_V512_MULSH: case OP_V512_MULTISHIFTQB:
        case OP_V512_PABSD: case OP_V512_PABSQ: case OP_V512_PADDB: case OP_V512_PADDD:
        case OP_V512_PADDQ: case OP_V512_PADDW: case OP_V512_PANDD: case OP_V512_PANDND:
        case OP_V512_PERMB: case OP_V512_PERMD: case OP_V512_PERMI2B: case OP_V512_PERMT2B: case OP_V512_PERMPS:
        case OP_V512_PGATHERDD: case OP_V512_PGATHERQQ: case OP_V512_PMAXSD: case OP_V512_PMAXSQ:
        case OP_V512_PMAXUD: case OP_V512_PMAXUQ: case OP_V512_PMINSD: case OP_V512_PMINSQ:
        case OP_V512_PMINUD: case OP_V512_PMINUQ: case OP_V512_PMULLD: case OP_V512_PMULLQ:
        case OP_V512_PMULLW: case OP_V512_POPCNTD: case OP_V512_POPCNTQ: case OP_V512_PORD:
        case OP_V512_PSCATTERDD: case OP_V512_PSCATTERQQ: case OP_V512_PSLLVD: case OP_V512_PSLLVQ:
        case OP_V512_PSRAVD: case OP_V512_PSRAVQ: case OP_V512_PSRLVD: case OP_V512_PSRLVQ:
        case OP_V512_PSUBB: case OP_V512_PSUBD: case OP_V512_PSUBQ: case OP_V512_PSUBW:
        case OP_V512_PXORD: case OP_V512_SCATTERDPS: case OP_V512_SCATTERQPD: case OP_V512_SQRTPD:
        case OP_V512_SQRTPH: case OP_V512_SQRTPS: case OP_V512_SQRTSH: case OP_V512_STORE:
        case OP_V512_SUBPD: case OP_V512_SUBPD_BCAST: case OP_V512_SUBPD_ROUND: case OP_V512_SUBPH:
        case OP_V512_SUBPS: case OP_V512_SUBPS_BCAST: case OP_V512_SUBPS_ROUND: case OP_V512_SUBSH:
        case OP_V512_VORPS: case OP_V512_VXORPS:
            return true;
        default:
            return false;
    }
}

/* ------------------------------------------------------------------------
 * Declarative IR-op property flags (SOLID refactor: single source of truth).
 *
 * Opcode properties used to be classified by separate switch statements in
 * opt_dce, opt_adce, opt_loop, opt_loop_delete, opt_loop_unroll and
 * opt_mem2reg; adding an IR op meant editing every list, and missing one
 * miscompiled silently (e.g. DCE deleting the AVX-512VL mask stores at -O2).
 * Each property is now a flag bit here; passes compose the exact mask they
 * need with ir_op_has_flags().  Flag membership below is deliberately
 * fine-grained where passes historically disagreed (OP_STORE64, OP_MOV_MEM,
 * OP_OVF_TRAP, the x87 memory ops, the VL mask stores, OP_MFENCE, the
 * OP_ASM payload ops).
 * ------------------------------------------------------------------------ */
#define IR_OPF_MEM_WRITE_BASIC 0x00000001u /* STORE_BYTE/16/32/64, FSTORE, VSTORE, V256/V512_STORE, V512_MASK_STORE, VSTORESS/VSTORESD */
#define IR_OPF_X87_MEM         0x00000002u /* x87 80-bit memory ops: FLD_M64REAL, FSTP_M64REAL/M80REAL */
#define IR_OPF_VL_MASK_STORE   0x00000004u /* V128_MASK_STORE, V256_MASK_STORE */
#define IR_OPF_MEM_WRITE_EXT   0x00000008u /* VSTORESS_RAW, STORE128, strided/scatter/SVE/RVV stores */
#define IR_OPF_STORE64         0x00000010u /* OP_STORE64 */
#define IR_OPF_MOV_MEM         0x00000020u /* OP_MOV_MEM */
#define IR_OPF_KWRITE          0x00000040u /* OP_KMOVW_TO_K1 (writes opmask state) */
#define IR_OPF_MEM_READ        0x00000080u /* LOAD_BYTE/16/32, LOAD64, LOAD128, DEREF, FLOAD */
#define IR_OPF_CALL            0x00000100u /* CALL, CALL_INDIRECT, SYSCALL, CLONE */
#define IR_OPF_CALL_ARG        0x00000200u /* OP_CALL_ARG */
#define IR_OPF_ATOMIC          0x00000400u /* ATOMIC_* read-modify-write ops */
#define IR_OPF_MFENCE          0x00000800u /* OP_MFENCE */
#define IR_OPF_TRAP            0x00001000u /* TRAP, ASAN_CHECK */
#define IR_OPF_OVF_TRAP        0x00002000u /* OP_OVF_TRAP */
#define IR_OPF_SETJMP          0x00004000u /* SETJMP, LONGJMP */
#define IR_OPF_NLGOTO          0x00008000u /* NONLOCAL_GOTO */
#define IR_OPF_ASM             0x00010000u /* OP_ASM (the template) */
#define IR_OPF_ASM_PAYLOAD     0x00020000u /* OP_ASM_ARG, OP_ASM_LABEL */
#define IR_OPF_PUSH_POP        0x00040000u /* PUSH, POP */
#define IR_OPF_STACK_ALIGN     0x00080000u /* OP_STACK_ALIGN */
#define IR_OPF_PARAM_SAVE      0x00100000u /* PARAM_SAVE_INT/FP, VARIADIC_SPILL */
#define IR_OPF_PARAM_LOAD      0x00200000u /* OP_PARAM_LOAD */
#define IR_OPF_CALLEE_SAVE     0x00400000u /* CALLEE_SAVE_STORES/LOADS */
#define IR_OPF_PROLOGUE        0x00800000u /* OP_PROLOGUE */
#define IR_OPF_EPILOGUE        0x01000000u /* OP_EPILOGUE */
#define IR_OPF_VLA             0x02000000u /* OP_VLA_ALLOC */
#define IR_OPF_RET             0x04000000u /* OP_RET */
#define IR_OPF_JMP             0x08000000u /* JMP, JMP_INDIRECT, JMP_LABEL */
#define IR_OPF_CBRANCH         0x10000000u /* JE, JNE, JL, JLE, JG, JCOND */
#define IR_OPF_LABEL           0x20000000u /* OP_LABEL */
#define IR_OPF_FLAGS_WRITE     0x40000000u /* CMP, CMP_ZERO, COND_SET (set CPU flags) */
#define IR_OPF_DEAD            0x80000000u /* OP_DEAD */

/* Store groupings shared by most side-effect lists. */
#define IR_OPF_MEM_WRITE  (IR_OPF_MEM_WRITE_BASIC | IR_OPF_X87_MEM | IR_OPF_VL_MASK_STORE | IR_OPF_MEM_WRITE_EXT)

static inline uint32_t ir_op_flags(Opcode op) {
    switch (op) {
        case OP_STORE_BYTE: case OP_STORE_16: case OP_STORE_32: case OP_STORE_64:
        case OP_FSTORE:
        case OP_VSTORE: case OP_V256_STORE: case OP_V512_STORE: case OP_V512_MASK_STORE:
        case OP_VSTORESS: case OP_VSTORESD:
            return IR_OPF_MEM_WRITE_BASIC;

        /* The x87 80-bit memory ops are modeled as memory-side-effecting:
         * FLD pushes the FP stack, FSTP writes memory and pops it. */
        case OP_FLD_M64REAL: case OP_FSTP_M64REAL: case OP_FSTP_M80REAL:
            return IR_OPF_X87_MEM;

        case OP_V128_MASK_STORE: case OP_V256_MASK_STORE:
            return IR_OPF_VL_MASK_STORE;

        case OP_VSTORESS_RAW: case OP_STORE128:
        case OP_V128_STORE_STRIDED:
        case OP_V128_SCATTER:
        case OP_V512_SCATTERDPS: case OP_V512_PSCATTERDD:
        case OP_V512_SCATTERQPD: case OP_V512_PSCATTERQQ:
        case OP_SVE_ST1: case OP_SVE_PSTORE:
        case OP_RVV_VSE: case OP_RVV_VSSE: case OP_RVV_VSUXEI:
            return IR_OPF_MEM_WRITE_EXT;

        case OP_STORE64: return IR_OPF_STORE64;
        case OP_MOV_MEM: return IR_OPF_MOV_MEM;
        case OP_KMOVW_TO_K1: return IR_OPF_KWRITE;

        case OP_LOAD_BYTE: case OP_LOAD_16: case OP_LOAD_32:
        case OP_LOAD64: case OP_LOAD128: case OP_DEREF: case OP_FLOAD:
            return IR_OPF_MEM_READ;

        case OP_CALL: case OP_CALL_INDIRECT: case OP_SYSCALL: case OP_CLONE:
            return IR_OPF_CALL;
        case OP_CALL_ARG: return IR_OPF_CALL_ARG;

        case OP_ATOMIC_XADD: case OP_ATOMIC_OR: case OP_ATOMIC_AND:
        case OP_ATOMIC_XOR: case OP_ATOMIC_CMPXCHG: case OP_ATOMIC_CMPXCHG_BOOL:
        case OP_ATOMIC_XCHG:
            return IR_OPF_ATOMIC;
        case OP_MFENCE: return IR_OPF_MFENCE;

        case OP_TRAP: case OP_ASAN_CHECK: return IR_OPF_TRAP;
        case OP_OVF_TRAP: return IR_OPF_OVF_TRAP;

        case OP_SETJMP: case OP_LONGJMP: return IR_OPF_SETJMP;
        case OP_NONLOCAL_GOTO: return IR_OPF_NLGOTO;

        case OP_ASM: return IR_OPF_ASM;
        case OP_ASM_ARG: case OP_ASM_LABEL: return IR_OPF_ASM_PAYLOAD;

        case OP_PUSH: case OP_POP: return IR_OPF_PUSH_POP;
        case OP_STACK_ALIGN: return IR_OPF_STACK_ALIGN;

        case OP_PARAM_SAVE_INT: case OP_PARAM_SAVE_FP: case OP_VARIADIC_SPILL:
            return IR_OPF_PARAM_SAVE;
        case OP_PARAM_LOAD: return IR_OPF_PARAM_LOAD;
        case OP_CALLEE_SAVE_STORES: case OP_CALLEE_SAVE_LOADS:
            return IR_OPF_CALLEE_SAVE;

        case OP_PROLOGUE: return IR_OPF_PROLOGUE;
        case OP_EPILOGUE: return IR_OPF_EPILOGUE;
        case OP_VLA_ALLOC: return IR_OPF_VLA;
        case OP_RET: return IR_OPF_RET;

        case OP_JMP: case OP_JMP_INDIRECT: case OP_JMP_LABEL:
            return IR_OPF_JMP;
        case OP_JE: case OP_JNE: case OP_JL: case OP_JLE: case OP_JG: case OP_JCOND:
            return IR_OPF_CBRANCH;
        case OP_LABEL: return IR_OPF_LABEL;

        case OP_CMP: case OP_CMP_ZERO: case OP_COND_SET:
            return IR_OPF_FLAGS_WRITE;

        case OP_DEAD: return IR_OPF_DEAD;

        default: return 0;
    }
}

static inline bool ir_op_has_flags(Opcode op, uint32_t mask) {
    return (ir_op_flags(op) & mask) != 0;
}

/* Instruction structure - 32 bytes packed (Sprint 151: temp fields widened to
 * uint32_t so a function may churn beyond the 16-bit id space during
 * lowering/optimization; opt_temp_renumber compacts them back to <=65534
 * before register allocation) */
typedef struct __attribute__((packed)) {
    uint16_t op;          /* Operation code */
    uint32_t temp_dest;   /* Destination temp (TEMP_NONE if none) */
    uint32_t temp_src1;   /* Source temp 1 (TEMP_NONE if none) */
    uint32_t temp_src2;   /* Source temp 2 (TEMP_NONE if none) */
    uint8_t  cond;        /* Condition code for OP_COND_SET (0-5) */
    uint8_t  flags_out;   /* Flags output register (REG_FLAGS or 0xFF) */
    uint8_t  flags_in;    /* Flags input register (REG_FLAGS or 0xFF) */
    uint8_t  alias_group; /* Alias group for restrict pointer tracking (0 = unconstrained) */
    uint8_t  width;       /* C99 result width: 0=none, 1/2/4=sign-extend, 8+1/2/4=zero-extend */
    int16_t  imm;         /* Immediate value (-32768 to 32767) */
    int64_t  imm64;       /* 64-bit immediate value */
    uint16_t label_idx;   /* Label index for jumps (0-65535) */
    uint32_t line;        /* 1-based source line */
    uint16_t col;         /* 1-based source column */
} Instr;

/* IR Access Functions - Arena-based (per-compiler-instance) */


/* Get instruction buffer (for live range analysis) */
const Instr *ir_get_buffer(const ZeroCCCompiler *c);

/* Allocate the next function-local temp id, skipping the TEMP_NONE (0xFFFF)
 * sentinel so a churned 32-bit id space (Sprint 151) can never collide with
 * the "no temp" marker. Use this instead of c->next_temp_id++ when the id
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

/* Get instruction count */
size_t ir_get_count(const ZeroCCCompiler *c);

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
 * width marks on defining instructions, `last_expr_is_float`,
 * `last_expr_is_128`). Each temp id carries a tag recording the semantic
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
 * allocation. */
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

#define ZC_TAG_NONE   0u
#define ZC_TAG_INT(w)  ((uint8_t)(ZC_TAGCLS_INT  | ((w) << 4)))
#define ZC_TAG_UINT(w) ((uint8_t)(ZC_TAGCLS_UINT | ((w) << 4)))
#define ZC_TAG_FLOAT(w) ((uint8_t)(ZC_TAGCLS_FLOAT | ((w) << 4)))
#define ZC_TAG_INT128  ((uint8_t)(ZC_TAGCLS_INT128  | (ZC_TAGW_16 << 4)))
#define ZC_TAG_UINT128 ((uint8_t)(ZC_TAGCLS_UINT128| (ZC_TAGW_16 << 4)))
#define ZC_TAG_PTR     (uint8_t)(ZC_TAGCLS_PTR)
/* Address-form aggregate tags: the width bits carry the ELEMENT size so the
 * tag records the element width the frontend resolved (Sprint 120, slice 3 -
 * these were ZC_TAG_PTR, indistinguishable from a plain pointer, so the
 * verifier could not check the Sprint 115l complex-esz / 113 vector-lane
 * bug class). */
#define ZC_TAG_COMPLEX(w) ((uint8_t)(ZC_TAGCLS_COMPLEX| ((w) << 4)))
#define ZC_TAG_VECTOR(w)  ((uint8_t)(ZC_TAGCLS_VECTOR | ((w) << 4)))

static inline uint8_t zc_tag_class(uint8_t tag) { return (uint8_t)(tag & 0xFu); }
static inline uint8_t zc_tag_width_code(uint8_t tag) { return (uint8_t)((tag >> 4) & 0x7u); }
/* Bytes for the width code (0 = not a byte-width class). */
static inline int zc_tag_width_bytes(uint8_t tag) {
    static const int zc_tag_wb[8] = {1, 2, 4, 8, 16, 0, 0, 0};
    return zc_tag_wb[(tag >> 4) & 0x7u];
}

/* Read the tag for temp id (0 for untagged). ids >= 65535 have no tag. */
uint8_t zc_temp_tag(const ZeroCCCompiler *c, uint32_t id);
/* Stamp temp id with a tag (no-op for id >= 65535; keeps the high-water
 * mark for the -dump-ir table). */
void zc_temp_tag_set(ZeroCCCompiler *c, uint32_t id, uint8_t tag);
/* Reset the table for the next function (called from ir_reset). */
void zc_temp_tags_reset(ZeroCCCompiler *c);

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
    switch (op) {
        case OP_ADD: case OP_SUB: case OP_MUL: case OP_DIV: case OP_MOD:
        case OP_AND: case OP_OR: case OP_XOR: case OP_NOT: case OP_NEG:
        case OP_SHL: case OP_SHR: case OP_SAR:
        case OP_ADD_IMM: case OP_SUB_IMM: case OP_INC: case OP_DEC:
            return 1;
        default:
            return 0;
    }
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
        instr->op == OP_CALL_ARG || instr->op == OP_ASM ||
        instr->op == OP_ASM_ARG || instr->op == OP_ASM_LABEL) {
        return 0;
    }
    *w_out = (int)(instr->width & 7);
    *sign_out = (instr->width < 8) ? 1 : 0;
    return 1;
}

/* The tag-driven extend for an UNmarked narrow-class ALU op on a
 * tagged int/uint temp of width 1/2/4 (w==8 needs no extend). Used
 * only for the OVF-adjacent deferral (see zc_mark_extend's note). */
static inline int zc_tag_extend(const ZeroCCCompiler *c, const Instr *instr,
                                int *w_out, int *sign_out) {
    if (!instr || instr->temp_dest == TEMP_NONE || instr->width != 0) return 0;
    if (!zc_op_can_define_narrow_int(instr->op)) return 0;
    uint8_t tag = zc_temp_tag(c, instr->temp_dest);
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
    uint8_t tag = zc_temp_tag(c, instr->temp_dest);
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
    uint8_t tag = zc_temp_tag(c, instr->temp_dest);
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
    uint8_t tag = zc_temp_tag(c, temp);
    return zc_tag_width_bytes(tag) == w &&
           ((sign && zc_tag_class(tag) == ZC_TAGCLS_INT) ||
            (!sign && zc_tag_class(tag) == ZC_TAGCLS_UINT));
}

/* Insert instruction at specific index (shifts existing instructions) */
void ir_insert_at(ZeroCCCompiler *c, size_t idx, Instr instr);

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

/* Emit a call-argument pseudo-instruction (Sprint 151c). Emitted immediately
 * after OP_CALL/OP_SYSCALL/OP_CLONE, one per argument beyond the first two.
 * `is_fp`: 0=integer, 1=FP, 2=indirect callee, 3=sret. `stack_pos`: position
 * in the combined stack-arg list, or 255 for a register argument. */
static inline void ir_emit_call_arg(ZeroCCCompiler *c, uint32_t arg_temp, int is_fp, uint8_t stack_pos) {
    ir_emit(c, (Instr){.op = OP_CALL_ARG, .temp_dest= TEMP_NONE, .temp_src1 = arg_temp,
                       .temp_src2= TEMP_NONE, .cond = (uint8_t)is_fp,
                       .width = stack_pos, .imm = 0, .imm64 = 0, .label_idx = 0});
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

/* Per-call side tables (call_fp_spills & co) are filled during lowering, one
 * entry per OP_CALL in emission order, and consumed at emission by the
 * running OP_CALL index. Every OP_CALL must own exactly one entry: a helper
 * call emitted without one, or a call NOP'd out by an optimizer pass without
 * removing its entry, shifts every later call's index, so it reads another
 * call's float-argument stack slots. ir_note_helper_call appends the empty
 * entry for a helper call emitted outside the main call-lowering path
 * (runtime helpers, sanitizer/PGO calls) that has no float-argument data of
 * its own. */
void ir_note_helper_call(ZeroCCCompiler *c);

/* Remove the side-table entry owned by the OP_CALL at IR index ri, for
 * optimizer passes that NOP out (rather than replace) an OP_CALL. The entry
 * position is the count of OP_CALL instructions before ri. */
void ir_remove_call_side_entry(ZeroCCCompiler *c, int ri);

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

static inline void ir_emit_atomic_xadd(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_addr, uint32_t temp_val, int16_t width) {
    ir_emit(c, (Instr){.op = OP_ATOMIC_XADD, .temp_dest = temp_dest, .temp_src1 = temp_addr, .temp_src2 = temp_val, .imm = width, .label_idx = 0});
}

static inline void ir_emit_atomic_cmpxchg(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_addr, uint32_t temp_expected, uint32_t temp_desired, int16_t width) {
    ir_emit(c, (Instr){.op = OP_ATOMIC_CMPXCHG, .temp_dest = temp_dest, .temp_src1 = temp_addr, .temp_src2 = temp_desired, .imm = width, .imm64 = (int64_t)temp_expected, .label_idx = 0});
}

static inline void ir_emit_atomic_cmpxchg_bool(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_addr, uint32_t temp_expected, uint32_t temp_desired, int16_t width) {
    ir_emit(c, (Instr){.op = OP_ATOMIC_CMPXCHG_BOOL, .temp_dest = temp_dest, .temp_src1 = temp_addr, .temp_src2 = temp_desired, .imm = width, .imm64 = (int64_t)temp_expected, .label_idx = 0});
}

static inline void ir_emit_atomic_or(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_addr, uint32_t temp_val, int16_t width) {
    ir_emit(c, (Instr){.op = OP_ATOMIC_OR, .temp_dest = temp_dest, .temp_src1 = temp_addr, .temp_src2 = temp_val, .imm = width, .label_idx = 0});
}
static inline void ir_emit_atomic_and(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_addr, uint32_t temp_val, int16_t width) {
    ir_emit(c, (Instr){.op = OP_ATOMIC_AND, .temp_dest = temp_dest, .temp_src1 = temp_addr, .temp_src2 = temp_val, .imm = width, .label_idx = 0});
}
static inline void ir_emit_atomic_xor(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_addr, uint32_t temp_val, int16_t width) {
    ir_emit(c, (Instr){.op = OP_ATOMIC_XOR, .temp_dest = temp_dest, .temp_src1 = temp_addr, .temp_src2 = temp_val, .imm = width, .label_idx = 0});
}
static inline void ir_emit_atomic_xchg(ZeroCCCompiler *c, uint32_t temp_dest, uint32_t temp_addr, uint32_t temp_val, int16_t width) {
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
 * defined in ast_lowering_builtin_helpers.c, not inline here). */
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

#endif /* ZERO_CC_IR_H */

/* Debug: Print IR count */
