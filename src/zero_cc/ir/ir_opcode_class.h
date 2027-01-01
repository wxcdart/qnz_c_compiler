#ifndef ZERO_CC_IR_OPCODE_CLASS_H
#define ZERO_CC_IR_OPCODE_CLASS_H

/* Opcode classifiers (ir_opcode_is_float/simd/evex_vec, IR_OPF_* flags and
 * ir_op_flags). Every switch lists every Opcode and has no default:, so a
 * new opcode without a classification is a -Wswitch warning (Sprint 347).
 * Included by ir.h after ir_opcode_names.h. */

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
        case OP_NOP: case OP_MOV_IMM: case OP_MOV_MEM: case OP_MOV: case OP_MOV_REG: case OP_LEA:
        case OP_PUSH: case OP_POP: case OP_ADD_IMM: case OP_SUB_IMM: case OP_ADD: case OP_SUB:
        case OP_MUL: case OP_OVF_TRAP: case OP_DIV: case OP_MOD: case OP_NEG: case OP_INC:
        case OP_DEC: case OP_AND: case OP_OR: case OP_XOR: case OP_NOT: case OP_LNOT:
        case OP_SHL: case OP_SHR: case OP_SAR: case OP_CMP: case OP_COND_SET: case OP_X86_ROL64_IMM: case OP_X86_CMOV_GT: case OP_X86_STMXCSR: case OP_X86_DUP_F64: case OP_AARCH64_READ_FPCR: case OP_AARCH64_LD1_F64X2: case OP_AARCH64_ST1_F64X2: case OP_AARCH64_LOOP_IDIOM: case OP_JMP:
        case OP_JE: case OP_JNE: case OP_JL: case OP_JLE: case OP_JG: case OP_JCOND:
        case OP_JMP_LABEL: case OP_CALL: case OP_CALL_INDIRECT: case OP_RET: case OP_PROLOGUE: case OP_EPILOGUE:
        case OP_DEAD: case OP_PARAM_SAVE_INT: case OP_PARAM_SAVE_FP: case OP_PARAM_LOAD: case OP_VARIADIC_SPILL: case OP_LABEL:
        case OP_DEREF: case OP_LOAD_BYTE: case OP_CMP_ZERO: case OP_STACK_ALIGN: case OP_LOAD_16: case OP_LOAD_32:
        case OP_STORE_BYTE: case OP_STORE_16: case OP_STORE_32: case OP_STORE_64: case OP_VLA_ALLOC: case OP_CALLEE_SAVE_STORES:
        case OP_CALLEE_SAVE_LOADS: case OP_ATOMIC_XADD: case OP_ATOMIC_CMPXCHG: case OP_ATOMIC_CMPXCHG_BOOL: case OP_ATOMIC_XCHG: case OP_MFENCE:
        case OP_TRAP: case OP_SEMIHOSTING: case OP_SYSCALL: case OP_CLONE: case OP_CALL_ARG: case OP_CALL_FPSLOT: case OP_CALL_RANGE: case OP_VMOV:
        case OP_VLOAD: case OP_VSTORE: case OP_VAND: case OP_VOR: case OP_VXOR: case OP_VSHUF:
        case OP_VANDN: case OP_VORPS: case OP_VSUBPS: case OP_VMULPS: case OP_VADDPS: case OP_VDIVPS:
        case OP_VSUBPD: case OP_VMULPD: case OP_VADDPD: case OP_VDIVPD: case OP_VMOVAPS: case OP_VMOVAPD:
        case OP_VANDPS: case OP_VXORPS: case OP_VSHUFPS: case OP_VPADDB: case OP_VPSUBB: case OP_X86_SSE2_PAIR: case OP_X86_CRYPTO128: case OP_VPADDW:
        case OP_VPSUBW: case OP_VPMULLW: case OP_VPADDD: case OP_VPSUBD: case OP_VPMULLD: case OP_V256_LOAD:
        case OP_V256_STORE: case OP_V256_ADDPS: case OP_V256_SUBPS: case OP_V256_MULPS: case OP_V256_DIVPS: case OP_V256_ADDPD:
        case OP_V256_SUBPD: case OP_V256_MULPD: case OP_V256_DIVPD: case OP_V256_ANDPS: case OP_V256_VORPS: case OP_V256_VXORPS:
        case OP_V256_ZEROUPPER: case OP_V256_PADDB: case OP_V256_PSUBB: case OP_V256_PADDW: case OP_V256_PSUBW: case OP_V256_PMULLW:
        case OP_V256_PADDD: case OP_V256_PSUBD: case OP_V256_PMULLD: case OP_V256_PADDQ: case OP_V256_PSUBQ: case OP_V256_PAND:
        case OP_V256_POR: case OP_V256_PXOR: case OP_V512_LOAD: case OP_V512_STORE: case OP_V512_ADDPS: case OP_V512_SUBPS:
        case OP_V512_MULPS: case OP_V512_DIVPS: case OP_V512_ADDPD: case OP_V512_SUBPD: case OP_V512_MULPD: case OP_V512_DIVPD:
        case OP_V512_ANDPS: case OP_V512_VORPS: case OP_V512_VXORPS: case OP_KMOVW_TO_K1: case OP_KMOVW_FROM_K1: case OP_KMOVW_TO_K:
        case OP_KMOVW_FROM_K: case OP_KMOVW_KK: case OP_KANDW: case OP_KORW: case OP_KXORW: case OP_KNOTW:
        case OP_KORTESTW: case OP_V512_BLENDPS: case OP_V512_BLENDPD: case OP_V512_MASK_LOAD: case OP_V512_MASK_STORE: case OP_V512_MASK_ADDPS:
        case OP_V512_MASK_SUBPS: case OP_V512_MASK_MULPS: case OP_V512_MASK_DIVPS: case OP_V512_MASK_ADDPD: case OP_V512_MASK_SUBPD: case OP_V512_MASK_MULPD:
        case OP_V512_MASK_DIVPD: case OP_V512_CMP_MASK: case OP_V512_PADDD: case OP_V512_PSUBD: case OP_V512_PMULLD: case OP_V512_PADDQ:
        case OP_V512_PSUBQ: case OP_V512_PMULLQ: case OP_V512_PANDD: case OP_V512_PORD: case OP_V512_PXORD: case OP_V512_PANDND:
        case OP_V512_PADDB: case OP_V512_PSUBB: case OP_V512_PADDW: case OP_V512_PSUBW: case OP_V512_PMULLW: case OP_V512_PMINSD:
        case OP_V512_PMAXSD: case OP_V512_PMINUD: case OP_V512_PMAXUD: case OP_V512_PMAXUB: case OP_V512_PERMD: case OP_V512_PERMPS: case OP_V512_MINPS:
        case OP_V512_MAXPS: case OP_V512_MINPD: case OP_V512_MAXPD: case OP_V512_PMINSQ: case OP_V512_PMAXSQ: case OP_V512_PMINUQ:
        case OP_V512_PMAXUQ: case OP_V512_PSLLVD: case OP_V512_PSRLVD: case OP_V512_PSRAVD: case OP_V512_PSLLVQ: case OP_V512_PSRLVQ:
        case OP_V512_PSRAVQ: case OP_V512_CVTDQ2PS: case OP_V512_CVTPS2DQ: case OP_V512_CVTTPS2DQ: case OP_V512_SQRTPS: case OP_V512_SQRTPD:
        case OP_V512_PABSD: case OP_V512_PABSQ: case OP_V512_FMADD231PH: case OP_V512_COMIEQSH: case OP_V512_COMILTSH: case OP_V512_COMILESH:
        case OP_V512_COMIGTSH: case OP_V512_COMIGESH: case OP_V512_COMINEQSH: case OP_V512_CVTSI2SH: case OP_V512_CVTSI642SH: case OP_V512_CVTSH2SI:
        case OP_V512_CVTSH2SI64: case OP_V512_CVTTSH2SI: case OP_V512_CVTTSH2SI64: case OP_V512_ADDSH: case OP_V512_SUBSH: case OP_V512_MULSH:
        case OP_V512_DIVSH: case OP_V512_MINSH: case OP_V512_MAXSH: case OP_V512_SQRTSH: case OP_V512_CVTSS2SH: case OP_V512_CVTSH2SS:
        case OP_V512_CVTSD2SH: case OP_V512_CVTSH2SD: case OP_V512_FMADD132SH: case OP_V512_FMSUB132SH: case OP_V512_FNMADD132SH: case OP_V512_FNMSUB132SH:
        case OP_V512_FMADDCPH: case OP_V512_FCMADDCPH: case OP_V512_MULCPH: case OP_V512_CMULCPH: case OP_V512_SQRTPH: case OP_V512_CVTPS2PHX:
        case OP_V512_CVTPH2PSX: case OP_V512_CVTW2PH: case OP_V512_CVTPH2W: case OP_V512_CVTTPH2W: case OP_V512_MAXPH: case OP_V512_MINPH:
        case OP_V512_DIVPH: case OP_V512_MULPH: case OP_V512_SUBPH: case OP_V512_ADDPH: case OP_V512_CVTNE2PS2BF16: case OP_V512_CVTNEPS2BF16:
        case OP_V512_DPBF16PS: case OP_V512_COMPRESSW: case OP_V512_COMPRESSB: case OP_V512_PERMI2B: case OP_V512_PERMT2B: case OP_V512_EXPANDW:
        case OP_V512_EXPANDB: case OP_V512_MULTISHIFTQB: case OP_V512_PERMB: case OP_V512_DPWSSDS: case OP_V512_DPWSSD: case OP_V512_DPBUSDS:
        case OP_V512_MADD52LO: case OP_V512_DPBUSD: case OP_V512_POPCNTQ: case OP_V512_POPCNTD: case OP_V512_CONFLICTD: case OP_V512_CONFLICTQ: case OP_V512_EXPANDD:
        case OP_V512_EXPANDQ: case OP_V512_COMPRESSD: case OP_V512_COMPRESSQ: case OP_V512_GATHERDPS: case OP_V512_SCATTERDPS: case OP_V512_PGATHERDD:
        case OP_V512_PSCATTERDD: case OP_V512_GATHERQPD: case OP_V512_SCATTERQPD: case OP_V512_PGATHERQQ: case OP_V512_PSCATTERQQ: case OP_V512_BROADCASTSS:
        case OP_V512_BROADCASTSD: case OP_V512_ADDPS_ROUND: case OP_V512_SUBPS_ROUND: case OP_V512_MULPS_ROUND: case OP_V512_DIVPS_ROUND: case OP_V512_ADDPD_ROUND:
        case OP_V512_SUBPD_ROUND: case OP_V512_MULPD_ROUND: case OP_V512_DIVPD_ROUND: case OP_V512_ADDPS_BCAST: case OP_V512_SUBPS_BCAST: case OP_V512_MULPS_BCAST:
        case OP_V512_DIVPS_BCAST: case OP_V512_ADDPD_BCAST: case OP_V512_SUBPD_BCAST: case OP_V512_MULPD_BCAST: case OP_V512_DIVPD_BCAST: case OP_SVE_PTRUE:
        case OP_SVE_PFALSE: case OP_SVE_WHILELT: case OP_SVE_CNT: case OP_SVE_LD1: case OP_SVE_LD1_WIDEN: case OP_SVE_ST1: case OP_SVE_ST1_NARROW: case OP_SVE_ADD:
        case OP_SVE_SUB: case OP_SVE_MUL: case OP_SVE_DIV: case OP_SVE_AND: case OP_SVE_ORR: case OP_SVE_EOR: case OP_SVE_BIC: case OP_SVE_SEL: case OP_SVE_SHIFT: case OP_SVE_MINMAX: case OP_SVE_MLA: case OP_SVE_UNARY: case OP_SVE_MULH: case OP_SVE_REV: case OP_SVE_DUP:
        case OP_SVE_CMP: case OP_SVE_ADDV: case OP_SVE_QADD: case OP_SVE_QSUB: case OP_RVV_VSETVLI: case OP_RVV_VLE: case OP_RVV_VLE_WIDEN:
        case OP_RVV_VSE: case OP_RVV_VSE_NARROW: case OP_RVV_VADD: case OP_RVV_VSUB: case OP_RVV_VMUL: case OP_RVV_VDIV: case OP_RVV_VREM: case OP_RVV_VAND:
        case OP_RVV_VOR: case OP_RVV_VXOR: case OP_RVV_VCMP: case OP_RVV_VREDSUM: case OP_RVV_VMV_V_X: case OP_RVV_VFMV_V_F:
        case OP_RVV_VMV_X_S: case OP_RVV_VFMV_F_S: case OP_RVV_VLSE: case OP_RVV_VSSE: case OP_RVV_VLUXEI: case OP_RVV_VSUXEI:
        case OP_LEA_RIP: case OP_MOV_GLOBAL: case OP_SEXT8: case OP_SEXT16: case OP_SEXT32: case OP_ZEXT8:
        case OP_ZEXT16: case OP_ZEXT32: case OP_ATOMIC_OR: case OP_ATOMIC_AND: case OP_ATOMIC_XOR: case OP_TLS_LEA:
        case OP_JMP_INDIRECT: case OP_LEA_LABEL: case OP_SETJMP: case OP_LONGJMP: case OP_NONLOCAL_GOTO: case OP_ADD128:
        case OP_SUB128: case OP_MUL128: case OP_AND128: case OP_OR128: case OP_XOR128: case OP_NOT128:
        case OP_NEG128: case OP_SHL128: case OP_SHR128: case OP_SAR128: case OP_CMP128: case OP_MOV128:
        case OP_LOAD128: case OP_VOLATILE_LOAD128: case OP_STORE128: case OP_ZEXT64_128: case OP_SEXT64_128: case OP_TRUNC128_64: case OP_MOV128_IMM:
        case OP_LO128: case OP_HI128: case OP_MK128: case OP_ADD64: case OP_SUB64: case OP_MUL64:
        case OP_AND64: case OP_OR64: case OP_XOR64: case OP_NOT64: case OP_NEG64: case OP_SHL64:
        case OP_SHR64: case OP_SAR64: case OP_CMP64: case OP_MOV64: case OP_LOAD64: case OP_STORE64:
        case OP_ZEXT32_64: case OP_SEXT32_64: case OP_TRUNC64_32: case OP_HI64: case OP_MK64: case OP_MOV64_IMM:
        case OP_DIV64: case OP_MOD64: case OP_UDIV64: case OP_UMOD64: case OP_ASM: case OP_ASM_ARG:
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
            return false;
        case OP__COUNT: break;
    }
    return false;
}

