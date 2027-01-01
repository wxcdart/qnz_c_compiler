/* Negative suite for the error-returning IR verifier (Sprint 415, V6): each
 * case is a small IR program that must be rejected with a specific check, in
 * the mode that owns the check.  A last group holds programs that must pass,
 * so a verifier that rejects everything cannot satisfy the suite. */
#include <stdio.h>
#include <string.h>
#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/ir_verify.h"

#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#define NT 64
#define T TEMP_NONE
#define MAXI 10

typedef struct {
    const char *name;
    ZcIrMode mode;
    int n;
    Instr in[MAXI];
    int want_rc;          /* 1 error, -1 internal failure, 0 clean */
    ZcIrCheck want;       /* first record's check when rc != 0 */
    size_t max_instrs, max_temps, max_labels;
} Case;

static Instr mk(uint16_t op, uint32_t d, uint32_t s1, uint32_t s2, uint16_t lbl) {
    Instr in;
    memset(&in, 0, sizeof in);
    in.op = op; in.temp_dest = d; in.temp_src1 = s1; in.temp_src2 = s2; in.label_idx = lbl;
    in.flags_out = 0xFF; in.flags_in = 0xFF;
    return in;
}
#define LAB(l)    mk(OP_LABEL, T, T, T, l)
#define JMPL(l)   mk(OP_JMP, T, T, T, l)
#define JEL(l)    mk(OP_JE, T, 20, T, l)   /* the branch reads t20 */
#define IMM(d)    mk(OP_MOV_IMM, d, T, T, 0)
#define ADD(d,a,b) mk(OP_ADD, d, a, b, 0)
static Instr addw(uint32_t d, uint32_t a, uint32_t b, uint8_t w) { Instr in = mk(OP_ADD, d, a, b, 0); in.width = w; return in; }
/* Sprint 1532: stamp the call payload (call_fp_regs/call_ret_size) on an instr. */
static Instr callp(Instr in, uint8_t fp, uint8_t ret) { in.call_fp_regs = fp; in.call_ret_size = ret; return in; }
/* Sprint 1536: stamp the alias payload (alias_group) on an instr. */
static Instr aliasp(Instr in, uint8_t g) { in.alias_group = g; return in; }
/* Sprint 1538: stamp the width payload (width) on an instr. */
static Instr widthp(Instr in, uint8_t w) { in.width = w; return in; }
/* Sprint 1539: stamp the cond payload (cond) on an instr. */
static Instr condp(Instr in, uint8_t cc) { in.cond = cc; return in; }
/* Sprint 1540: stamp the imm64 payload (imm64) on an instr. */
static Instr imm64p(Instr in, int64_t v) { in.imm64 = v; return in; }
#define RET()     mk(OP_RET, T, T, T, 0)

#define INT ZC_VMODE_INTERNAL
#define AOT ZC_VMODE_AOT_FULL
#define HOS ZC_VMODE_HOSTED_V1

