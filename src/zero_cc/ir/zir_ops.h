#ifndef ZERO_CC_IR_ZIR_OPS_H
#define ZERO_CC_IR_ZIR_OPS_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/zir_print.h"

/* Producer-op shape table for the zir loader (Sprint 634), mirroring
 * the operand column of tools/verify/hosted_ir_registry.tsv.  The
 * registry checker asserts every producer opcode is named here. */

enum { ZC_NONE = 0, ZC_INT = 1, ZC_FP = 2 };

/* ---- opcode shapes (registry operand column) ---- */

typedef enum {
    ZS_NONE, ZS_IMM, ZS_FIMM, ZS_SYMBOL, ZS_COPY, ZS_BINOP_W, ZS_UNOP_W,
    ZS_CMP, ZS_CMP_ZERO, ZS_COND_SET, ZS_STORE, ZS_LABEL, ZS_JMP,
    ZS_BRANCH, ZS_CALL, ZS_RET, ZS_ADD_IMM, ZS_FBINOP
} ZirShape;

typedef struct {
    const char *name;
    uint16_t op;
    ZirShape shape;
    uint8_t dest_class; /* ZC_*; CALL resolved from callee */
    uint8_t src1_class;
    uint8_t src2_class;
} ZirOpInfo;

static const ZirOpInfo ZIR_OPS[] = {
    {"NOP", OP_NOP, ZS_NONE, ZC_NONE, ZC_NONE, ZC_NONE},
    {"MOV_IMM", OP_MOV_IMM, ZS_IMM, ZC_INT, ZC_NONE, ZC_NONE},
    {"MOV_REG", OP_MOV_REG, ZS_COPY, ZC_INT, ZC_INT, ZC_NONE},
    {"LEA_RIP", OP_LEA_RIP, ZS_SYMBOL, ZC_INT, ZC_NONE, ZC_NONE},
    {"MOV_GLOBAL", OP_MOV_GLOBAL, ZS_SYMBOL, ZC_INT, ZC_NONE, ZC_NONE},
    {"ADD_IMM", OP_ADD_IMM, ZS_ADD_IMM, ZC_INT, ZC_INT, ZC_INT},
    {"SUB_IMM", OP_SUB_IMM, ZS_ADD_IMM, ZC_INT, ZC_INT, ZC_INT},
    {"ADD", OP_ADD, ZS_BINOP_W, ZC_INT, ZC_INT, ZC_INT},
    {"SUB", OP_SUB, ZS_BINOP_W, ZC_INT, ZC_INT, ZC_INT},
    {"MUL", OP_MUL, ZS_BINOP_W, ZC_INT, ZC_INT, ZC_INT},
    {"DIV", OP_DIV, ZS_BINOP_W, ZC_INT, ZC_INT, ZC_INT},
    {"MOD", OP_MOD, ZS_BINOP_W, ZC_INT, ZC_INT, ZC_INT},
    {"NEG", OP_NEG, ZS_UNOP_W, ZC_INT, ZC_INT, ZC_NONE},
    {"AND", OP_AND, ZS_BINOP_W, ZC_INT, ZC_INT, ZC_INT},
    {"OR", OP_OR, ZS_BINOP_W, ZC_INT, ZC_INT, ZC_INT},
    {"XOR", OP_XOR, ZS_BINOP_W, ZC_INT, ZC_INT, ZC_INT},
    {"NOT", OP_NOT, ZS_UNOP_W, ZC_INT, ZC_INT, ZC_NONE},
    {"SHL", OP_SHL, ZS_BINOP_W, ZC_INT, ZC_INT, ZC_INT},
    {"SHR", OP_SHR, ZS_BINOP_W, ZC_INT, ZC_INT, ZC_INT},
    {"SAR", OP_SAR, ZS_BINOP_W, ZC_INT, ZC_INT, ZC_INT},
    {"CMP", OP_CMP, ZS_CMP, ZC_NONE, ZC_INT, ZC_INT},
    {"CMP_ZERO", OP_CMP_ZERO, ZS_CMP_ZERO, ZC_NONE, ZC_INT, ZC_NONE},
    {"COND_SET", OP_COND_SET, ZS_COND_SET, ZC_INT, ZC_NONE, ZC_NONE},
    {"SEXT8", OP_SEXT8, ZS_COPY, ZC_INT, ZC_INT, ZC_NONE},
    {"SEXT16", OP_SEXT16, ZS_COPY, ZC_INT, ZC_INT, ZC_NONE},
    {"SEXT32", OP_SEXT32, ZS_COPY, ZC_INT, ZC_INT, ZC_NONE},
    {"ZEXT8", OP_ZEXT8, ZS_COPY, ZC_INT, ZC_INT, ZC_NONE},
    {"ZEXT16", OP_ZEXT16, ZS_COPY, ZC_INT, ZC_INT, ZC_NONE},
    {"ZEXT32", OP_ZEXT32, ZS_COPY, ZC_INT, ZC_INT, ZC_NONE},
    {"DEREF", OP_DEREF, ZS_COPY, ZC_INT, ZC_INT, ZC_NONE},
    {"LOAD_BYTE", OP_LOAD_BYTE, ZS_COPY, ZC_INT, ZC_INT, ZC_NONE},
    {"LOAD_16", OP_LOAD_16, ZS_COPY, ZC_INT, ZC_INT, ZC_NONE},
    {"LOAD_32", OP_LOAD_32, ZS_COPY, ZC_INT, ZC_INT, ZC_NONE},
    {"STORE_BYTE", OP_STORE_BYTE, ZS_STORE, ZC_NONE, ZC_INT, ZC_INT},
    {"STORE_16", OP_STORE_16, ZS_STORE, ZC_NONE, ZC_INT, ZC_INT},
    {"STORE_32", OP_STORE_32, ZS_STORE, ZC_NONE, ZC_INT, ZC_INT},
    {"STORE_64", OP_STORE_64, ZS_STORE, ZC_NONE, ZC_INT, ZC_INT},
    {"LABEL", OP_LABEL, ZS_LABEL, ZC_NONE, ZC_NONE, ZC_NONE},
    {"JMP", OP_JMP, ZS_JMP, ZC_NONE, ZC_NONE, ZC_NONE},
    {"JE", OP_JE, ZS_BRANCH, ZC_NONE, ZC_INT, ZC_NONE},
    {"JNE", OP_JNE, ZS_BRANCH, ZC_NONE, ZC_INT, ZC_NONE},
    {"CALL", OP_CALL, ZS_CALL, ZC_NONE, ZC_NONE, ZC_NONE},
    {"RET", OP_RET, ZS_RET, ZC_NONE, ZC_NONE, ZC_NONE},
    {"DEAD", OP_DEAD, ZS_NONE, ZC_NONE, ZC_NONE, ZC_NONE},
    {"FMOV_IMM", OP_FMOV_IMM, ZS_FIMM, ZC_FP, ZC_NONE, ZC_NONE},
    {"FMOV", OP_FMOV, ZS_COPY, ZC_FP, ZC_FP, ZC_NONE},
    {"FADD", OP_FADD, ZS_FBINOP, ZC_FP, ZC_FP, ZC_FP},
    {"FSUB", OP_FSUB, ZS_FBINOP, ZC_FP, ZC_FP, ZC_FP},
    {"FMUL", OP_FMUL, ZS_FBINOP, ZC_FP, ZC_FP, ZC_FP},
    {"FDIV", OP_FDIV, ZS_FBINOP, ZC_FP, ZC_FP, ZC_FP},
    {"CVTTSD2SI", OP_CVTTSD2SI, ZS_COPY, ZC_INT, ZC_FP, ZC_NONE},
    {"CVTSI2SD", OP_CVTSI2SD, ZS_COPY, ZC_FP, ZC_INT, ZC_NONE},
    {"VLOADSS", OP_VLOADSS, ZS_COPY, ZC_FP, ZC_INT, ZC_NONE},
    {"VLOADSD", OP_VLOADSD, ZS_COPY, ZC_FP, ZC_INT, ZC_NONE},
    {"VSTORESS", OP_VSTORESS, ZS_STORE, ZC_NONE, ZC_INT, ZC_FP},
    {"VSTORESD", OP_VSTORESD, ZS_STORE, ZC_NONE, ZC_INT, ZC_FP},
    {"CVTSS2SD", OP_CVTSS2SD, ZS_COPY, ZC_FP, ZC_FP, ZC_NONE},
    {"CVTSD2SS", OP_CVTSD2SS, ZS_COPY, ZC_FP, ZC_FP, ZC_NONE},
    {"CVTTSD2SS", OP_CVTTSD2SS, ZS_COPY, ZC_FP, ZC_FP, ZC_NONE},
};

