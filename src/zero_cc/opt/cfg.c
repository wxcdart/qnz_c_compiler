/*
 * CFG layer over the flat IR (Sprint 35 Phase 2).
 * See cfg.h for the invariants.  The CFG is a pure view: it reads the
 * IRArena, never writes to it.
 */
#include "zero_cc/opt/cfg.h"
#include <stdlib.h>
#include <string.h>
#include "zero_cc/types/types.h"
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/ir_arena.h"
#include "zero_cc/types/symbols.h"

/* Terminal instructions end a basic block. */
static bool cfg_is_terminal(int op) {
    switch ((Opcode)op) {
        case OP_JMP:
        case OP_JMP_INDIRECT:
        case OP_JE:
        case OP_JNE:
        case OP_JL:
        case OP_JLE:
        case OP_JG:
        case OP_JCOND:
        case OP_RET:
        case OP_EPILOGUE:
            return true;
        case OP_NOP: case OP_MOV_IMM: case OP_MOV_MEM: case OP_MOV: case OP_MOV_REG: case OP_LEA:
        case OP_PUSH: case OP_POP: case OP_ADD_IMM: case OP_SUB_IMM: case OP_ADD: case OP_SUB:
        case OP_MUL: case OP_OVF_TRAP: case OP_DIV: case OP_MOD: case OP_NEG: case OP_INC:
        case OP_DEC: case OP_AND: case OP_OR: case OP_XOR: case OP_NOT: case OP_LNOT:
        case OP_SHL: case OP_SHR: case OP_SAR: case OP_CMP: case OP_COND_SET: case OP_X86_ROL64_IMM: case OP_X86_CMOV_GT: case OP_X86_STMXCSR: case OP_X86_DUP_F64: case OP_AARCH64_READ_FPCR: case OP_AARCH64_LD1_F64X2: case OP_AARCH64_ST1_F64X2: case OP_AARCH64_LOOP_IDIOM: case OP_JMP_LABEL:
        case OP_CALL: case OP_CALL_INDIRECT: case OP_PROLOGUE: case OP_DEAD: case OP_PARAM_SAVE_INT: case OP_PARAM_SAVE_FP:
        case OP_PARAM_LOAD: case OP_VARIADIC_SPILL: case OP_LABEL: case OP_DEREF: case OP_LOAD_BYTE: case OP_CMP_ZERO:
        case OP_STACK_ALIGN: case OP_CVTTSD2SI: case OP_CVTSI2SD: case OP_LOAD_16: case OP_LOAD_32: case OP_STORE_BYTE:
        case OP_STORE_16: case OP_STORE_32: case OP_STORE_64: case OP_VLA_ALLOC: case OP_CALLEE_SAVE_STORES: case OP_CALLEE_SAVE_LOADS:
        case OP_ATOMIC_XADD: case OP_ATOMIC_CMPXCHG: case OP_ATOMIC_CMPXCHG_BOOL: case OP_ATOMIC_XCHG: case OP_MFENCE: case OP_TRAP:
        case OP_SEMIHOSTING: case OP_SYSCALL: case OP_CLONE: case OP_CALL_ARG: case OP_CALL_FPSLOT: case OP_CALL_RANGE: case OP_VADDSS: case OP_VSUBSS:
        case OP_VMULSS: case OP_VDIVSS: case OP_VADDSD: case OP_VSUBSD: case OP_VMULSD: case OP_VDIVSD:
        case OP_VMOV: case OP_VMOVSS: case OP_VMOVSD: case OP_VLOAD: case OP_VSTORE: case OP_VLOADSS:
        case OP_VLOADSD: case OP_VSTORESS: case OP_VSTORESD: case OP_VCVT_SI2SS: case OP_VCVT_SS2SI: case OP_VCVT_SI2SD:
        case OP_VCVT_SD2SI: case OP_VCMPSS: case OP_VCMPSD: case OP_VAND: case OP_VOR: case OP_VXOR:
        case OP_VSHUF: case OP_VANDN: case OP_VORPS: case OP_VSUBPS: case OP_VMULPS: case OP_VADDPS:
        case OP_VDIVPS: case OP_VSUBPD: case OP_VMULPD: case OP_VADDPD: case OP_VDIVPD: case OP_VMOVAPS:
        case OP_VMOVAPD: case OP_VANDPS: case OP_VXORPS: case OP_VSHUFPS: case OP_VPADDB: case OP_VPSUBB: case OP_X86_SSE2_PAIR: case OP_X86_CRYPTO128:
        case OP_VPADDW: case OP_VPSUBW: case OP_VPMULLW: case OP_VPADDD: case OP_VPSUBD: case OP_VPMULLD:
        case OP_V256_LOAD: case OP_V256_STORE: case OP_V256_ADDPS: case OP_V256_SUBPS: case OP_V256_MULPS: case OP_V256_DIVPS:
        case OP_V256_ADDPD: case OP_V256_SUBPD: case OP_V256_MULPD: case OP_V256_DIVPD: case OP_V256_ANDPS: case OP_V256_VORPS:
        case OP_V256_VXORPS: case OP_V256_ZEROUPPER: case OP_V256_PADDB: case OP_V256_PSUBB: case OP_V256_PADDW: case OP_V256_PSUBW:
        case OP_V256_PMULLW: case OP_V256_PADDD: case OP_V256_PSUBD: case OP_V256_PMULLD: case OP_V256_PADDQ: case OP_V256_PSUBQ:
        case OP_V256_PAND: case OP_V256_POR: case OP_V256_PXOR: case OP_V512_LOAD: case OP_V512_STORE: case OP_V512_ADDPS:
        case OP_V512_SUBPS: case OP_V512_MULPS: case OP_V512_DIVPS: case OP_V512_ADDPD: case OP_V512_SUBPD: case OP_V512_MULPD:
        case OP_V512_DIVPD: case OP_V512_ANDPS: case OP_V512_VORPS: case OP_V512_VXORPS: case OP_KMOVW_TO_K1: case OP_KMOVW_FROM_K1:
        case OP_KMOVW_TO_K: case OP_KMOVW_FROM_K: case OP_KMOVW_KK: case OP_KANDW: case OP_KORW: case OP_KXORW:
        case OP_KNOTW: case OP_KORTESTW: case OP_V512_BLENDPS: case OP_V512_BLENDPD: case OP_V512_MASK_LOAD: case OP_V512_MASK_STORE:
        case OP_V512_MASK_ADDPS: case OP_V512_MASK_SUBPS: case OP_V512_MASK_MULPS: case OP_V512_MASK_DIVPS: case OP_V512_MASK_ADDPD: case OP_V512_MASK_SUBPD:
        case OP_V512_MASK_MULPD: case OP_V512_MASK_DIVPD: case OP_V512_CMP_MASK: case OP_V512_PADDD: case OP_V512_PSUBD: case OP_V512_PMULLD:
        case OP_V512_PADDQ: case OP_V512_PSUBQ: case OP_V512_PMULLQ: case OP_V512_PANDD: case OP_V512_PORD: case OP_V512_PXORD:
        case OP_V512_PANDND: case OP_V512_PADDB: case OP_V512_PSUBB: case OP_V512_PADDW: case OP_V512_PSUBW: case OP_V512_PMULLW:
        case OP_V512_PMINSD: case OP_V512_PMAXSD: case OP_V512_PMINUD: case OP_V512_PMAXUD: case OP_V512_PMAXUB: case OP_V512_PERMD: case OP_V512_PERMPS:
        case OP_V512_MINPS: case OP_V512_MAXPS: case OP_V512_MINPD: case OP_V512_MAXPD: case OP_V512_PMINSQ: case OP_V512_PMAXSQ:
        case OP_V512_PMINUQ: case OP_V512_PMAXUQ: case OP_V512_PSLLVD: case OP_V512_PSRLVD: case OP_V512_PSRAVD: case OP_V512_PSLLVQ:
        case OP_V512_PSRLVQ: case OP_V512_PSRAVQ: case OP_V512_CVTDQ2PS: case OP_V512_CVTPS2DQ: case OP_V512_CVTTPS2DQ: case OP_V512_SQRTPS:
        case OP_V512_SQRTPD: case OP_V512_PABSD: case OP_V512_PABSQ: case OP_V512_FMADD231PH: case OP_V512_COMIEQSH: case OP_V512_COMILTSH:
        case OP_V512_COMILESH: case OP_V512_COMIGTSH: case OP_V512_COMIGESH: case OP_V512_COMINEQSH: case OP_V512_CVTSI2SH: case OP_V512_CVTSI642SH:
        case OP_V512_CVTSH2SI: case OP_V512_CVTSH2SI64: case OP_V512_CVTTSH2SI: case OP_V512_CVTTSH2SI64: case OP_V512_ADDSH: case OP_V512_SUBSH:
        case OP_V512_MULSH: case OP_V512_DIVSH: case OP_V512_MINSH: case OP_V512_MAXSH: case OP_V512_SQRTSH: case OP_V512_CVTSS2SH:
        case OP_V512_CVTSH2SS: case OP_V512_CVTSD2SH: case OP_V512_CVTSH2SD: case OP_V512_FMADD132SH: case OP_V512_FMSUB132SH: case OP_V512_FNMADD132SH:
        case OP_V512_FNMSUB132SH: case OP_V512_FMADDCPH: case OP_V512_FCMADDCPH: case OP_V512_MULCPH: case OP_V512_CMULCPH: case OP_V512_SQRTPH:
        case OP_V512_CVTPS2PHX: case OP_V512_CVTPH2PSX: case OP_V512_CVTW2PH: case OP_V512_CVTPH2W: case OP_V512_CVTTPH2W: case OP_V512_MAXPH:
        case OP_V512_MINPH: case OP_V512_DIVPH: case OP_V512_MULPH: case OP_V512_SUBPH: case OP_V512_ADDPH: case OP_V512_CVTNE2PS2BF16:
        case OP_V512_CVTNEPS2BF16: case OP_V512_DPBF16PS: case OP_V512_COMPRESSW: case OP_V512_COMPRESSB: case OP_V512_PERMI2B: case OP_V512_PERMT2B:
        case OP_V512_EXPANDW: case OP_V512_EXPANDB: case OP_V512_MULTISHIFTQB: case OP_V512_PERMB: case OP_V512_DPWSSDS: case OP_V512_DPWSSD:
        case OP_V512_DPBUSDS: case OP_V512_MADD52LO: case OP_V512_DPBUSD: case OP_V512_POPCNTQ: case OP_V512_POPCNTD: case OP_V512_CONFLICTD: case OP_V512_CONFLICTQ:
        case OP_V512_EXPANDD: case OP_V512_EXPANDQ: case OP_V512_COMPRESSD: case OP_V512_COMPRESSQ: case OP_V512_GATHERDPS: case OP_V512_SCATTERDPS:
        case OP_V512_PGATHERDD: case OP_V512_PSCATTERDD: case OP_V512_GATHERQPD: case OP_V512_SCATTERQPD: case OP_V512_PGATHERQQ: case OP_V512_PSCATTERQQ:
        case OP_V512_BROADCASTSS: case OP_V512_BROADCASTSD: case OP_V512_ADDPS_ROUND: case OP_V512_SUBPS_ROUND: case OP_V512_MULPS_ROUND: case OP_V512_DIVPS_ROUND:
        case OP_V512_ADDPD_ROUND: case OP_V512_SUBPD_ROUND: case OP_V512_MULPD_ROUND: case OP_V512_DIVPD_ROUND: case OP_V512_ADDPS_BCAST: case OP_V512_SUBPS_BCAST:
        case OP_V512_MULPS_BCAST: case OP_V512_DIVPS_BCAST: case OP_V512_ADDPD_BCAST: case OP_V512_SUBPD_BCAST: case OP_V512_MULPD_BCAST: case OP_V512_DIVPD_BCAST:
        case OP_SVE_PTRUE: case OP_SVE_PFALSE: case OP_SVE_WHILELT: case OP_SVE_CNT: case OP_SVE_LD1: case OP_SVE_LD1_WIDEN: case OP_SVE_ST1: case OP_SVE_ST1_NARROW:
        case OP_SVE_ADD: case OP_SVE_SUB: case OP_SVE_MUL: case OP_SVE_DIV: case OP_SVE_AND: case OP_SVE_ORR:
        case OP_SVE_EOR: case OP_SVE_BIC: case OP_SVE_SEL: case OP_SVE_SHIFT: case OP_SVE_MINMAX: case OP_SVE_MLA: case OP_SVE_UNARY: case OP_SVE_MULH: case OP_SVE_REV: case OP_SVE_DUP: case OP_SVE_CMP: case OP_SVE_ADDV: case OP_SVE_QADD: case OP_SVE_QSUB: case OP_RVV_VSETVLI:
        case OP_RVV_VLE: case OP_RVV_VLE_WIDEN: case OP_RVV_VSE: case OP_RVV_VSE_NARROW: case OP_RVV_VADD: case OP_RVV_VSUB: case OP_RVV_VMUL: case OP_RVV_VDIV: case OP_RVV_VREM:
        case OP_RVV_VAND: case OP_RVV_VOR: case OP_RVV_VXOR: case OP_RVV_VCMP: case OP_RVV_VREDSUM: case OP_RVV_VMV_V_X:
        case OP_RVV_VFMV_V_F: case OP_RVV_VMV_X_S: case OP_RVV_VFMV_F_S: case OP_RVV_VLSE: case OP_RVV_VSSE: case OP_RVV_VLUXEI:
        case OP_RVV_VSUXEI: case OP_FMOV_IMM: case OP_FLOAD: case OP_FSTORE: case OP_FADD: case OP_FSUB:
        case OP_FMUL: case OP_FDIV: case OP_FMOV: case OP_LEA_RIP: case OP_MOV_GLOBAL: case OP_SEXT8:
        case OP_SEXT16: case OP_SEXT32: case OP_ZEXT8: case OP_ZEXT16: case OP_ZEXT32: case OP_ATOMIC_OR:
        case OP_ATOMIC_AND: case OP_ATOMIC_XOR: case OP_TLS_LEA: case OP_CVTSS2SD: case OP_CVTSD2SS: case OP_LEA_LABEL:
        case OP_SETJMP: case OP_LONGJMP: case OP_NONLOCAL_GOTO: case OP_ADD128: case OP_SUB128: case OP_MUL128:
        case OP_AND128: case OP_OR128: case OP_XOR128: case OP_NOT128: case OP_NEG128: case OP_SHL128:
        case OP_SHR128: case OP_SAR128: case OP_CMP128: case OP_MOV128: case OP_LOAD128: case OP_VOLATILE_LOAD128: case OP_STORE128:
        case OP_ZEXT64_128: case OP_SEXT64_128: case OP_TRUNC128_64: case OP_MOV128_IMM: case OP_LO128: case OP_HI128:
        case OP_MK128: case OP_ADD64: case OP_SUB64: case OP_MUL64: case OP_AND64: case OP_OR64:
        case OP_XOR64: case OP_NOT64: case OP_NEG64: case OP_SHL64: case OP_SHR64: case OP_SAR64:
        case OP_CMP64: case OP_MOV64: case OP_LOAD64: case OP_STORE64: case OP_ZEXT32_64: case OP_SEXT32_64:
        case OP_TRUNC64_32: case OP_HI64: case OP_MK64: case OP_MOV64_IMM: case OP_DIV64: case OP_MOD64:
        case OP_UDIV64: case OP_UMOD64: case OP_VLOADSS_RAW: case OP_VSTORESS_RAW: case OP_CVTTSD2SS: case OP_ASM:
        case OP_ASM_ARG: case OP_ASM_LABEL: case OP_V128_HADD: case OP_V128_HMIN: case OP_V128_HMAX: case OP_V128_LOAD_STRIDED: case OP_V128_LOAD_WIDEN: case OP_V128_MULHI: case OP_V128_SHR_IMM:
        case OP_V128_STORE_STRIDED: case OP_V128_STORE_NARROW: case OP_V128_GATHER: case OP_V128_SCATTER: case OP_V128_CMP: case OP_V128_SELECT: case OP_VMINPS:
        case OP_VMAXPS: case OP_VMINPD: case OP_VMAXPD: case OP_VPMINSD: case OP_VPMAXSD: case OP_RVV_VREDMIN:
        case OP_RVV_VREDMAX: case OP_SVE_SMINV: case OP_SVE_SMAXV: case OP_SVE_UMAXV: case OP_SVE_UMINV: case OP_SVE_FMINV: case OP_SVE_FMAXV: case OP_SVE_PSTORE:
        case OP_SVE_PLOAD: case OP_ASAN_CHECK: case OP_V128_MASK_ADDPS: case OP_V128_MASK_SUBPS: case OP_V128_MASK_MULPS: case OP_V128_MASK_DIVPS:
        case OP_V128_MASK_ADDPD: case OP_V128_MASK_SUBPD: case OP_V128_MASK_MULPD: case OP_V128_MASK_DIVPD: case OP_V256_MASK_ADDPS: case OP_V256_MASK_SUBPS:
        case OP_V256_MASK_MULPS: case OP_V256_MASK_DIVPS: case OP_V256_MASK_ADDPD: case OP_V256_MASK_SUBPD: case OP_V256_MASK_MULPD: case OP_V256_MASK_DIVPD:
        case OP_V128_MASK_PINT: case OP_V256_MASK_PINT: case OP_V128_CMP_MASK: case OP_V256_CMP_MASK: case OP_V128_BLEND: case OP_V256_BLEND:
        case OP_V128_MASK_LOAD: case OP_V256_MASK_LOAD: case OP_V128_MASK_STORE: case OP_V256_MASK_STORE: case OP_V128_ADDPS_BCAST: case OP_V128_SUBPS_BCAST:
        case OP_V128_MULPS_BCAST: case OP_V128_DIVPS_BCAST: case OP_V128_ADDPD_BCAST: case OP_V128_SUBPD_BCAST: case OP_V128_MULPD_BCAST: case OP_V128_DIVPD_BCAST:
        case OP_V256_ADDPS_BCAST: case OP_V256_SUBPS_BCAST: case OP_V256_MULPS_BCAST: case OP_V256_DIVPS_BCAST: case OP_V256_ADDPD_BCAST: case OP_V256_SUBPD_BCAST:
        case OP_V256_MULPD_BCAST: case OP_V256_DIVPD_BCAST: case OP_FLD_M64REAL: case OP_FLD_M80REAL: case OP_FSTP_M64REAL: case OP_FSTP_M80REAL: case OP_FSTP_M32REAL: case OP_X87_BIN_POP: case OP_X87_CMP_POP2:
            return false;
        case OP__COUNT: break;
    }
    return false;
}