/* Check if opcode is a SIMD (packed vector) operation */
static inline bool ir_opcode_is_simd(Opcode op) {
    switch (op) {
        case OP_X86_DUP_F64: case OP_AARCH64_LD1_F64X2: case OP_AARCH64_ST1_F64X2: case OP_VMOV:
        case OP_VLOAD: case OP_VSTORE:
        case OP_VAND: case OP_VOR: case OP_VXOR:
        case OP_VSHUF: case OP_VANDN:
        case OP_VORPS: case OP_VSUBPS: case OP_VMULPS:
        case OP_VADDPS: case OP_VDIVPS:
        case OP_VSUBPD: case OP_VMULPD: case OP_VADDPD: case OP_VDIVPD:
        case OP_VMOVAPS: case OP_VMOVAPD:
        case OP_VANDPS: case OP_VXORPS: case OP_VSHUFPS:
        case OP_VPADDB: case OP_VPSUBB: case OP_X86_SSE2_PAIR: case OP_X86_CRYPTO128:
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
        case OP_V512_PMAXUB:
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
        case OP_V512_MADD52LO: case OP_V512_DPBUSD:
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
        case OP_SVE_LD1: case OP_SVE_LD1_WIDEN: case OP_SVE_ST1: case OP_SVE_ST1_NARROW: case OP_SVE_PSTORE: case OP_SVE_PLOAD:
        case OP_SVE_ADD: case OP_SVE_SUB: case OP_SVE_MUL: case OP_SVE_DIV:
        case OP_SVE_AND: case OP_SVE_ORR: case OP_SVE_EOR: case OP_SVE_BIC: case OP_SVE_SEL: case OP_SVE_SHIFT: case OP_SVE_MINMAX: case OP_SVE_MLA: case OP_SVE_UNARY: case OP_SVE_MULH: case OP_SVE_REV: case OP_SVE_DUP:
        case OP_SVE_CMP: case OP_SVE_ADDV:
        case OP_SVE_QADD: case OP_SVE_QSUB:
        case OP_RVV_VSETVLI: case OP_RVV_VLE: case OP_RVV_VLE_WIDEN: case OP_RVV_VSE: case OP_RVV_VSE_NARROW:
        case OP_RVV_VADD: case OP_RVV_VSUB: case OP_RVV_VMUL: case OP_RVV_VDIV: case OP_RVV_VREM:
        case OP_RVV_VAND: case OP_RVV_VOR: case OP_RVV_VXOR:
        case OP_RVV_VCMP: case OP_RVV_VREDSUM:
        case OP_RVV_VMV_V_X: case OP_RVV_VFMV_V_F: case OP_RVV_VMV_X_S: case OP_RVV_VFMV_F_S:
        case OP_RVV_VLSE: case OP_RVV_VSSE: case OP_RVV_VLUXEI: case OP_RVV_VSUXEI:
        case OP_V128_HADD: case OP_V128_HMIN: case OP_V128_HMAX:
        case OP_V128_LOAD_STRIDED: case OP_V128_LOAD_WIDEN: case OP_V128_MULHI: case OP_V128_SHR_IMM: case OP_V128_STORE_STRIDED: case OP_V128_STORE_NARROW:
        case OP_V128_GATHER: case OP_V128_SCATTER:
        case OP_V128_CMP: case OP_V128_SELECT:
        case OP_VMINPS: case OP_VMAXPS: case OP_VMINPD: case OP_VMAXPD:
        case OP_VPMINSD: case OP_VPMAXSD:
        case OP_RVV_VREDMIN: case OP_RVV_VREDMAX:
        case OP_SVE_SMINV: case OP_SVE_SMAXV: case OP_SVE_UMAXV: case OP_SVE_UMINV: case OP_SVE_FMINV: case OP_SVE_FMAXV:
            return true;
        case OP_NOP: case OP_MOV_IMM: case OP_MOV_MEM: case OP_MOV: case OP_MOV_REG: case OP_LEA:
        case OP_PUSH: case OP_POP: case OP_ADD_IMM: case OP_SUB_IMM: case OP_ADD: case OP_SUB:
        case OP_MUL: case OP_OVF_TRAP: case OP_DIV: case OP_MOD: case OP_NEG: case OP_INC:
        case OP_DEC: case OP_AND: case OP_OR: case OP_XOR: case OP_NOT: case OP_LNOT:
        case OP_SHL: case OP_SHR: case OP_SAR: case OP_CMP: case OP_COND_SET: case OP_X86_ROL64_IMM: case OP_X86_CMOV_GT: case OP_X86_STMXCSR: case OP_AARCH64_READ_FPCR: case OP_AARCH64_LOOP_IDIOM: case OP_JMP:
        case OP_JE: case OP_JNE: case OP_JL: case OP_JLE: case OP_JG: case OP_JCOND:
        case OP_JMP_LABEL: case OP_CALL: case OP_CALL_INDIRECT: case OP_RET: case OP_PROLOGUE: case OP_EPILOGUE:
        case OP_DEAD: case OP_PARAM_SAVE_INT: case OP_PARAM_SAVE_FP: case OP_PARAM_LOAD: case OP_VARIADIC_SPILL: case OP_LABEL:
        case OP_DEREF: case OP_LOAD_BYTE: case OP_CMP_ZERO: case OP_STACK_ALIGN: case OP_CVTTSD2SI: case OP_CVTSI2SD:
        case OP_LOAD_16: case OP_LOAD_32: case OP_STORE_BYTE: case OP_STORE_16: case OP_STORE_32: case OP_STORE_64:
        case OP_VLA_ALLOC: case OP_CALLEE_SAVE_STORES: case OP_CALLEE_SAVE_LOADS: case OP_ATOMIC_XADD: case OP_ATOMIC_CMPXCHG: case OP_ATOMIC_CMPXCHG_BOOL:
        case OP_ATOMIC_XCHG: case OP_MFENCE: case OP_TRAP: case OP_SEMIHOSTING: case OP_SYSCALL: case OP_CLONE:
        case OP_CALL_ARG: case OP_CALL_FPSLOT: case OP_CALL_RANGE: case OP_VADDSS: case OP_VSUBSS: case OP_VMULSS: case OP_VDIVSS: case OP_VADDSD:
        case OP_VSUBSD: case OP_VMULSD: case OP_VDIVSD: case OP_VMOVSS: case OP_VMOVSD: case OP_VLOADSS:
        case OP_VLOADSD: case OP_VSTORESS: case OP_VSTORESD: case OP_VCVT_SI2SS: case OP_VCVT_SS2SI: case OP_VCVT_SI2SD:
        case OP_VCVT_SD2SI: case OP_VCMPSS: case OP_VCMPSD: case OP_KMOVW_TO_K1: case OP_KMOVW_FROM_K1: case OP_KMOVW_TO_K:
        case OP_KMOVW_FROM_K: case OP_KMOVW_KK: case OP_KANDW: case OP_KORW: case OP_KXORW: case OP_KNOTW:
        case OP_KORTESTW: case OP_V512_CMP_MASK: case OP_SVE_PTRUE: case OP_SVE_PFALSE: case OP_SVE_WHILELT: case OP_SVE_CNT:
        case OP_FMOV_IMM: case OP_FLOAD: case OP_FSTORE: case OP_FADD: case OP_FSUB: case OP_FMUL:
        case OP_FDIV: case OP_FMOV: case OP_LEA_RIP: case OP_MOV_GLOBAL: case OP_SEXT8: case OP_SEXT16:
        case OP_SEXT32: case OP_ZEXT8: case OP_ZEXT16: case OP_ZEXT32: case OP_ATOMIC_OR: case OP_ATOMIC_AND:
        case OP_ATOMIC_XOR: case OP_TLS_LEA: case OP_CVTSS2SD: case OP_CVTSD2SS: case OP_JMP_INDIRECT: case OP_LEA_LABEL:
        case OP_SETJMP: case OP_LONGJMP: case OP_NONLOCAL_GOTO: case OP_ADD128: case OP_SUB128: case OP_MUL128:
        case OP_AND128: case OP_OR128: case OP_XOR128: case OP_NOT128: case OP_NEG128: case OP_SHL128:
        case OP_SHR128: case OP_SAR128: case OP_CMP128: case OP_MOV128: case OP_LOAD128: case OP_VOLATILE_LOAD128: case OP_STORE128:
        case OP_ZEXT64_128: case OP_SEXT64_128: case OP_TRUNC128_64: case OP_MOV128_IMM: case OP_LO128: case OP_HI128:
        case OP_MK128: case OP_ADD64: case OP_SUB64: case OP_MUL64: case OP_AND64: case OP_OR64:
        case OP_XOR64: case OP_NOT64: case OP_NEG64: case OP_SHL64: case OP_SHR64: case OP_SAR64:
        case OP_CMP64: case OP_MOV64: case OP_LOAD64: case OP_STORE64: case OP_ZEXT32_64: case OP_SEXT32_64:
        case OP_TRUNC64_32: case OP_HI64: case OP_MK64: case OP_MOV64_IMM: case OP_DIV64: case OP_MOD64:
        case OP_UDIV64: case OP_UMOD64: case OP_VLOADSS_RAW: case OP_VSTORESS_RAW: case OP_CVTTSD2SS: case OP_ASM:
        case OP_ASM_ARG: case OP_ASM_LABEL: case OP_ASAN_CHECK: case OP_V128_CMP_MASK: case OP_V256_CMP_MASK: case OP_FLD_M64REAL: case OP_FLD_M80REAL:
        case OP_FSTP_M64REAL: case OP_FSTP_M80REAL: case OP_FSTP_M32REAL: case OP_X87_BIN_POP: case OP_X87_CMP_POP2:
            return false;
        case OP__COUNT: break;
    }
    return false;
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
        case OP_V512_DIVSH: case OP_V512_DPBF16PS: case OP_V512_MADD52LO: case OP_V512_DPBUSD: case OP_V512_DPBUSDS:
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
        case OP_V512_PMAXUD: case OP_V512_PMAXUB: case OP_V512_PMAXUQ: case OP_V512_PMINSD: case OP_V512_PMINSQ:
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
        case OP_NOP: case OP_MOV_IMM: case OP_MOV_MEM: case OP_MOV: case OP_MOV_REG: case OP_LEA:
        case OP_PUSH: case OP_POP: case OP_ADD_IMM: case OP_SUB_IMM: case OP_ADD: case OP_SUB:
        case OP_MUL: case OP_OVF_TRAP: case OP_DIV: case OP_MOD: case OP_NEG: case OP_INC:
        case OP_DEC: case OP_AND: case OP_OR: case OP_XOR: case OP_NOT: case OP_LNOT:
        case OP_SHL: case OP_SHR: case OP_SAR: case OP_CMP: case OP_COND_SET: case OP_X86_ROL64_IMM: case OP_X86_CMOV_GT: case OP_X86_STMXCSR: case OP_X86_DUP_F64: case OP_AARCH64_READ_FPCR: case OP_AARCH64_LD1_F64X2: case OP_AARCH64_ST1_F64X2: case OP_AARCH64_LOOP_IDIOM: case OP_JMP:
        case OP_JE: case OP_JNE: case OP_JL: case OP_JLE: case OP_JG: case OP_JCOND:
        case OP_JMP_LABEL: case OP_CALL: case OP_CALL_INDIRECT: case OP_RET: case OP_PROLOGUE: case OP_EPILOGUE:
        case OP_DEAD: case OP_PARAM_SAVE_INT: case OP_PARAM_SAVE_FP: case OP_PARAM_LOAD: case OP_VARIADIC_SPILL: case OP_LABEL:
        case OP_DEREF: case OP_LOAD_BYTE: case OP_CMP_ZERO: case OP_STACK_ALIGN: case OP_CVTTSD2SI: case OP_CVTSI2SD:
        case OP_LOAD_16: case OP_LOAD_32: case OP_STORE_BYTE: case OP_STORE_16: case OP_STORE_32: case OP_STORE_64:
        case OP_VLA_ALLOC: case OP_CALLEE_SAVE_STORES: case OP_CALLEE_SAVE_LOADS: case OP_ATOMIC_XADD: case OP_ATOMIC_CMPXCHG: case OP_ATOMIC_CMPXCHG_BOOL:
        case OP_ATOMIC_XCHG: case OP_MFENCE: case OP_TRAP: case OP_SEMIHOSTING: case OP_SYSCALL: case OP_CLONE:
        case OP_CALL_ARG: case OP_CALL_FPSLOT: case OP_CALL_RANGE: case OP_VADDSS: case OP_VSUBSS: case OP_VMULSS: case OP_VDIVSS: case OP_VADDSD:
        case OP_VSUBSD: case OP_VMULSD: case OP_VDIVSD: case OP_VMOV: case OP_VMOVSS: case OP_VMOVSD:
        case OP_VLOAD: case OP_VSTORE: case OP_VLOADSS: case OP_VLOADSD: case OP_VSTORESS: case OP_VSTORESD:
        case OP_VCVT_SI2SS: case OP_VCVT_SS2SI: case OP_VCVT_SI2SD: case OP_VCVT_SD2SI: case OP_VCMPSS: case OP_VCMPSD:
        case OP_VAND: case OP_VOR: case OP_VXOR: case OP_VSHUF: case OP_VANDN: case OP_VORPS:
        case OP_VSUBPS: case OP_VMULPS: case OP_VADDPS: case OP_VDIVPS: case OP_VSUBPD: case OP_VMULPD:
        case OP_VADDPD: case OP_VDIVPD: case OP_VMOVAPS: case OP_VMOVAPD: case OP_VANDPS: case OP_VXORPS:
        case OP_VSHUFPS: case OP_VPADDB: case OP_VPSUBB: case OP_X86_SSE2_PAIR: case OP_X86_CRYPTO128: case OP_VPADDW: case OP_VPSUBW: case OP_VPMULLW:
        case OP_VPADDD: case OP_VPSUBD: case OP_VPMULLD: case OP_V256_LOAD: case OP_V256_STORE: case OP_V256_ADDPS:
        case OP_V256_SUBPS: case OP_V256_MULPS: case OP_V256_DIVPS: case OP_V256_ADDPD: case OP_V256_SUBPD: case OP_V256_MULPD:
        case OP_V256_DIVPD: case OP_V256_ANDPS: case OP_V256_VORPS: case OP_V256_VXORPS: case OP_V256_ZEROUPPER: case OP_V256_PADDB:
        case OP_V256_PSUBB: case OP_V256_PADDW: case OP_V256_PSUBW: case OP_V256_PMULLW: case OP_V256_PADDD: case OP_V256_PSUBD:
        case OP_V256_PMULLD: case OP_V256_PADDQ: case OP_V256_PSUBQ: case OP_V256_PAND: case OP_V256_POR: case OP_V256_PXOR:
        case OP_KMOVW_TO_K1: case OP_KMOVW_FROM_K1: case OP_KMOVW_TO_K: case OP_KMOVW_FROM_K: case OP_KMOVW_KK: case OP_KANDW:
        case OP_KORW: case OP_KXORW: case OP_KNOTW: case OP_KORTESTW: case OP_SVE_PTRUE: case OP_SVE_PFALSE:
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
        case OP_ASAN_CHECK: case OP_FLD_M64REAL: case OP_FLD_M80REAL: case OP_FSTP_M64REAL: case OP_FSTP_M80REAL: case OP_FSTP_M32REAL: case OP_X87_BIN_POP: case OP_X87_CMP_POP2:
            return false;
        case OP__COUNT: break;
    }
    return false;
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
#define IR_OPF_KWRITE          0x00000040u /* state writes: OP_KMOVW_TO_K1, OP_RVV_VSETVLI (vtype/vl), SVE P registers */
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
        case OP_FLD_M64REAL: case OP_FLD_M80REAL: case OP_FSTP_M64REAL: case OP_FSTP_M80REAL: case OP_FSTP_M32REAL: case OP_X87_BIN_POP:
            return IR_OPF_X87_MEM;
        case OP_X87_CMP_POP2:
            return IR_OPF_X87_MEM | IR_OPF_FLAGS_WRITE;
        case OP_VOLATILE_LOAD128:
            return IR_OPF_MEM_READ | IR_OPF_MEM_WRITE_EXT; /* observable, cannot be reordered */

        case OP_V128_MASK_STORE: case OP_V256_MASK_STORE:
            return IR_OPF_VL_MASK_STORE;

        case OP_VSTORESS_RAW: case OP_STORE128:
        case OP_V128_STORE_STRIDED: case OP_V128_STORE_NARROW:
        case OP_V128_SCATTER:
        case OP_V512_SCATTERDPS: case OP_V512_PSCATTERDD:
        case OP_V512_SCATTERQPD: case OP_V512_PSCATTERQQ:
        case OP_SVE_ST1: case OP_SVE_ST1_NARROW: case OP_SVE_PSTORE:
        case OP_RVV_VSE: case OP_RVV_VSE_NARROW: case OP_RVV_VSSE: case OP_RVV_VSUXEI:
            return IR_OPF_MEM_WRITE_EXT;

        case OP_STORE64: return IR_OPF_STORE64;
        case OP_MOV_MEM: return IR_OPF_MOV_MEM;
        case OP_KMOVW_TO_K1: case OP_RVV_VSETVLI:
        /* These write an SVE P register that no temp records; without the
         * flag ADCE deleted them and consumers read a stale predicate. */
        case OP_SVE_PTRUE: case OP_SVE_PFALSE: case OP_SVE_WHILELT:
        case OP_SVE_PLOAD: case OP_SVE_CMP:
        /* Same for x86 opmask registers: the k register is named by the
         * instruction, not by a temp. */
        case OP_KMOVW_TO_K: case OP_KMOVW_KK: case OP_KANDW: case OP_KORW:
        case OP_KXORW: case OP_KNOTW:
            return IR_OPF_KWRITE;

        case OP_LOAD_BYTE: case OP_LOAD_16: case OP_LOAD_32:
        case OP_LOAD64: case OP_LOAD128: case OP_DEREF: case OP_FLOAD:
            return IR_OPF_MEM_READ;

        case OP_CALL: case OP_CALL_INDIRECT: case OP_SYSCALL: case OP_CLONE:
            return IR_OPF_CALL;
        case OP_CALL_ARG: case OP_CALL_FPSLOT: case OP_CALL_RANGE: return IR_OPF_CALL_ARG;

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

        case OP_X86_ROL64_IMM: return 0;
        case OP_X86_CMOV_GT: return 0; /* Reads flags via Instr.flags_in; pure GPR select. */
        case OP_X86_STMXCSR: return IR_OPF_MEM_WRITE_EXT;
        case OP_X86_DUP_F64: return 0;
        case OP_AARCH64_READ_FPCR: return 0;
        case OP_AARCH64_LD1_F64X2: return IR_OPF_MEM_READ;
        case OP_AARCH64_ST1_F64X2: return IR_OPF_MEM_WRITE_EXT;
        case OP_AARCH64_LOOP_IDIOM: return IR_OPF_MEM_READ | IR_OPF_MEM_WRITE_EXT;
        case OP_DEAD: return IR_OPF_DEAD;


        case OP_NOP: case OP_MOV_IMM: case OP_MOV: case OP_MOV_REG: case OP_LEA: case OP_ADD_IMM:

        case OP_SUB_IMM: case OP_ADD: case OP_SUB: case OP_MUL: case OP_DIV: case OP_MOD:

        case OP_NEG: case OP_INC: case OP_DEC: case OP_AND: case OP_OR: case OP_XOR:

        case OP_NOT: case OP_LNOT: case OP_SHL: case OP_SHR: case OP_SAR: case OP_CVTTSD2SI:

        case OP_CVTSI2SD: case OP_SEMIHOSTING: case OP_VADDSS: case OP_VSUBSS: case OP_VMULSS: case OP_VDIVSS:

        case OP_VADDSD: case OP_VSUBSD: case OP_VMULSD: case OP_VDIVSD: case OP_VMOV: case OP_VMOVSS:

        case OP_VMOVSD: case OP_VLOAD: case OP_VLOADSS: case OP_VLOADSD: case OP_VCVT_SI2SS: case OP_VCVT_SS2SI:

        case OP_VCVT_SI2SD: case OP_VCVT_SD2SI: case OP_VCMPSS: case OP_VCMPSD: case OP_VAND: case OP_VOR:

        case OP_VXOR: case OP_VSHUF: case OP_VANDN: case OP_VORPS: case OP_VSUBPS: case OP_VMULPS:

        case OP_VADDPS: case OP_VDIVPS: case OP_VSUBPD: case OP_VMULPD: case OP_VADDPD: case OP_VDIVPD:

        case OP_VMOVAPS: case OP_VMOVAPD: case OP_VANDPS: case OP_VXORPS: case OP_VSHUFPS: case OP_VPADDB:

        case OP_VPSUBB: case OP_X86_SSE2_PAIR: case OP_X86_CRYPTO128: case OP_VPADDW: case OP_VPSUBW: case OP_VPMULLW: case OP_VPADDD: case OP_VPSUBD:

        case OP_VPMULLD: case OP_V256_LOAD: case OP_V256_ADDPS: case OP_V256_SUBPS: case OP_V256_MULPS: case OP_V256_DIVPS:

        case OP_V256_ADDPD: case OP_V256_SUBPD: case OP_V256_MULPD: case OP_V256_DIVPD: case OP_V256_ANDPS: case OP_V256_VORPS:

        case OP_V256_VXORPS: case OP_V256_ZEROUPPER: case OP_V256_PADDB: case OP_V256_PSUBB: case OP_V256_PADDW: case OP_V256_PSUBW:

        case OP_V256_PMULLW: case OP_V256_PADDD: case OP_V256_PSUBD: case OP_V256_PMULLD: case OP_V256_PADDQ: case OP_V256_PSUBQ:

        case OP_V256_PAND: case OP_V256_POR: case OP_V256_PXOR: case OP_V512_LOAD: case OP_V512_ADDPS: case OP_V512_SUBPS:

        case OP_V512_MULPS: case OP_V512_DIVPS: case OP_V512_ADDPD: case OP_V512_SUBPD: case OP_V512_MULPD: case OP_V512_DIVPD:

        case OP_V512_ANDPS: case OP_V512_VORPS: case OP_V512_VXORPS: case OP_KMOVW_FROM_K1: case OP_KMOVW_FROM_K:

        case OP_KORTESTW:

        case OP_V512_BLENDPS: case OP_V512_BLENDPD: case OP_V512_MASK_LOAD: case OP_V512_MASK_ADDPS: case OP_V512_MASK_SUBPS: case OP_V512_MASK_MULPS:

        case OP_V512_MASK_DIVPS: case OP_V512_MASK_ADDPD: case OP_V512_MASK_SUBPD: case OP_V512_MASK_MULPD: case OP_V512_MASK_DIVPD: case OP_V512_CMP_MASK:

        case OP_V512_PADDD: case OP_V512_PSUBD: case OP_V512_PMULLD: case OP_V512_PADDQ: case OP_V512_PSUBQ: case OP_V512_PMULLQ:

        case OP_V512_PANDD: case OP_V512_PORD: case OP_V512_PXORD: case OP_V512_PANDND: case OP_V512_PADDB: case OP_V512_PSUBB:

        case OP_V512_PADDW: case OP_V512_PSUBW: case OP_V512_PMULLW: case OP_V512_PMINSD: case OP_V512_PMAXSD: case OP_V512_PMINUD:

        case OP_V512_PMAXUD: case OP_V512_PMAXUB: case OP_V512_PERMD: case OP_V512_PERMPS: case OP_V512_MINPS: case OP_V512_MAXPS: case OP_V512_MINPD:

        case OP_V512_MAXPD: case OP_V512_PMINSQ: case OP_V512_PMAXSQ: case OP_V512_PMINUQ: case OP_V512_PMAXUQ: case OP_V512_PSLLVD:

        case OP_V512_PSRLVD: case OP_V512_PSRAVD: case OP_V512_PSLLVQ: case OP_V512_PSRLVQ: case OP_V512_PSRAVQ: case OP_V512_CVTDQ2PS:

        case OP_V512_CVTPS2DQ: case OP_V512_CVTTPS2DQ: case OP_V512_SQRTPS: case OP_V512_SQRTPD: case OP_V512_PABSD: case OP_V512_PABSQ:

        case OP_V512_FMADD231PH: case OP_V512_COMIEQSH: case OP_V512_COMILTSH: case OP_V512_COMILESH: case OP_V512_COMIGTSH: case OP_V512_COMIGESH:

        case OP_V512_COMINEQSH: case OP_V512_CVTSI2SH: case OP_V512_CVTSI642SH: case OP_V512_CVTSH2SI: case OP_V512_CVTSH2SI64: case OP_V512_CVTTSH2SI:

        case OP_V512_CVTTSH2SI64: case OP_V512_ADDSH: case OP_V512_SUBSH: case OP_V512_MULSH: case OP_V512_DIVSH: case OP_V512_MINSH:

        case OP_V512_MAXSH: case OP_V512_SQRTSH: case OP_V512_CVTSS2SH: case OP_V512_CVTSH2SS: case OP_V512_CVTSD2SH: case OP_V512_CVTSH2SD:

        case OP_V512_FMADD132SH: case OP_V512_FMSUB132SH: case OP_V512_FNMADD132SH: case OP_V512_FNMSUB132SH: case OP_V512_FMADDCPH: case OP_V512_FCMADDCPH:

        case OP_V512_MULCPH: case OP_V512_CMULCPH: case OP_V512_SQRTPH: case OP_V512_CVTPS2PHX: case OP_V512_CVTPH2PSX: case OP_V512_CVTW2PH:

        case OP_V512_CVTPH2W: case OP_V512_CVTTPH2W: case OP_V512_MAXPH: case OP_V512_MINPH: case OP_V512_DIVPH: case OP_V512_MULPH:

        case OP_V512_SUBPH: case OP_V512_ADDPH: case OP_V512_CVTNE2PS2BF16: case OP_V512_CVTNEPS2BF16: case OP_V512_DPBF16PS: case OP_V512_COMPRESSW:

        case OP_V512_COMPRESSB: case OP_V512_PERMI2B: case OP_V512_PERMT2B: case OP_V512_EXPANDW: case OP_V512_EXPANDB: case OP_V512_MULTISHIFTQB:

        case OP_V512_PERMB: case OP_V512_DPWSSDS: case OP_V512_DPWSSD: case OP_V512_DPBUSDS: case OP_V512_MADD52LO: case OP_V512_DPBUSD: case OP_V512_POPCNTQ:

        case OP_V512_POPCNTD: case OP_V512_CONFLICTD: case OP_V512_CONFLICTQ: case OP_V512_EXPANDD: case OP_V512_EXPANDQ: case OP_V512_COMPRESSD:

        case OP_V512_COMPRESSQ: case OP_V512_GATHERDPS: case OP_V512_PGATHERDD: case OP_V512_GATHERQPD: case OP_V512_PGATHERQQ: case OP_V512_BROADCASTSS:

        case OP_V512_BROADCASTSD: case OP_V512_ADDPS_ROUND: case OP_V512_SUBPS_ROUND: case OP_V512_MULPS_ROUND: case OP_V512_DIVPS_ROUND: case OP_V512_ADDPD_ROUND:

        case OP_V512_SUBPD_ROUND: case OP_V512_MULPD_ROUND: case OP_V512_DIVPD_ROUND: case OP_V512_ADDPS_BCAST: case OP_V512_SUBPS_BCAST: case OP_V512_MULPS_BCAST:

        case OP_V512_DIVPS_BCAST: case OP_V512_ADDPD_BCAST: case OP_V512_SUBPD_BCAST: case OP_V512_MULPD_BCAST: case OP_V512_DIVPD_BCAST:

        case OP_SVE_CNT: case OP_SVE_LD1: case OP_SVE_LD1_WIDEN: case OP_SVE_ADD: case OP_SVE_SUB:

        case OP_SVE_MUL: case OP_SVE_DIV: case OP_SVE_AND: case OP_SVE_ORR: case OP_SVE_EOR: case OP_SVE_BIC: case OP_SVE_SEL: case OP_SVE_SHIFT: case OP_SVE_MINMAX: case OP_SVE_MLA: case OP_SVE_UNARY: case OP_SVE_MULH: case OP_SVE_REV: case OP_SVE_DUP:

        case OP_SVE_ADDV: case OP_SVE_QADD: case OP_SVE_QSUB: case OP_RVV_VLE: case OP_RVV_VLE_WIDEN: case OP_RVV_VADD:

        case OP_RVV_VSUB: case OP_RVV_VMUL: case OP_RVV_VDIV: case OP_RVV_VREM: case OP_RVV_VAND: case OP_RVV_VOR: case OP_RVV_VXOR:

        case OP_RVV_VCMP: case OP_RVV_VREDSUM: case OP_RVV_VMV_V_X: case OP_RVV_VFMV_V_F: case OP_RVV_VMV_X_S: case OP_RVV_VFMV_F_S:

        case OP_RVV_VLSE: case OP_RVV_VLUXEI: case OP_FMOV_IMM: case OP_FADD: case OP_FSUB: case OP_FMUL:

        case OP_FDIV: case OP_FMOV: case OP_LEA_RIP: case OP_MOV_GLOBAL: case OP_SEXT8: case OP_SEXT16:

        case OP_SEXT32: case OP_ZEXT8: case OP_ZEXT16: case OP_ZEXT32: case OP_TLS_LEA: case OP_CVTSS2SD:

        case OP_CVTSD2SS: case OP_LEA_LABEL: case OP_ADD128: case OP_SUB128: case OP_MUL128: case OP_AND128:

        case OP_OR128: case OP_XOR128: case OP_NOT128: case OP_NEG128: case OP_SHL128: case OP_SHR128:

        case OP_SAR128: case OP_CMP128: case OP_MOV128: case OP_ZEXT64_128: case OP_SEXT64_128: case OP_TRUNC128_64:

        case OP_MOV128_IMM: case OP_LO128: case OP_HI128: case OP_MK128: case OP_ADD64: case OP_SUB64:

        case OP_MUL64: case OP_AND64: case OP_OR64: case OP_XOR64: case OP_NOT64: case OP_NEG64:

        case OP_SHL64: case OP_SHR64: case OP_SAR64: case OP_CMP64: case OP_MOV64: case OP_ZEXT32_64:

        case OP_SEXT32_64: case OP_TRUNC64_32: case OP_HI64: case OP_MK64: case OP_MOV64_IMM: case OP_DIV64:

        case OP_MOD64: case OP_UDIV64: case OP_UMOD64: case OP_VLOADSS_RAW: case OP_CVTTSD2SS: case OP_V128_HADD:

        case OP_V128_HMIN: case OP_V128_HMAX: case OP_V128_LOAD_STRIDED: case OP_V128_LOAD_WIDEN: case OP_V128_MULHI: case OP_V128_SHR_IMM: case OP_V128_GATHER: case OP_V128_CMP: case OP_V128_SELECT:

        case OP_VMINPS: case OP_VMAXPS: case OP_VMINPD: case OP_VMAXPD: case OP_VPMINSD: case OP_VPMAXSD:

        case OP_RVV_VREDMIN: case OP_RVV_VREDMAX: case OP_SVE_SMINV: case OP_SVE_SMAXV: case OP_SVE_UMAXV: case OP_SVE_UMINV: case OP_SVE_FMINV: case OP_SVE_FMAXV:

        case OP_V128_MASK_ADDPS: case OP_V128_MASK_SUBPS: case OP_V128_MASK_MULPS: case OP_V128_MASK_DIVPS: case OP_V128_MASK_ADDPD:

        case OP_V128_MASK_SUBPD: case OP_V128_MASK_MULPD: case OP_V128_MASK_DIVPD: case OP_V256_MASK_ADDPS: case OP_V256_MASK_SUBPS: case OP_V256_MASK_MULPS:

        case OP_V256_MASK_DIVPS: case OP_V256_MASK_ADDPD: case OP_V256_MASK_SUBPD: case OP_V256_MASK_MULPD: case OP_V256_MASK_DIVPD: case OP_V128_MASK_PINT:

        case OP_V256_MASK_PINT: case OP_V128_CMP_MASK: case OP_V256_CMP_MASK: case OP_V128_BLEND: case OP_V256_BLEND: case OP_V128_MASK_LOAD:

        case OP_V256_MASK_LOAD: case OP_V128_ADDPS_BCAST: case OP_V128_SUBPS_BCAST: case OP_V128_MULPS_BCAST: case OP_V128_DIVPS_BCAST: case OP_V128_ADDPD_BCAST:

        case OP_V128_SUBPD_BCAST: case OP_V128_MULPD_BCAST: case OP_V128_DIVPD_BCAST: case OP_V256_ADDPS_BCAST: case OP_V256_SUBPS_BCAST: case OP_V256_MULPS_BCAST:

        case OP_V256_DIVPS_BCAST: case OP_V256_ADDPD_BCAST: case OP_V256_SUBPD_BCAST: case OP_V256_MULPD_BCAST: case OP_V256_DIVPD_BCAST:

            return 0;

        case OP__COUNT: break;
    }
    return 0;
}

static inline bool ir_op_has_flags(Opcode op, uint32_t mask) {
    return (ir_op_flags(op) & mask) != 0;
}

#endif