static const char *const ZIR_INTERNAL_OPS[] = {
    "MOV_MEM", "MOV", "LEA", "CALL_ARG", "PARAM_SAVE_INT", "PARAM_SAVE_FP",
    "PARAM_LOAD", "FLOAD", "FSTORE",
};

static const ZirOpInfo *zir_op_lookup(const char *name) {
    for (size_t i = 0; i < sizeof ZIR_OPS / sizeof ZIR_OPS[0]; i++)
        if (strcmp(ZIR_OPS[i].name, name) == 0) return &ZIR_OPS[i];
    return NULL;
}

static bool zir_op_is_internal(const char *name) {
    for (size_t i = 0; i < sizeof ZIR_INTERNAL_OPS / sizeof ZIR_INTERNAL_OPS[0]; i++)
        if (strcmp(ZIR_INTERNAL_OPS[i], name) == 0) return true;
    return false;
}


static inline int zir_type_class(ZcZirType t) {
    if (t == ZC_ZIR_F32 || t == ZC_ZIR_F64) return ZC_FP;
    if (t == ZC_ZIR_VOID) return ZC_NONE;
    return ZC_INT;
}

static inline Instr zir_instr(uint16_t op) {
    Instr in;
    memset(&in, 0, sizeof in);
    in.op = op;
    in.temp_dest = TEMP_NONE;
    in.temp_src1 = TEMP_NONE;
    in.temp_src2 = TEMP_NONE;
    in.flags_out = 0xFF;
    in.flags_in = 0xFF;
    return in;
}


#endif /* ZERO_CC_IR_ZIR_OPS_H */