/* Conditional/branch instructions with an explicit label target. */
static bool cfg_is_branch(int op) {
    switch ((Opcode)op) {
        case OP_JE:
        case OP_JNE:
        case OP_JL:
        case OP_JLE:
        case OP_JG:
        case OP_JCOND:
            return true;
        case OP_NOP: case OP_MOV_IMM: case OP_MOV_MEM: case OP_MOV: case OP_MOV_REG: case OP_LEA:
        case OP_PUSH: case OP_POP: case OP_ADD_IMM: case OP_SUB_IMM: case OP_ADD: case OP_SUB:
        case OP_MUL: case OP_OVF_TRAP: case OP_DIV: case OP_MOD: case OP_NEG: case OP_INC:
        case OP_DEC: case OP_AND: case OP_OR: case OP_XOR: case OP_NOT: case OP_LNOT:
        case OP_SHL: case OP_SHR: case OP_SAR: case OP_CMP: case OP_COND_SET: case OP_X86_ROL64_IMM: case OP_X86_CMOV_GT: case OP_X86_STMXCSR: case OP_X86_DUP_F64: case OP_AARCH64_READ_FPCR: case OP_AARCH64_LD1_F64X2: case OP_AARCH64_ST1_F64X2: case OP_AARCH64_LOOP_IDIOM: case OP_JMP:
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
        case OP_V512_LOAD: case OP_V512_STORE: case OP_V512_ADDPS: case OP_V512_SUBPS: case OP_V512_MULPS: case OP_V512_DIVPS:
        case OP_V512_ADDPD: case OP_V512_SUBPD: case OP_V512_MULPD: case OP_V512_DIVPD: case OP_V512_ANDPS: case OP_V512_VORPS:
        case OP_V512_VXORPS: case OP_KMOVW_TO_K1: case OP_KMOVW_FROM_K1: case OP_KMOVW_TO_K: case OP_KMOVW_FROM_K: case OP_KMOVW_KK:
        case OP_KANDW: case OP_KORW: case OP_KXORW: case OP_KNOTW: case OP_KORTESTW: case OP_V512_BLENDPS:
        case OP_V512_BLENDPD: case OP_V512_MASK_LOAD: case OP_V512_MASK_STORE: case OP_V512_MASK_ADDPS: case OP_V512_MASK_SUBPS: case OP_V512_MASK_MULPS:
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
        case OP_V512_COMPRESSQ: case OP_V512_GATHERDPS: case OP_V512_SCATTERDPS: case OP_V512_PGATHERDD: case OP_V512_PSCATTERDD: case OP_V512_GATHERQPD:
        case OP_V512_SCATTERQPD: case OP_V512_PGATHERQQ: case OP_V512_PSCATTERQQ: case OP_V512_BROADCASTSS: case OP_V512_BROADCASTSD: case OP_V512_ADDPS_ROUND:
        case OP_V512_SUBPS_ROUND: case OP_V512_MULPS_ROUND: case OP_V512_DIVPS_ROUND: case OP_V512_ADDPD_ROUND: case OP_V512_SUBPD_ROUND: case OP_V512_MULPD_ROUND:
        case OP_V512_DIVPD_ROUND: case OP_V512_ADDPS_BCAST: case OP_V512_SUBPS_BCAST: case OP_V512_MULPS_BCAST: case OP_V512_DIVPS_BCAST: case OP_V512_ADDPD_BCAST:
        case OP_V512_SUBPD_BCAST: case OP_V512_MULPD_BCAST: case OP_V512_DIVPD_BCAST: case OP_SVE_PTRUE: case OP_SVE_PFALSE: case OP_SVE_WHILELT:
        case OP_SVE_CNT: case OP_SVE_LD1: case OP_SVE_LD1_WIDEN: case OP_SVE_ST1: case OP_SVE_ST1_NARROW: case OP_SVE_ADD: case OP_SVE_SUB: case OP_SVE_MUL:
        case OP_SVE_DIV: case OP_SVE_AND: case OP_SVE_ORR: case OP_SVE_EOR: case OP_SVE_BIC: case OP_SVE_SEL: case OP_SVE_SHIFT: case OP_SVE_MINMAX: case OP_SVE_MLA: case OP_SVE_UNARY: case OP_SVE_MULH: case OP_SVE_REV: case OP_SVE_DUP: case OP_SVE_CMP: case OP_SVE_ADDV:
        case OP_SVE_QADD: case OP_SVE_QSUB: case OP_RVV_VSETVLI: case OP_RVV_VLE: case OP_RVV_VLE_WIDEN: case OP_RVV_VSE: case OP_RVV_VSE_NARROW: case OP_RVV_VADD:
        case OP_RVV_VSUB: case OP_RVV_VMUL: case OP_RVV_VDIV: case OP_RVV_VREM: case OP_RVV_VAND: case OP_RVV_VOR: case OP_RVV_VXOR:
        case OP_RVV_VCMP: case OP_RVV_VREDSUM: case OP_RVV_VMV_V_X: case OP_RVV_VFMV_V_F: case OP_RVV_VMV_X_S: case OP_RVV_VFMV_F_S:
        case OP_RVV_VLSE: case OP_RVV_VSSE: case OP_RVV_VLUXEI: case OP_RVV_VSUXEI: case OP_FMOV_IMM: case OP_FLOAD:
        case OP_FSTORE: case OP_FADD: case OP_FSUB: case OP_FMUL: case OP_FDIV: case OP_FMOV:
        case OP_LEA_RIP: case OP_MOV_GLOBAL: case OP_SEXT8: case OP_SEXT16: case OP_SEXT32: case OP_ZEXT8:
        case OP_ZEXT16: case OP_ZEXT32: case OP_ATOMIC_OR: case OP_ATOMIC_AND: case OP_ATOMIC_XOR: case OP_TLS_LEA:
        case OP_CVTSS2SD: case OP_CVTSD2SS: case OP_JMP_INDIRECT: case OP_LEA_LABEL: case OP_SETJMP: case OP_LONGJMP:
        case OP_NONLOCAL_GOTO: case OP_ADD128: case OP_SUB128: case OP_MUL128: case OP_AND128: case OP_OR128:
        case OP_XOR128: case OP_NOT128: case OP_NEG128: case OP_SHL128: case OP_SHR128: case OP_SAR128:
        case OP_CMP128: case OP_MOV128: case OP_LOAD128: case OP_VOLATILE_LOAD128: case OP_STORE128: case OP_ZEXT64_128: case OP_SEXT64_128:
        case OP_TRUNC128_64: case OP_MOV128_IMM: case OP_LO128: case OP_HI128: case OP_MK128: case OP_ADD64:
        case OP_SUB64: case OP_MUL64: case OP_AND64: case OP_OR64: case OP_XOR64: case OP_NOT64:
        case OP_NEG64: case OP_SHL64: case OP_SHR64: case OP_SAR64: case OP_CMP64: case OP_MOV64:
        case OP_LOAD64: case OP_STORE64: case OP_ZEXT32_64: case OP_SEXT32_64: case OP_TRUNC64_32: case OP_HI64:
        case OP_MK64: case OP_MOV64_IMM: case OP_DIV64: case OP_MOD64: case OP_UDIV64: case OP_UMOD64:
        case OP_VLOADSS_RAW: case OP_VSTORESS_RAW: case OP_CVTTSD2SS: case OP_ASM: case OP_ASM_ARG: case OP_ASM_LABEL:
        case OP_V128_HADD: case OP_V128_HMIN: case OP_V128_HMAX: case OP_V128_LOAD_STRIDED: case OP_V128_LOAD_WIDEN: case OP_V128_MULHI: case OP_V128_SHR_IMM: case OP_V128_STORE_STRIDED: case OP_V128_STORE_NARROW: case OP_V128_GATHER:
        case OP_V128_SCATTER: case OP_V128_CMP: case OP_V128_SELECT: case OP_VMINPS: case OP_VMAXPS: case OP_VMINPD:
        case OP_VMAXPD: case OP_VPMINSD: case OP_VPMAXSD: case OP_RVV_VREDMIN: case OP_RVV_VREDMAX: case OP_SVE_SMINV:
        case OP_SVE_SMAXV: case OP_SVE_FMINV: case OP_SVE_FMAXV: case OP_SVE_PSTORE: case OP_SVE_PLOAD: case OP_ASAN_CHECK:
        case OP_V128_MASK_ADDPS: case OP_V128_MASK_SUBPS: case OP_V128_MASK_MULPS: case OP_V128_MASK_DIVPS: case OP_V128_MASK_ADDPD: case OP_V128_MASK_SUBPD:
        case OP_V128_MASK_MULPD: case OP_V128_MASK_DIVPD: case OP_V256_MASK_ADDPS: case OP_V256_MASK_SUBPS: case OP_V256_MASK_MULPS: case OP_V256_MASK_DIVPS:
        case OP_V256_MASK_ADDPD: case OP_V256_MASK_SUBPD: case OP_V256_MASK_MULPD: case OP_V256_MASK_DIVPD: case OP_V128_MASK_PINT: case OP_V256_MASK_PINT:
        case OP_V128_CMP_MASK: case OP_V256_CMP_MASK: case OP_V128_BLEND: case OP_V256_BLEND: case OP_V128_MASK_LOAD: case OP_V256_MASK_LOAD:
        case OP_V128_MASK_STORE: case OP_V256_MASK_STORE: case OP_V128_ADDPS_BCAST: case OP_V128_SUBPS_BCAST: case OP_V128_MULPS_BCAST: case OP_V128_DIVPS_BCAST:
        case OP_V128_ADDPD_BCAST: case OP_V128_SUBPD_BCAST: case OP_V128_MULPD_BCAST: case OP_V128_DIVPD_BCAST: case OP_V256_ADDPS_BCAST: case OP_V256_SUBPS_BCAST:
        case OP_V256_MULPS_BCAST: case OP_V256_DIVPS_BCAST: case OP_V256_ADDPD_BCAST: case OP_V256_SUBPD_BCAST: case OP_V256_MULPD_BCAST: case OP_V256_DIVPD_BCAST:
        case OP_FLD_M64REAL: case OP_FLD_M80REAL: case OP_FSTP_M64REAL: case OP_FSTP_M80REAL: case OP_FSTP_M32REAL: case OP_X87_BIN_POP: case OP_X87_CMP_POP2:
            return false;
        case OP__COUNT: break;
    }
    return false;
}