int main(void) {
    int failures = 0;
    Case cases[] = {
    /* labels */
    { "jmp to an undefined label", INT, 1, { JMPL(9) }, 1, ZC_V_LABEL_UNDEFINED },
    { "conditional branch to an undefined label", INT, 2, { IMM(20), JEL(9) }, 1, ZC_V_LABEL_UNDEFINED },
    { "undefined label after a valid one", INT, 3, { LAB(1), IMM(20), JMPL(2) }, 1, ZC_V_LABEL_UNDEFINED },
    { "duplicate label, adjacent", INT, 2, { LAB(3), LAB(3) }, 1, ZC_V_LABEL_DUP },
    { "duplicate label, apart", INT, 4, { LAB(3), IMM(20), JMPL(3), LAB(3) }, 1, ZC_V_LABEL_DUP },
    { "label at max_labels", INT, 1, { LAB(20) }, 1, ZC_V_LABEL_RANGE, 0, 0, 20 },
    { "label above max_labels", INT, 1, { LAB(25) }, 1, ZC_V_LABEL_RANGE, 0, 0, 20 },
    /* temps */
    { "read of a temp that is never written", INT, 1, { ADD(21, 30, 31) }, 1, ZC_V_TEMP_NEVER_WRITTEN },
    { "only src2 never written", INT, 2, { IMM(20), ADD(21, 20, 31) }, 1, ZC_V_TEMP_NEVER_WRITTEN },
    { "dest beyond next_temp_id", INT, 1, { IMM(NT + 1) }, 1, ZC_V_TEMP_BEYOND },
    { "dest exactly at next_temp_id", INT, 1, { IMM(NT) }, 1, ZC_V_TEMP_BEYOND },
    { "src beyond next_temp_id", INT, 2, { IMM(20), mk(OP_MOV, 21, NT + 7, T, 0) }, 1, ZC_V_TEMP_BEYOND },
    { "def skipped by a branch", INT, 6, { IMM(20), JEL(1), IMM(21), LAB(1), ADD(22, 21, 21), RET() }, 1, ZC_V_TEMP_READ_BEFORE_WRITE },
    { "def jumped over, so never reached", INT, 5, { JMPL(1), IMM(21), LAB(1), ADD(22, 21, 21), RET() }, 1, ZC_V_TEMP_NEVER_WRITTEN },
    { "use before def in a loop", INT, 5, { LAB(1), ADD(22, 21, 21), IMM(21), JMPL(1), RET() }, 1, ZC_V_TEMP_READ_BEFORE_WRITE },
    { "def in one arm of an if/else", INT, 8, { IMM(20), JEL(1), IMM(21), JMPL(2), LAB(1), LAB(2), ADD(22, 21, 21), RET() }, 1, ZC_V_TEMP_READ_BEFORE_WRITE },
    { "indirect jump reaches an inner label", AOT, 7,
      { mk(OP_LEA_LABEL, 20, T, T, 1), mk(OP_JMP_INDIRECT, T, 20, T, 0), LAB(1), IMM(21), LAB(2), ADD(22, 21, 21), RET() },
      1, ZC_V_TEMP_READ_BEFORE_WRITE },
    { "store of a never written value", INT, 2, { IMM(20), mk(OP_STORE_32, T, 20, 33, 0) }, 1, ZC_V_TEMP_NEVER_WRITTEN },
    { "compare of never written temps", INT, 1, { mk(OP_CMP, T, 40, 41, 0) }, 1, ZC_V_TEMP_NEVER_WRITTEN },
    { "move of a never written temp", INT, 1, { mk(OP_MOV, 21, 35, T, 0) }, 1, ZC_V_TEMP_NEVER_WRITTEN },
    { "MOV_REG of a never written temp", INT, 1, { mk(OP_MOV_REG, 21, 36, T, 0) }, 1, ZC_V_TEMP_NEVER_WRITTEN },
    { "RET of a never written temp", INT, 1, { mk(OP_RET, T, 37, T, 0) }, 1, ZC_V_TEMP_NEVER_WRITTEN },
    /* SVE */
    { "SVE ST1 with a dest", INT, 2, { IMM(20), mk(OP_SVE_ST1, 30, 20, 20, 0) }, 1, ZC_V_SVE_NO_DEST },
    { "SVE LD1 without a dest", INT, 2, { IMM(20), mk(OP_SVE_LD1, T, 20, T, 0) }, 1, ZC_V_SVE_MUST_DEFINE },
    { "SVE ADD without a dest", INT, 2, { IMM(20), mk(OP_SVE_ADD, T, 20, 20, 0) }, 1, ZC_V_SVE_MUST_DEFINE },
    /* opcode and operand shape */
    { "opcode at OP__COUNT", AOT, 1, { mk(OP__COUNT, T, T, T, 0) }, 1, ZC_V_OP_RANGE },
    { "opcode far above OP__COUNT", AOT, 1, { mk(OP__COUNT + 5, T, T, T, 0) }, 1, ZC_V_OP_RANGE },
    { "opcode out of range in HOSTED_V1", HOS, 1, { mk(OP__COUNT + 1, T, T, T, 0) }, 1, ZC_V_OP_RANGE },
    { "ADD without src2", AOT, 2, { IMM(20), mk(OP_ADD, 21, 20, T, 0) }, 1, ZC_V_OPERAND_MISSING },
    { "STORE_32 without src1", AOT, 2, { IMM(20), mk(OP_STORE_32, T, T, 20, 0) }, 1, ZC_V_OPERAND_MISSING },
    { "ADD without dest", AOT, 2, { IMM(20), mk(OP_ADD, T, 20, 20, 0) }, 1, ZC_V_OPERAND_MISSING },
    { "RET with src1", AOT, 2, { IMM(20), mk(OP_RET, T, 20, T, 0) }, 1, ZC_V_OPERAND_UNEXPECTED },
    { "JE with a dest", AOT, 3, { IMM(20), mk(OP_JE, 21, 20, T, 1), LAB(1) }, 1, ZC_V_OPERAND_UNEXPECTED },
    { "STORE_32 with a dest", AOT, 2, { IMM(20), mk(OP_STORE_32, 21, 20, 20, 0) }, 1, ZC_V_OPERAND_UNEXPECTED },
    { "MOV in its frame-slot form with src1", AOT, 2, { IMM(20), mk(OP_MOV, 21, 20, T, 0) }, 1, ZC_V_OPERAND_UNEXPECTED },
    /* Sprint 560: signature rows completed for every opcode; malformed
     * shapes in the previously UNREVIEWED families must be rejected. */
    { "V512 binary op without src2", AOT, 2, { IMM(20), mk(OP_V512_PADDD, 21, 20, T, 0) }, 1, ZC_V_OPERAND_MISSING },
    { "V512 store with a dest", AOT, 2, { IMM(20), mk(OP_V512_STORE, 21, 20, 20, 0) }, 1, ZC_V_OPERAND_UNEXPECTED },
    { "V512 sqrt with src2", AOT, 2, { IMM(20), mk(OP_V512_SQRTPH, 21, 20, 20, 0) }, 1, ZC_V_OPERAND_UNEXPECTED },
    { "SVE reduction with src2", AOT, 2, { IMM(20), mk(OP_SVE_SMINV, 21, 20, 20, 0) }, 1, ZC_V_OPERAND_UNEXPECTED },
    { "RVV store with a dest", AOT, 2, { IMM(20), mk(OP_RVV_VSE, 21, 20, 20, 0) }, 1, ZC_V_OPERAND_UNEXPECTED },
    { "RVV vsetvli without src1", AOT, 1, { mk(OP_RVV_VSETVLI, 21, T, T, 0) }, 1, ZC_V_OPERAND_MISSING },
    { "atomic cmpxchg without src2", AOT, 2, { IMM(20), mk(OP_ATOMIC_CMPXCHG, 21, 20, T, 0) }, 1, ZC_V_OPERAND_MISSING },
    { "mfence with a dest", AOT, 1, { mk(OP_MFENCE, 21, T, T, 0) }, 1, ZC_V_OPERAND_UNEXPECTED },
    { "pair64 add without src2", AOT, 2, { IMM(20), mk(OP_ADD64, 21, 20, T, 0) }, 1, ZC_V_OPERAND_MISSING },
    { "pair64 store with a dest", AOT, 2, { IMM(20), mk(OP_STORE64, 21, 20, 20, 0) }, 1, ZC_V_OPERAND_UNEXPECTED },
    { "kmov kk with a dest", AOT, 1, { mk(OP_KMOVW_KK, 21, T, T, 0) }, 1, ZC_V_OPERAND_UNEXPECTED },
    { "ok: V512 binary op", AOT, 3, { IMM(20), mk(OP_V512_PADDD, 21, 20, 20, 0), RET() }, 0, ZC_V_NONE },
    { "ok: RVV strided store reads dest", AOT, 3, { IMM(20), mk(OP_RVV_VSSE, 20, 20, 20, 0), RET() }, 0, ZC_V_NONE },
    /* calls */
    { "CALL claims 3 args, no CALL_ARG", AOT, 2, { IMM(20), mk(OP_CALL, 3, 20, 20, 0) }, 1, ZC_V_CALL_ARGS },
    { "CALL claims 2 args, one CALL_ARG follows", AOT, 3, { IMM(20), mk(OP_CALL, 2, 20, 20, 0), mk(OP_CALL_ARG, T, 20, T, 0) }, 1, ZC_V_CALL_ARGS },
    { "CALL claims 5 args, one CALL_ARG follows", AOT, 3, { IMM(20), mk(OP_CALL, 5, 20, 20, 0), mk(OP_CALL_ARG, T, 20, T, 0) }, 1, ZC_V_CALL_ARGS },
    { "CALL with 1 arg, extra CALL_ARGs follow", AOT, 4, { IMM(20), mk(OP_CALL, 1, 20, T, 0), mk(OP_CALL_ARG, T, 20, T, 0), mk(OP_CALL_ARG, T, 20, T, 0) }, 1, ZC_V_CALL_ARGS },
    { "CALL_ARG at the start", AOT, 2, { IMM(20), mk(OP_CALL_ARG, T, 20, T, 0) }, 1, ZC_V_CALL_ARG_ORPHAN },
    { "CALL_ARG after a non-call op", AOT, 3, { IMM(20), ADD(21, 20, 20), mk(OP_CALL_ARG, T, 21, T, 0) }, 1, ZC_V_CALL_ARG_ORPHAN },
    { "CALL_ARG after RET", AOT, 3, { IMM(20), RET(), mk(OP_CALL_ARG, T, 20, T, 0) }, 1, ZC_V_CALL_ARG_ORPHAN },
    { "CALL_ARG reads a never written temp", AOT, 3, { IMM(20), mk(OP_CALL, 3, 20, 20, 0), mk(OP_CALL_ARG, T, 50, T, 0) }, 1, ZC_V_TEMP_NEVER_WRITTEN },
    /* HOSTED_V1 */
    { "PUSH is outside the subset", HOS, 2, { mk(OP_PUSH, T, T, T, 0), RET() }, 1, ZC_V_OP_NOT_IN_MODE },
    { "POP is outside the subset", HOS, 2, { mk(OP_POP, T, T, T, 0), RET() }, 1, ZC_V_OP_NOT_IN_MODE },
    { "SVE ADD is outside the subset", HOS, 3, { IMM(20), mk(OP_SVE_ADD, 21, 20, 20, 0), RET() }, 1, ZC_V_OP_NOT_IN_MODE },
    { "falls off the end after MOV_IMM", HOS, 1, { IMM(20) }, 1, ZC_V_FALLS_OFF_END },
    { "falls off the end after a label", HOS, 2, { IMM(20), LAB(1) }, 1, ZC_V_FALLS_OFF_END },
    { "falls off the end after a conditional branch", HOS, 3, { IMM(20), JEL(1), LAB(1) }, 1, ZC_V_FALLS_OFF_END },
    { "falls off the end after trailing DEAD", HOS, 2, { IMM(20), mk(OP_DEAD, T, T, T, 0) }, 1, ZC_V_FALLS_OFF_END },
    { "falls off the end after trailing NOP", HOS, 2, { IMM(20), mk(OP_NOP, T, T, T, 0) }, 1, ZC_V_FALLS_OFF_END },
    { "falls off the end after an ADD", HOS, 2, { IMM(20), ADD(21, 20, 20) }, 1, ZC_V_FALLS_OFF_END },
    /* width encoding of arithmetic results (Sprint 417) */
    { "ADD width 3", AOT, 2, { IMM(20), addw(21, 20, 20, 3) }, 1, ZC_V_WIDTH_RANGE },
    { "ADD width 8 (plain 8 is not an encoding)", AOT, 2, { IMM(20), addw(21, 20, 20, 8) }, 1, ZC_V_WIDTH_RANGE },
    { "ADD width 255", HOS, 3, { IMM(20), addw(21, 20, 20, 255), RET() }, 1, ZC_V_WIDTH_RANGE },
    { "ok: ADD width 4", AOT, 3, { IMM(20), addw(21, 20, 20, 4), RET() }, 0, ZC_V_NONE },
    { "ok: ADD width 12", AOT, 3, { IMM(20), addw(21, 20, 20, 12), RET() }, 0, ZC_V_NONE },
    { "ok: ADD width 3 in INTERNAL mode is not checked", INT, 2, { IMM(20), addw(21, 20, 20, 3) }, 0, ZC_V_NONE },
    /* Sprint 1532: call-payload containment (ZC_V_PAYLOAD, AOT_FULL only).
     * OP_CALL alone declares ZC_SIG_PAYLOAD_CALL; OP_CALL_INDIRECT has no
     * producer and must not carry the fields either. */
    { "ADD with call_fp_regs", AOT, 2, { IMM(20), callp(ADD(21, 20, 20), 2, 0) }, 1, ZC_V_PAYLOAD },
    { "ADD with call_ret_size", AOT, 2, { IMM(20), callp(ADD(21, 20, 20), 0, 16) }, 1, ZC_V_PAYLOAD },
    { "CALL_INDIRECT with call payload", AOT, 3, { IMM(20), callp(mk(OP_CALL_INDIRECT, 1, 20, T, 0), 1, 16), RET() }, 1, ZC_V_PAYLOAD },
    { "CALL_ARG with call payload", AOT, 4, { IMM(20), mk(OP_CALL, 3, 20, 20, 0), callp(mk(OP_CALL_ARG, T, 20, T, 0), 3, 0), RET() }, 1, ZC_V_PAYLOAD },
    { "ok: CALL with call payload", AOT, 2, { callp(mk(OP_CALL, 0, T, T, 0), 2, 16), RET() }, 0, ZC_V_NONE },
    { "ok: ADD call payload in INTERNAL mode is not checked", INT, 3, { IMM(20), callp(ADD(21, 20, 20), 2, 16), RET() }, 0, ZC_V_NONE },
    { "CALL call payload in HOSTED_V1 stays ZC_V_IMM_RANGE", HOS, 2, { callp(mk(OP_CALL, 0, T, T, 0), 2, 0), RET() }, 1, ZC_V_IMM_RANGE },
    /* Sprint 1536: alias-payload containment (ZC_V_PAYLOAD, AOT_FULL only).
     * 17 rows declare ZC_SIG_PAYLOAD_ALIAS: the 16 load/store forms
     * ir_emit restrict-tags plus OP_CALL (call flags in alias_group). */
    { "ADD with alias_group", AOT, 2, { IMM(20), aliasp(ADD(21, 20, 20), 3) }, 1, ZC_V_PAYLOAD },
    { "CALL_INDIRECT with alias_group", AOT, 3, { IMM(20), aliasp(mk(OP_CALL_INDIRECT, 1, 20, T, 0), 1), RET() }, 1, ZC_V_PAYLOAD },
    { "CALL_ARG with alias_group", AOT, 4, { IMM(20), mk(OP_CALL, 3, 20, 20, 0), aliasp(mk(OP_CALL_ARG, T, 20, T, 0), 2), RET() }, 1, ZC_V_PAYLOAD },
    { "ok: DEREF with alias_group", AOT, 3, { IMM(20), aliasp(mk(OP_DEREF, 21, 20, T, 0), 3), RET() }, 0, ZC_V_NONE },
    { "ok: STORE_64 with alias_group", AOT, 3, { IMM(20), aliasp(mk(OP_STORE_64, T, 20, 20, 0), 3), RET() }, 0, ZC_V_NONE },
    { "ok: FLOAD with alias_group", AOT, 2, { aliasp(mk(OP_FLOAD, 21, T, T, 0), 3), RET() }, 0, ZC_V_NONE },
    { "ok: VLOADSS_RAW with alias_group", AOT, 3, { IMM(20), aliasp(mk(OP_VLOADSS_RAW, 21, 20, T, 0), 3), RET() }, 0, ZC_V_NONE },
    { "ok: CALL with alias call flags", AOT, 2, { aliasp(mk(OP_CALL, 0, T, T, 0), 3), RET() }, 0, ZC_V_NONE },
    { "ok: ADD alias_group in INTERNAL mode is not checked", INT, 3, { IMM(20), aliasp(ADD(21, 20, 20), 3), RET() }, 0, ZC_V_NONE },
    { "ADD alias_group in HOSTED_V1 stays ZC_V_IMM_RANGE", HOS, 3, { IMM(20), aliasp(ADD(21, 20, 20), 3), RET() }, 1, ZC_V_IMM_RANGE },
    /* Sprint 1538: width-payload containment (ZC_V_PAYLOAD, AOT_FULL only).
     * 23 rows declare ZC_SIG_PAYLOAD_WIDTH: 13 arithmetic ops, CMP/CMP_ZERO,
     * CALL/CALL_ARG/CALL_RANGE/ASM/ASM_ARG, OVF_TRAP/ASAN_CHECK, JCOND. */
    { "MOV_IMM with width", AOT, 2, { widthp(IMM(20), 4), RET() }, 1, ZC_V_PAYLOAD },
    { "LOAD_32 with width", AOT, 3, { IMM(20), widthp(mk(OP_LOAD_32, 21, 20, T, 0), 4), RET() }, 1, ZC_V_PAYLOAD },
    { "CALL_FPSLOT with width", AOT, 3, { mk(OP_CALL, 0, T, T, 0), widthp(mk(OP_CALL_FPSLOT, T, T, T, 0), 1), RET() }, 1, ZC_V_PAYLOAD },
    { "ok: CALL with width (arg1 is_fp)", AOT, 2, { widthp(mk(OP_CALL, 0, T, T, 0), 1), RET() }, 0, ZC_V_NONE },
    { "ok: OVF_TRAP with width", AOT, 3, { IMM(20), widthp(mk(OP_OVF_TRAP, 20, 20, 20, 0), 4), RET() }, 0, ZC_V_NONE },
    { "ok: JCOND with width (pair marker)", AOT, 4, { IMM(20), widthp(mk(OP_JCOND, T, 20, T, 1), 8), LAB(1), RET() }, 0, ZC_V_NONE },
    { "ok: MOV_IMM width in INTERNAL mode is not checked", INT, 2, { widthp(IMM(20), 4), RET() }, 0, ZC_V_NONE },
    { "MOV_IMM width in HOSTED_V1 stays ZC_V_WIDTH_RANGE", HOS, 2, { widthp(IMM(20), 4), RET() }, 1, ZC_V_WIDTH_RANGE },
    /* Sprint 1539: cond-payload containment (ZC_V_PAYLOAD, AOT_FULL only).
     * 172 rows declare ZC_SIG_PAYLOAD_COND. */
    { "ADD with cond", AOT, 3, { IMM(20), condp(ADD(21, 20, 20), 1), RET() }, 1, ZC_V_PAYLOAD },
    { "MOV_IMM with cond", AOT, 2, { condp(IMM(20), 1), RET() }, 1, ZC_V_PAYLOAD },
    { "MK128 with cond", AOT, 3, { IMM(20), condp(mk(OP_MK128, 21, 20, 20, 0), 1), RET() }, 1, ZC_V_PAYLOAD },
    { "ok: DIV with unsigned cond", AOT, 3, { IMM(20), condp(mk(OP_DIV, 21, 20, 20, 0), 1), RET() }, 0, ZC_V_NONE },
    { "ok: V512_PADDD with mask cond", AOT, 3, { IMM(20), condp(mk(OP_V512_PADDD, 21, 20, 20, 0), 1), RET() }, 0, ZC_V_NONE },
    { "ok: SVE_ADD with predicate cond", AOT, 3, { IMM(20), condp(mk(OP_SVE_ADD, 21, 20, 20, 0), 1), RET() }, 0, ZC_V_NONE },
    { "ok: ADD cond in INTERNAL mode is not checked", INT, 3, { IMM(20), condp(ADD(21, 20, 20), 1), RET() }, 0, ZC_V_NONE },
    { "ADD cond in HOSTED_V1 stays ZC_V_COND_RANGE", HOS, 3, { IMM(20), condp(ADD(21, 20, 20), 1), RET() }, 1, ZC_V_COND_RANGE },
    /* Sprint 1540: imm64-payload containment (ZC_V_PAYLOAD, AOT_FULL only).
     * 97 rows declare ZC_SIG_PAYLOAD_IMM64; all 5 payload bits are now
     * closed so payload == 0 forbids every packed payload field in AOT_FULL. */
    { "MOV_REG with imm64", AOT, 3, { IMM(20), imm64p(mk(OP_MOV_REG, 21, 20, T, 0), 42), RET() }, 1, ZC_V_PAYLOAD },
    { "MUL with imm64", AOT, 3, { IMM(20), imm64p(mk(OP_MUL, 21, 20, 20, 0), 8), RET() }, 1, ZC_V_PAYLOAD },
    { "RET with imm64", AOT, 1, { imm64p(RET(), 1) }, 1, ZC_V_PAYLOAD },
    { "ok: MOV_IMM with imm64", AOT, 2, { imm64p(IMM(20), 123456789LL), RET() }, 0, ZC_V_NONE },
    { "ok: ADD with folded imm64", AOT, 3, { IMM(20), imm64p(ADD(21, 20, 20), 8), RET() }, 0, ZC_V_NONE },
    { "ok: V128_SELECT with mask temp in imm64", AOT, 3, { IMM(20), imm64p(mk(OP_V128_SELECT, 21, 20, 20, 0), 20), RET() }, 0, ZC_V_NONE },
    { "ok: MOV_REG imm64 in INTERNAL mode is not checked", INT, 3, { IMM(20), imm64p(mk(OP_MOV_REG, 21, 20, T, 0), 42), RET() }, 0, ZC_V_NONE },
    /* limits */
    { "more instructions than max_instrs", INT, 4, { IMM(20), IMM(21), IMM(22), IMM(23) }, -1, ZC_V_LIMIT, 3 },
    { "a temp above max_temps", INT, 2, { IMM(20), ADD(21, 20, 20) }, -1, ZC_V_LIMIT, 0, 10 },
    /* programs that must pass */
    { "ok: straight line", AOT, 3, { IMM(20), ADD(21, 20, 20), RET() }, 0, ZC_V_NONE },
    { "ok: loop with the def before the use", AOT, 5, { IMM(21), LAB(1), ADD(22, 21, 21), JMPL(1), RET() }, 0, ZC_V_NONE },
    { "ok: both arms define", AOT, 8, { IMM(20), JEL(1), IMM(21), JMPL(2), LAB(1), IMM(21), LAB(2), ADD(22, 21, 21) }, 0, ZC_V_NONE },
    { "ok: hosted ends with RET", HOS, 2, { IMM(20), RET() }, 0, ZC_V_NONE },
    { "ok: hosted ends with JMP", HOS, 3, { LAB(1), IMM(20), JMPL(1) }, 0, ZC_V_NONE },
    { "ok: call with 3 args and one CALL_ARG", AOT, 4, { IMM(20), mk(OP_CALL, 3, 20, 20, 0), mk(OP_CALL_ARG, T, 20, T, 0), RET() }, 0, ZC_V_NONE },
    { "invalid flags_out sentinel in AOT_FULL", AOT, 2, { { OP_MOV_IMM, 20, T, T, 0, 77, FLAGS_NONE, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, RET() }, 1, ZC_V_FLAGS_RANGE },
    { "legacy 0xFE flags_out rejected in AOT_FULL", AOT, 2, { { OP_MOV_IMM, 20, T, T, 0, 0xFE, FLAGS_NONE, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, RET() }, 1, ZC_V_FLAGS_RANGE },
    { "legacy 0xFE flags_in rejected in AOT_FULL", AOT, 2, { { OP_MOV_IMM, 20, T, T, 0, FLAGS_NONE, 0xFE, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, RET() }, 1, ZC_V_FLAGS_RANGE },
    { "invalid flags_in sentinel in HOSTED_V1", HOS, 2, { { OP_MOV_IMM, 20, T, T, 0, FLAGS_NONE, 0xFE, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, RET() }, 1, ZC_V_FLAGS_RANGE },
};

    int n = (int)(sizeof cases / sizeof cases[0]);
    for (int i = 0; i < n; i++) {
        const Case *c = &cases[i];
        ZcIrDiag items[16];
        ZcIrDiagList l = { items, 16, 0, 0, 0, 0, 0, 0 };
        ZcIrVerifyOpts o = { NT, c->mode, c->max_instrs, c->max_temps, c->max_labels, 0, NULL };
        int rc = zc_ir_verify(c->in, (size_t)c->n, &o, &l);
        int ok = rc == c->want_rc && (rc == 0 ? l.count == 0 : (l.count >= 1 && l.items[0].check_id == c->want));
        if (!ok) {
            failures++;
            printf("  FAIL %2d %s: rc %d (want %d), first check %d (want %d), records %zu\n", i + 1, c->name,
                   rc, c->want_rc, l.count ? (int)l.items[0].check_id : -1, (int)c->want, l.count);
        }
    }
    /* unreachable code is a counted warning, never an error */
    {
        Instr u[4] = { IMM(20), RET(), IMM(21), RET() };
        ZcIrDiag items[4];
        ZcIrDiagList l = { items, 4, 0, 0, 0, 0, 0, 0 };
        ZcIrVerifyOpts o = { NT, AOT, 0, 0, 0, 0, NULL };
        int rc = zc_ir_verify(u, 4, &o, &l);
        if (rc != 0 || l.warn_unreachable_blocks != 1 || l.warn_unreachable_first != 2) {
            failures++;
            printf("  FAIL unreachable warning: rc %d blocks %zu first %zu\n", rc, l.warn_unreachable_blocks, l.warn_unreachable_first);
        }
        Instr r[3] = { IMM(20), LAB(5), RET() };
        ZcIrDiagList l2 = { items, 4, 0, 0, 0, 0, 0, 0 };
        rc = zc_ir_verify(r, 3, &o, &l2);
        if (rc != 0 || l2.warn_unreachable_blocks != 0) {
            failures++;
            printf("  FAIL reachable program warned: rc %d blocks %zu\n", rc, l2.warn_unreachable_blocks);
        }
        n += 2;
    }
    printf("IR verifier negative suite: %d cases, %d failed\n", n, failures);
    return failures ? 1 : 0;
}