void zero_cc_cfg_bump_version(ZeroCCCompiler *c) {
    if (c) c->ir.cfg_version++;
}

uint64_t zero_cc_cfg_version(ZeroCCCompiler *c) {
    return c ? c->ir.cfg_version : 0;
}

void cfg_invalidate(ZeroCCCompiler *c) {
    zero_cc_cfg_bump_version(c);
}

static void cfg_free(ZeroCCCFG *cfg) {
    if (!cfg->blocks) return;
    for (int b = 0; b < cfg->block_count; b++) {
        free(cfg->blocks[b].preds);
    }
    free(cfg->blocks);
    cfg->blocks = NULL;
    free(cfg->loops);
    cfg->loops = NULL;
    cfg->block_count = 0;
    cfg->loop_count = 0;
    free(cfg->idom);
    free(cfg->post_idom);
    cfg->idom = NULL;
    cfg->post_idom = NULL;
    cfg->valid = false;
}

void zero_cc_cfg_cache_free(ZeroCCCFG *cfg) {
    cfg_free(cfg);
}

static void cfg_add_pred(ZeroCCBlock *blk, int pred) {
    if (blk->pred_count >= blk->pred_cap) {
        int nc = blk->pred_cap ? blk->pred_cap * 2 : 4;
        int *np = (int *)realloc(blk->preds, (size_t)nc * sizeof(int));
        if (!np) return;
        blk->preds = np;
        blk->pred_cap = nc;
    }
    blk->preds[blk->pred_count++] = pred;
}

static void cfg_add_succ(ZeroCCBlock *blk, int succ, int nblocks) {
    if (succ < 0 || succ >= nblocks || blk->succ_count >= CFG_MAX_SUCCS) return;
    for (int i = 0; i < blk->succ_count; i++) {
        if (blk->succ[i] == succ) return; /* dedup (branch target == fallthrough) */
    }
    blk->succ[blk->succ_count++] = succ;
}

bool cfg_build(ZeroCCCompiler *c) {
    if (!c) return false;
    if (c->ir.cfg.valid && c->ir.cfg.version == c->ir.cfg_version) {
        return true;
    }

    size_t count = ir_get_count(c);
    ZeroCCCFG *cfg = &c->ir.cfg;
    cfg_free(cfg);

    if (count == 0) {
        cfg->valid = true;
        cfg->version = c->ir.cfg_version;
        return true;
    }

    /* ---- label id -> instruction position (first occurrence) ---- */
    int max_label = 0;
    for (size_t i = 0; i < count; i++) {
        Instr *ins = ir_get(c, i);
        if (ins && ins->op == OP_LABEL && (int)ins->label_idx > max_label) {
            max_label = (int)ins->label_idx;
        }
    }
    int *label_to_pos = (int *)malloc(((size_t)max_label + 1) * sizeof(int));
    if (!label_to_pos) return false;
    for (int i = 0; i <= max_label; i++) label_to_pos[i] = -1;
    for (size_t i = 0; i < count; i++) {
        Instr *ins = ir_get(c, i);
        if (ins && ins->op == OP_LABEL) {
            int t = (int)ins->label_idx;
            if (t >= 0 && t <= max_label && label_to_pos[t] < 0) label_to_pos[t] = (int)i;
        }
    }

    /* ---- leaders: 0, every OP_LABEL, instruction after a terminal ---- */
    bool *leader = (bool *)calloc(count, sizeof(bool));
    ZeroCCBlock *blocks = NULL;
    ZeroCCLoop *loops = NULL;
    if (!leader) { free(label_to_pos); return false; }
    leader[0] = true;
    for (size_t i = 0; i < count; i++) {
        Instr *ins = ir_get(c, i);
        if (!ins) continue;
        if (ins->op == OP_LABEL) leader[i] = true;
        if (i + 1 < count) {
            if (cfg_is_terminal((int)ins->op)) {
                leader[i + 1] = true;
            } else if (ins->op == OP_ASM) {
                /* Sprint 154: is_goto is packed into the anchor's cond
                 * (bit 1). */
                if (ins->cond & 0x02) leader[i + 1] = true;
            }
        }
    }

    /* ---- build blocks (contiguous leader..leader-1 ranges) ---- */
    int nblocks = 0;
    for (size_t i = 0; i < count; i++) {
        if (leader[i]) nblocks++;
    }
    if (nblocks == 0) nblocks = 1;
    blocks = (ZeroCCBlock *)calloc((size_t)nblocks, sizeof(ZeroCCBlock));
    if (!blocks) { free(leader); free(label_to_pos); return false; }
    int bi = 0;
    for (size_t i = 0; i < count;) {
        size_t start = i;
        i++;
        while (i < count && !leader[i]) i++;
        blocks[bi].start = start;
        blocks[bi].end = i;
        blocks[bi].succ_count = 0;
        blocks[bi].pred_count = 0;
        blocks[bi].preds = NULL;
        blocks[bi].pred_cap = 0;
        blocks[bi].reachable = false;
        blocks[bi].is_loop_header = false;
        bi++;
    }

    /* ---- label id -> block index ---- */
    int *label_to_block = (int *)malloc(((size_t)max_label + 1) * sizeof(int));
    if (!label_to_block) { free(leader); free(label_to_pos); cfg_free(cfg); return false; }
    for (int i = 0; i <= max_label; i++) label_to_block[i] = -1;
    for (int b = 0; b < nblocks; b++) {
        Instr *first = ir_get(c, blocks[b].start);
        if (first && first->op == OP_LABEL) {
            int t = (int)first->label_idx;
            if (t >= 0 && t <= max_label) label_to_block[t] = b;
        }
    }

    /* ---- edges ---- */
    for (int b = 0; b < nblocks; b++) {
        size_t last = blocks[b].end - 1;
        Instr *t = ir_get(c, last);
        if (!t) continue;
        int op = (int)t->op;
        if (op == OP_JMP) {
            int target = -1;
            int lid = (int)t->label_idx;
            if (lid >= 0 && lid <= max_label) {
                int pos = label_to_pos[lid];
                if (pos >= 0) target = label_to_block[lid];
            }
            cfg_add_succ(&blocks[b], target, nblocks);
        } else if (cfg_is_branch(op)) {
            int lid = (int)t->label_idx;
            if (lid >= 0 && lid <= max_label) {
                int pos = label_to_pos[lid];
                if (pos >= 0) cfg_add_succ(&blocks[b], label_to_block[lid], nblocks);
            }
            cfg_add_succ(&blocks[b], b + 1, nblocks); /* fallthrough (clamped/deduped) */
        } else if (op == OP_RET || op == OP_EPILOGUE) {
            /* no successors */
        } else if (op == OP_JMP_INDIRECT) {
            /* Indirect jump can target any block that starts with an OP_LABEL */
            for (int tb = 0; tb < nblocks; tb++) {
                Instr *first = ir_get(c, blocks[tb].start);
                if (first && first->op == OP_LABEL) {
                    cfg_add_succ(&blocks[b], tb, nblocks);
                }
            }
        } else if (op == OP_ASM) {
            /* Sprint 154: goto labels are the OP_ASM_LABEL run following
             * the OP_ASM_ARG run. */
            int op_count = (int)t->temp_dest;
            int gcount = (int)t->width;
            for (int gi = 0; gi < gcount; gi++) {
                const Instr *lg = ir_get(c, last + 1 + (size_t)op_count + (size_t)gi);
                if (!lg || lg->op != OP_ASM_LABEL) break;
                int lid = (int)lg->label_idx;
                if (lid >= 0 && lid <= max_label) {
                    int pos = label_to_pos[lid];
                    if (pos >= 0) cfg_add_succ(&blocks[b], label_to_block[lid], nblocks);
                }
            }
            cfg_add_succ(&blocks[b], b + 1, nblocks); /* fallthrough */
        } else {
            cfg_add_succ(&blocks[b], b + 1, nblocks); /* fallthrough (clamped/deduped) */
        }
    }
    /* pred lists */
    for (int b = 0; b < nblocks; b++) {
        for (int s = 0; s < blocks[b].succ_count; s++) {
            cfg_add_pred(&blocks[blocks[b].succ[s]], b);
        }
    }

    /* ---- reachability from block 0 (BFS) ---- */
    int *queue = (int *)malloc((size_t)nblocks * sizeof(int));
    if (queue) {
        int qh = 0, qt = 0;
        blocks[0].reachable = true;
        queue[qt++] = 0;
        while (qh < qt) {
            int u = queue[qh++];
            for (int s = 0; s < blocks[u].succ_count; s++) {
                int v = blocks[u].succ[s];
                if (v >= 0 && v < nblocks && !blocks[v].reachable) {
                    blocks[v].reachable = true;
                    queue[qt++] = v;
                }
            }
        }
    }
    free(queue);

    /* ---- backedges and loops: an edge u->v with blocks[v].start <=
     *      blocks[u].start is a backedge; its target is a loop header.
     *      (Matches the natural-loop detection the legacy passes do.) ---- */
    int max_loops = 0;
    for (int b = 0; b < nblocks; b++) {
        for (int s = 0; s < blocks[b].succ_count; s++) {
            int v = blocks[b].succ[s];
            if (v >= 0 && v < nblocks && blocks[v].start <= blocks[b].start) max_loops++;
        }
    }
    if (max_loops > 0) {
        loops = (ZeroCCLoop *)calloc((size_t)max_loops, sizeof(ZeroCCLoop));
        if (loops) {
            int lc = 0;
            for (int b = 0; b < nblocks; b++) {
                for (int s = 0; s < blocks[b].succ_count; s++) {
                    int v = blocks[b].succ[s];
                    if (v >= 0 && v < nblocks && blocks[v].start <= blocks[b].start) {
                        loops[lc].header = v;
                        loops[lc].backedge_from = b;
                        blocks[v].is_loop_header = true;
                        lc++;
                    }
                }
            }
            cfg->loop_count = lc;
        }
    }

    free(leader);
    free(label_to_pos);
    free(label_to_block);

    cfg->blocks = blocks;
    cfg->block_count = nblocks;
    cfg->loops = loops;
    cfg->valid = true;
    cfg->version = c->ir.cfg_version;
    return true;
}

/* ---- Dominator / post-dominator dataflow (Sprint 149, plan item 8a) ----
 *
 * Classic meet-over-predecessors dataflow run to fixpoint over dominator
 * SETS (one bitset per block):
 *
 *   D(entry) = {entry}
 *   D(b)     = {b} U (intersection of D(p) over the reachable preds of b)
 *   idom(b)  = the reverse-postorder-deepest member of D(b) \ {b}
 *
 * Dominators strictly precede their dominatees in reverse postorder, so
 * the deepest member of the dominator set (other than b itself) is b's
 * immediate dominator.  The worklist is seeded with the reachable blocks
 * in RPO order and requeues the successors of any block whose set
 * shrinks; sets only lose bits, so the pass terminates (O(V*E*V/64)
 * word ops worst case - negligible at function scale).
 *
 * Post-dominators are dominators on the REVERSE CFG with a synthetic entry
 * X (index = block_count): every exit block (no successors) gains X as a
 * reverse predecessor.  a post-dominates b in the original CFG iff a
 * dominates b in the reverse one.  A block whose only post-dominator is
 * itself (an exit block, or a block sitting directly above a fork to
 * several exits) has reverse idom X and is reported as itself, mirroring
 * the idom(entry) == entry convention.  Blocks that cannot reach any exit
 * (reverse-unreachable) get -1.
 */
typedef struct {
    int nb;               /* real blocks: 0..nb-1 */
    int entry;            /* entry of the graph analysed (0 or nb = X) */
    const int **preds;    /* preds[i] for i in [0, nb+1) (NULL ok if count 0) */
    const int *pred_counts;
} ZeroCCIdomGraph;

/* Compute the immediate-dominator array of the single-entry graph
 * described by g.  out must hold nb+1 ints.  Blocks unreachable from the
 * entry get -1; out[entry] == entry.  Returns false on OOM. */
static bool cfg_idom_pass(const ZeroCCIdomGraph *g, int *out) {
    int total = g->nb + 1;
    bool *reach = NULL;
    int *succ_cnt = NULL, *succ_cur = NULL;
    int **succs = NULL;
    int *rpo = NULL, *rpo_block = NULL;
    int *dfs_state = NULL, *dfs_next = NULL, *dfs_stack = NULL, *post = NULL;
    int rpo_count = 0;
    uint64_t *D = NULL, *tmp = NULL;
    int *wl = NULL;
    bool *in_wl = NULL;
    size_t words = 0;

    for (int b = 0; b < total; b++) out[b] = -1;

    /* --- successor lists: invert the predecessor lists --- */
    reach = (bool *)calloc((size_t)total, 1);
    succ_cnt = (int *)calloc((size_t)total, sizeof(int));
    succs = (int **)calloc((size_t)total, sizeof(int *));
    if (!reach || !succ_cnt || !succs) goto fail;
    for (int v = 0; v < total; v++) {
        for (int k = 0; k < g->pred_counts[v]; k++) {
            int p = g->preds[v][k];
            if (p < 0 || p >= total) goto fail; /* corrupt input */
            succ_cnt[p]++;
        }
    }
    for (int v = 0; v < total; v++) {
        if (succ_cnt[v] > 0) {
            succs[v] = (int *)malloc((size_t)succ_cnt[v] * sizeof(int));
            if (!succs[v]) goto fail;
        }
    }
    succ_cur = (int *)calloc((size_t)total, sizeof(int));
    if (!succ_cur) goto fail;
    for (int v = 0; v < total; v++) {
        for (int k = 0; k < g->pred_counts[v]; k++) {
            int p = g->preds[v][k];
            succs[p][succ_cur[p]++] = v;
        }
    }

    /* --- reachability from entry (BFS over successors) --- */
    {
        int *queue = (int *)malloc((size_t)total * sizeof(int));
        if (!queue) goto fail;
        int qh = 0, qt = 0;
        reach[g->entry] = true;
        queue[qt++] = g->entry;
        while (qh < qt) {
            int u = queue[qh++];
            for (int k = 0; k < succ_cnt[u]; k++) {
                int v = succs[u][k];
                if (!reach[v]) {
                    reach[v] = true;
                    queue[qt++] = v;
                }
            }
        }
        free(queue);
    }

    /* --- reverse postorder from entry (iterative DFS, then reverse) --- */
    rpo = (int *)malloc((size_t)total * sizeof(int));
    rpo_block = (int *)malloc((size_t)total * sizeof(int));
    dfs_state = (int *)calloc((size_t)total, sizeof(int));
    dfs_next = (int *)calloc((size_t)total, sizeof(int));
    dfs_stack = (int *)malloc((size_t)total * sizeof(int));
    post = (int *)malloc((size_t)total * sizeof(int));
    if (!rpo || !rpo_block || !dfs_state || !dfs_next || !dfs_stack || !post) {
        goto fail;
    }
    for (int b = 0; b < total; b++) rpo[b] = -1;
    {
        int sp = 0, pc = 0;
        dfs_state[g->entry] = 1;
        dfs_stack[sp++] = g->entry;
        while (sp > 0) {
            int u = dfs_stack[sp - 1];
            if (dfs_next[u] < succ_cnt[u]) {
                int v = succs[u][dfs_next[u]++];
                if (dfs_state[v] == 0) {
                    dfs_state[v] = 1;
                    dfs_stack[sp++] = v;
                }
            } else {
                dfs_state[u] = 2;
                sp--;
                post[pc++] = u;
            }
        }
        rpo_count = pc;
        for (int k = 0; k < pc; k++) {
            rpo[post[pc - 1 - k]] = k;
            rpo_block[k] = post[pc - 1 - k];
        }
    }

    /* --- dominator sets: meet over reachable preds to fixpoint --- */
    words = ((size_t)total + 63) / 64;
    if ((size_t)total * words * 8 > (64u << 20)) goto fail; /* soft cap */
    {
        uint64_t last_mask = ((size_t)total % 64 == 0) ? ~0ULL
                                                       : ((1ULL << (size_t)(total % 64)) - 1);
        D = (uint64_t *)calloc((size_t)total, words * 8);
        tmp = (uint64_t *)calloc(words, 8);
        if (!D || !tmp) goto fail;
        for (int b = 0; b < total; b++) {
            if (!reach[b]) continue;
            uint64_t *Db = D + (size_t)b * words;
            if (b == g->entry) {
                Db[b >> 6] |= 1ULL << (b & 63);
            } else {
                for (size_t w = 0; w < words; w++) Db[w] = ~0ULL;
                Db[words - 1] &= last_mask;
            }
        }
        /* Worklist: reachable blocks in RPO order.  Circular buffer of
         * capacity total; in_wl makes duplicates impossible, so it can
         * never fill up. */
        wl = (int *)malloc((size_t)total * sizeof(int));
        in_wl = (bool *)calloc((size_t)total, 1);
        if (!wl || !in_wl) goto fail;
        int wh = 0, wt = 0;
        for (int k = 0; k < rpo_count; k++) {
            int b = rpo_block[k];
            if (b == g->entry) continue;
            wl[wt % total] = b;
            in_wl[b] = true;
            wt++;
        }
        while (wh < wt) {
            int b = wl[wh % total];
            in_wl[b] = false;
            wh++;
            bool have = false;
            for (int k = 0; k < g->pred_counts[b]; k++) {
                int p = g->preds[b][k];
                if (!reach[p]) continue;
                if (!have) {
                    memcpy(tmp, D + (size_t)p * words, words * 8);
                    have = true;
                } else {
                    const uint64_t *Dp = D + (size_t)p * words;
                    for (size_t w = 0; w < words; w++) tmp[w] &= Dp[w];
                }
            }
            if (!have) continue; /* no reachable pred: keep current set */
            tmp[b >> 6] |= 1ULL << (b & 63);
            uint64_t *Db = D + (size_t)b * words;
            bool changed = false;
            for (size_t w = 0; w < words; w++) {
                if (tmp[w] != Db[w]) {
                    changed = true;
                    break;
                }
            }
            if (!changed) continue;
            memcpy(Db, tmp, words * 8);
            for (int k = 0; k < succ_cnt[b]; k++) {
                int s = succs[b][k];
                if (reach[s] && s != g->entry && !in_wl[s]) {
                    wl[wt % total] = s;
                    in_wl[s] = true;
                    wt++;
                }
            }
        }
        /* Extract idom: deepest (max RPO) member of D(b) \ {b}.  Every
         * reachable b != entry has at least the entry in D(b). */
        for (int b = 0; b < total; b++) {
            if (!reach[b]) continue;
            if (b == g->entry) {
                out[b] = g->entry;
                continue;
            }
            const uint64_t *Db = D + (size_t)b * words;
            int best = -1, best_rpo = -1;
            for (size_t w = 0; w < words; w++) {
                uint64_t x = Db[w];
                while (x) {
                    uint64_t low = x & (~x + 1);
                    int d = (int)(w * 64) + __builtin_ctzll(low);
                    x &= x - 1;
                    if (d == b) continue;
                    if (rpo[d] > best_rpo) {
                        best_rpo = rpo[d];
                        best = d;
                    }
                }
            }
            out[b] = best; /* >= 0: the entry is in every D(b) */
        }
    }
    goto done;

fail:
    for (int v = 0; v < total; v++) free(succs ? succs[v] : NULL);
    free(succs);
    free(reach);
    free(succ_cnt);
    free(succ_cur);
    free(rpo);
    free(rpo_block);
    free(dfs_state);
    free(dfs_next);
    free(dfs_stack);
    free(post);
    free(D);
    free(tmp);
    free(wl);
    free(in_wl);
    return false;
done:
    for (int v = 0; v < total; v++) free(succs ? succs[v] : NULL);
    free(succs);
    free(reach);
    free(succ_cnt);
    free(succ_cur);
    free(rpo);
    free(rpo_block);
    free(dfs_state);
    free(dfs_next);
    free(dfs_stack);
    free(post);
    free(D);
    free(tmp);
    free(wl);
    free(in_wl);
    return true;
}

static bool cfg_compute_idom(ZeroCCCFG *cfg, int *out) {
    int n = cfg->block_count;
    if (n == 0) {
        out[0] = -1;
        return true;
    }
    const int **pl = (const int **)malloc(((size_t)n + 1) * sizeof(int *));
    int *pc = (int *)malloc(((size_t)n + 1) * sizeof(int));
    if (!pl || !pc) {
        free(pl);
        free(pc);
        return false;
    }
    for (int b = 0; b < n; b++) {
        pl[b] = cfg->blocks[b].preds;
        pc[b] = cfg->blocks[b].pred_count;
    }
    pl[n] = NULL; /* the forward graph has no synthetic block */
    pc[n] = 0;
    ZeroCCIdomGraph g = { n, 0, pl, pc };
    bool ok = cfg_idom_pass(&g, out);
    free((void *)pl);
    free(pc);
    return ok;
}

static bool cfg_compute_post_idom(ZeroCCCFG *cfg, int *out) {
    int n = cfg->block_count;
    if (n == 0) {
        out[0] = -1;
        return true;
    }
    int X = n; /* synthetic entry above all exits */
    bool ok = false;
    const int **pl = (const int **)calloc((size_t)n + 1, sizeof(int *));
    int *pc = (int *)malloc(((size_t)n + 1) * sizeof(int));
    if (!pl || !pc) {
        free(pl);
        free(pc);
        return false;
    }
    for (int b = 0; b < n; b++) {
        int sc = cfg->blocks[b].succ_count;
        /* Reverse preds of b = original successors, plus X when b is an
         * exit block (the synthetic entry feeds it). */
        int *arr = (int *)malloc(((size_t)sc + 1) * sizeof(int));
        if (!arr) goto done;
        for (int k = 0; k < sc; k++) arr[k] = cfg->blocks[b].succ[k];
        pl[b] = arr;
        if (sc == 0) {
            arr[0] = X;
            pc[b] = 1;
        } else {
            pc[b] = sc;
        }
    }
    pl[n] = NULL; /* X itself has no predecessors (it is the entry) */
    pc[n] = 0;
    ZeroCCIdomGraph g = { n, X, pl, pc };
    ok = cfg_idom_pass(&g, out);
    if (ok) {
        /* A reverse idom of X means "no closer post-dominator exists"
         * (exit blocks, and blocks directly above a fork to several
         * exits): report the block itself. */
        for (int b = 0; b < n; b++) {
            if (out[b] == X) out[b] = b;
        }
    }
done:
    for (int b = 0; b < n; b++) free((void *)pl[b]);
    free((void *)pl);
    free(pc);
    return ok;
}

/* Lazily compute (once per cached snapshot) the idom / post_idom arrays.
 * Both live in the ZeroCCCFG and are freed with it. */
static bool cfg_ensure_idom(ZeroCCCompiler *c, bool postdom, int **slot) {
    if (!c || !cfg_build(c)) return false;
    ZeroCCCFG *cfg = &c->ir.cfg;
    if (*slot) return true;
    int *out = (int *)malloc(((size_t)cfg->block_count + 1) * sizeof(int));
    if (!out) return false;
    bool ok = postdom ? cfg_compute_post_idom(cfg, out)
                      : cfg_compute_idom(cfg, out);
    if (!ok) {
        free(out);
        return false;
    }
    *slot = out;
    return true;
}

const int *cfg_idom(ZeroCCCompiler *c) {
    if (!c) return NULL;
    return cfg_ensure_idom(c, false, &c->ir.cfg.idom)
               ? c->ir.cfg.idom : NULL;
}

const int *cfg_post_idom(ZeroCCCompiler *c) {
    if (!c) return NULL;
    return cfg_ensure_idom(c, true, &c->ir.cfg.post_idom)
               ? c->ir.cfg.post_idom : NULL;
}

/* Walk the idom chain from b up to the entry; true iff a is met.  The
 * chain terminates (idom[entry] == entry, and every other entry points to
 * a strictly earlier RPO block); the step cap is corruption insurance. */
static bool cfg_idom_chain_contains(const int *chain, int a, int b, int nblocks) {
    if (chain[b] < 0) return false;
    int x = b;
    for (int steps = 0; steps <= nblocks + 2; steps++) {
        if (x == a) return true;
        if (x == chain[x]) break; /* reached the root (entry / self) */
        x = chain[x];
        if (x < 0) return false;
    }
    return false;
}

bool cfg_block_dominates(const ZeroCCCFG *cfg, int a, int b) {
    if (!cfg || !cfg->idom) return false;
    if (a < 0 || a >= cfg->block_count || b < 0 || b >= cfg->block_count) {
        return false;
    }
    if (a == b) return true;
    return cfg_idom_chain_contains(cfg->idom, a, b, cfg->block_count);
}

bool cfg_block_post_dominates(const ZeroCCCFG *cfg, int a, int b) {
    if (!cfg || !cfg->post_idom) return false;
    if (a < 0 || a >= cfg->block_count || b < 0 || b >= cfg->block_count) {
        return false;
    }
    if (a == b) return true;
    return cfg_idom_chain_contains(cfg->post_idom, a, b, cfg->block_count);
}

void cfg_dump(ZeroCCCompiler *c, FILE *out) {
    if (!out) return;
    if (!c || !cfg_build(c)) return;
    ZeroCCCFG *cfg = &c->ir.cfg;
    const int *idom = cfg_idom(c);
    const int *pidom = cfg_post_idom(c);
    bool have_dom = (idom && pidom);
    const char *fn_name = "<anon>";
    if (c->syms.function_count > 0 && c->lowering.current_func_idx < c->syms.function_count) {
        fn_name = c->syms.functions[c->lowering.current_func_idx].name;
    }
    fprintf(out, "fn %s\n", fn_name);
    int reachable = 0;
    for (int b = 0; b < cfg->block_count; b++) {
        ZeroCCBlock *blk = &cfg->blocks[b];
        if (blk->reachable) reachable++;
        size_t last = blk->end > blk->start ? blk->end - 1 : blk->start;
        fprintf(out, "bb%d: [%zu..%zu]", b, blk->start, last);
        fprintf(out, " succ=");
        for (int s = 0; s < blk->succ_count; s++) {
            fprintf(out, "%sbb%d", s ? "," : "", blk->succ[s]);
        }
        fprintf(out, " pred=");
        for (int p = 0; p < blk->pred_count; p++) {
            fprintf(out, "%sbb%d", p ? "," : "", blk->preds[p]);
        }
        fprintf(out, " loop_header=%d", (int)blk->is_loop_header);
        if (have_dom) {
            if (idom[b] < 0) {
                fprintf(out, " idom=-");
            } else {
                fprintf(out, " idom=bb%d", idom[b]);
            }
            if (pidom[b] < 0) {
                fprintf(out, " post_idom=-");
            } else {
                fprintf(out, " post_idom=bb%d", pidom[b]);
            }
        }
        fprintf(out, "\n");
    }
    fprintf(out, "loops:\n");
    for (int l = 0; l < cfg->loop_count; l++) {
        fprintf(out, "  bb%d->bb%d\n", cfg->loops[l].backedge_from, cfg->loops[l].header);
    }
    fprintf(out, "%d blocks, %d reachable, %d loops\n",
            cfg->block_count, reachable, cfg->loop_count);
}

/* Sprint 523: reaching-use count for one definition (see cfg.h). */
int cfg_temp_reaching_use_count(ZeroCCCompiler *c, size_t def_idx, uint32_t temp,
                                size_t *first_use_idx, int *first_as_src1) {
    if (first_use_idx) *first_use_idx = (size_t)-1;
    if (first_as_src1) *first_as_src1 = 0;
    if (!c || !zc_temp_is_user(temp) || !cfg_build(c)) return -1;
    ZeroCCCFG *cfg = &c->ir.cfg;
    if (cfg->block_count <= 0) return -1;
    int start_blk = -1;
    for (int b = 0; b < cfg->block_count; b++) {
        if (def_idx >= cfg->blocks[b].start && def_idx < cfg->blocks[b].end) {
            start_blk = b;
            break;
        }
    }
    if (start_blk < 0) return -1;
    char *visited = calloc((size_t)cfg->block_count, 1);
    int *stack = malloc(((size_t)cfg->block_count + 1) * sizeof(int));
    if (!visited || !stack) { free(visited); free(stack); return -1; }
    int sp = 0, total = 0;
    bool start_rescanned = false;
    stack[sp++] = start_blk;
    visited[start_blk] = 1;
    while (sp > 0) {
        int entry = stack[--sp];
        /* A negative entry rescans the start block from its first
         * instruction: a back-edge into it reaches uses textually
         * before the definition (loop-carried reads). */
        int b = entry < 0 ? ~entry : entry;
        ZeroCCBlock *blk = &cfg->blocks[b];
        size_t begin = (entry >= 0 && b == start_blk) ? def_idx + 1 : blk->start;
        size_t end = (entry < 0) ? def_idx : blk->end;
        bool killed = false;
        for (size_t i = begin; i < end; i++) {
            Instr *ins = ir_get(c, i);
            if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD) continue;
            /* Sprint 529: cmpxchg/select carry a third operand temp
             * in imm64 (see opt_adce get_instruction_uses); it is a
             * read like src1/src2 and must block deletion/fusion. */
            bool imm_use = (ins->op == OP_ATOMIC_CMPXCHG ||
                            ins->op == OP_ATOMIC_CMPXCHG_BOOL ||
                            ins->op == OP_V128_SELECT) &&
                           (uint32_t)ins->imm64 == temp;
            /* Sanitizer guards read the checked value in temp_dest. */
            bool guard_use = ins->op == OP_OVF_TRAP && ins->temp_dest == temp;
            if (ins->temp_src1 == temp || ins->temp_src2 == temp || imm_use || guard_use) {
                if (total == 0 && first_use_idx) {
                    *first_use_idx = i;
                    if (first_as_src1) *first_as_src1 = (ins->temp_src1 == temp);
                }
                total += (ins->temp_src1 == temp) + (ins->temp_src2 == temp) +
                         (imm_use ? 1 : 0) + (guard_use ? 1 : 0);
            }
            /* Packed pseudo-op counts are not definitions (529:
             * OP_CALL_INDIRECT packs its arg count like OP_CALL). */
            if (ins->op == OP_CALL || ins->op == OP_CALL_INDIRECT ||
                ins->op == OP_SYSCALL ||
                ins->op == OP_CLONE || ins->op == OP_ASM || ins->op == OP_OVF_TRAP) continue;
            if (ins->temp_dest == temp) { killed = true; break; }
        }
        if (killed || entry < 0) continue;
        for (int s = 0; s < blk->succ_count; s++) {
            int succ = blk->succ[s];
            if (succ < 0 || succ >= cfg->block_count) continue;
            if (!visited[succ]) {
                visited[succ] = 1;
                stack[sp++] = succ;
            } else if (succ == start_blk && !start_rescanned) {
                start_rescanned = true;
                stack[sp++] = ~succ;
            }
        }
    }
    free(visited);
    free(stack);
    return total;
}

/* Sprint 528: see cfg.h. Block-granular, conservative on intra-block
 * order outside the def/use blocks. */
bool cfg_temp_def_observes_use(ZeroCCCompiler *c, size_t def_idx,
                               size_t use_idx, uint32_t temp, int64_t imm) {
    if (!c || !zc_temp_is_user(temp) || !cfg_build(c)) return false;
    ZeroCCCFG *cfg = &c->ir.cfg;
    int def_blk = -1, use_blk = -1;
    for (int b = 0; b < cfg->block_count; b++) {
        if (def_idx >= cfg->blocks[b].start && def_idx < cfg->blocks[b].end)
            def_blk = b;
        if (use_idx >= cfg->blocks[b].start && use_idx < cfg->blocks[b].end)
            use_blk = b;
    }
    if (def_blk < 0 || use_blk < 0) return false;
    if (def_blk == use_blk) {
        /* Re-entry to the block re-executes the def before the use;
         * reaching-use counting already excluded a kill between. */
        return def_idx < use_idx;
    } else if (!cfg_block_dominates(cfg, def_blk, use_blk)) {
        return false;
    }
    char *can_reach_use = calloc((size_t)cfg->block_count, 1);
    char *visited = calloc((size_t)cfg->block_count, 1);
    int *stack = malloc(((size_t)cfg->block_count + 1) * sizeof(int));
    if (!can_reach_use || !visited || !stack) {
        free(can_reach_use); free(visited); free(stack);
        return false;
    }
    int sp = 0;
    stack[sp++] = use_blk;
    can_reach_use[use_blk] = 1;
    while (sp > 0) {
        int b = stack[--sp];
        for (int p = 0; p < cfg->blocks[b].pred_count; p++) {
            int pred = cfg->blocks[b].preds[p];
            /* Paths through the def block re-execute the definition
             * before the use, so they do not carry another def's value. */
            if (pred == def_blk && def_blk != use_blk) continue;
            if (pred >= 0 && pred < cfg->block_count && !can_reach_use[pred]) {
                can_reach_use[pred] = 1;
                stack[sp++] = pred;
            }
        }
    }
    bool ok = true;
    sp = 0;
    stack[sp++] = def_blk;
    visited[def_blk] = 1;
    while (sp > 0 && ok) {
        int b = stack[--sp];
        if (can_reach_use[b]) {
            ZeroCCBlock *blk = &cfg->blocks[b];
            for (size_t i = blk->start; i < blk->end && ok; i++) {
                if (i == def_idx || i == use_idx) continue;
                Instr *ins = ir_get(c, i);
                if (!ins || ins->op == OP_NOP || ins->op == OP_DEAD) continue;
                if (ins->op == OP_CALL || ins->op == OP_CALL_INDIRECT ||
                    ins->op == OP_SYSCALL ||
                    ins->op == OP_CLONE || ins->op == OP_ASM || ins->op == OP_OVF_TRAP) continue;
                if (ins->temp_dest != temp) continue;
                if (ins->op == OP_MOV_IMM && ins->imm64 == imm) continue;
                /* A redefinition in the def block before the def, or
                 * in the use block at/after the use in a block that
                 * cannot loop back, does not reach this use. */
                if (b == def_blk && i < def_idx) continue;
                if (b == use_blk && i > use_idx && def_blk == use_blk) continue;
                if (b == use_blk && i > use_idx) {
                    bool loops_back = false;
                    for (int s = 0; s < cfg->blocks[b].succ_count; s++) {
                        int succ = cfg->blocks[b].succ[s];
                        if (succ >= 0 && succ < cfg->block_count &&
                            can_reach_use[succ]) loops_back = true;
                    }
                    if (!loops_back) continue;
                }
                ok = false;
            }
        }
        for (int s = 0; s < cfg->blocks[b].succ_count; s++) {
            int succ = cfg->blocks[b].succ[s];
            if (succ >= 0 && succ < cfg->block_count && !visited[succ]) {
                visited[succ] = 1;
                stack[sp++] = succ;
            }
        }
    }
    free(can_reach_use);
    free(visited);
    free(stack);
    return ok;
}
