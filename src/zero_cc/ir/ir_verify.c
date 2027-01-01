/* IR verifier (-fverify-ir).  See ir_verify.h. */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "zero_cc/ir/ir.h"
#include "zero_cc/ir/ir_opcode_sig.h"
#include "zero_cc/ir/ir_verify.h"
#include "zero_cc/types/symbols.h"
#include "zero_cc/types/vregs.h"

#define VERIFY_MAX_REPORTS 20
/* The flow analysis keeps two bitsets per basic block (block-local defs and
 * reaching definitions), each next_temp_id bits.  Past this budget the
 * definedness check falls back to whole-function definedness (with a note)
 * so a pathological function cannot exhaust memory. */
#define VERIFY_FLOW_MAX_BYTES ((size_t)64 * 1024 * 1024)

int ir_verify_enabled(void) {
    static int cached = -1;
    if (cached < 0) {
        const char *e = getenv("ZC_VERIFY_IR");
        cached = (e && *e && *e != '0') ? 1 : 0;
    }
    return cached;
}

/* Opcodes that pack their argument/operand count into temp_dest (remaining
 * args ride in OP_CALL_ARG / OP_ASM_ARG pseudo-instructions); temp_dest is
 * not a temp there. */
static int dest_is_arg_count(uint16_t op) {
    return op == OP_CALL || op == OP_CALL_INDIRECT || op == OP_SYSCALL || op == OP_CLONE || op == OP_ASM;
}

/* Self-xor zeroing idiom (VXORPS v, v, v zeroes the accumulator): a pure
 * definition, the inputs are not semantically read. */
static int is_self_zero(uint16_t op, const Instr *in) {
    if (op != OP_VXORPS && op != OP_V256_VXORPS && op != OP_V512_VXORPS) return 0;
    return in->temp_dest == in->temp_src1 && in->temp_src1 == in->temp_src2;
}

/* OP_ASM_ARG payload semantics (kind in ->cond, operand temp in ->temp_src1):
 * OUT_R defines the temp, IN_R uses it, INOUT_R does both, OUT_M/IN_M carry
 * an address temp that is read. */
static int asm_arg_uses(uint8_t kind) {
    return kind == ZC_ASM_OP_IN_R || kind == ZC_ASM_OP_INOUT_R ||
           kind == ZC_ASM_OP_OUT_M || kind == ZC_ASM_OP_IN_M;
}
static int asm_arg_defines(uint8_t kind) {
    return kind == ZC_ASM_OP_OUT_R || kind == ZC_ASM_OP_INOUT_R;
}

static int op_targets_label(uint16_t op) {
    if (op == OP_JMP_INDIRECT || op == OP_JMP_LABEL) return 0;
    return ir_op_has_flags((Opcode)op, IR_OPF_JMP | IR_OPF_CBRANCH);
}

static int bit_get(const uint64_t *bs, size_t i) { return (int)((bs[i >> 6] >> (i & 63)) & 1u); }
static void bit_set(uint64_t *bs, size_t i) { bs[i >> 6] |= (uint64_t)1 << (i & 63); }

/* SVE operand roles (Sprint 312). Predicates are not temps yet: PTRUE/PFALSE/
 * WHILELT and ST1 define no temp, every other OP_SVE_* defines temp_dest. pred_def
 * and pred_use record the implicit-predicate role for A2; no ordering check is
 * made because svbool_t is a plain value and the emitters materialize P0 themselves. */
static int sve_role(uint16_t op, int *pred_def, int *pred_use) {
    *pred_def = *pred_use = 0;
    switch ((Opcode)op) {
    case OP_SVE_PTRUE: case OP_SVE_PFALSE: case OP_SVE_WHILELT: *pred_def = 1; return 0;
    case OP_SVE_ST1: case OP_SVE_ST1_NARROW: *pred_use = 1; return 0;
    case OP_SVE_PSTORE: *pred_use = 1; return 0;
    case OP_SVE_PLOAD: *pred_def = 1; return 0;
    case OP_SVE_LD1: case OP_SVE_LD1_WIDEN: case OP_SVE_ADD: case OP_SVE_SUB: case OP_SVE_MUL: case OP_SVE_DIV:
    case OP_SVE_CMP: case OP_SVE_ADDV: case OP_SVE_SMINV: case OP_SVE_SMAXV:
    case OP_SVE_UMAXV: case OP_SVE_UMINV:
    case OP_SVE_FMINV: case OP_SVE_FMAXV: *pred_use = 1; return 1;
    case OP_SVE_AND: case OP_SVE_ORR: case OP_SVE_EOR: case OP_SVE_BIC: case OP_SVE_SEL: *pred_use = 1; return 1;
    case OP_SVE_SHIFT: case OP_SVE_MINMAX: case OP_SVE_MLA: case OP_SVE_UNARY: case OP_SVE_MULH: *pred_use = 1; return 1;
    case OP_SVE_REV: case OP_SVE_DUP: return 1;
    case OP_SVE_CNT:
    case OP_SVE_QADD: case OP_SVE_QSUB: return 1;
    default: return -1;
    }
}

/* Record one error in the caller-owned list.  Always counted; stored while
 * there is room (max_store). */
static int width_is_arith(uint16_t op) {
    switch (op) {
        case OP_ADD: case OP_SUB: case OP_MUL: case OP_DIV: case OP_MOD: case OP_AND: case OP_OR:
        case OP_XOR: case OP_SHL: case OP_SHR: case OP_SAR: case OP_NEG: case OP_NOT: return 1;
        default: return 0;
    }
}
static int width_ok(uint8_t w) { return w == 0 || w == 1 || w == 2 || w == 4 || w == 9 || w == 10 || w == 12; }
static int flags_field_ok(uint8_t f, int hosted) {
    if (f == 0 || f == REG_FLAGS || f == FLAGS_NONE) return 1;
    if (!hosted && f == 0xFE) return 1;
    return 0;
}

static int hosted_width_op(uint16_t op) {
    return width_is_arith(op) || op == OP_CMP || op == OP_CMP_ZERO;
}

static int hosted_memory_op(uint16_t op) {
    switch (op) {
        case OP_DEREF: case OP_LOAD_BYTE: case OP_LOAD_16: case OP_LOAD_32:
        case OP_STORE_BYTE: case OP_STORE_16: case OP_STORE_32:
        case OP_STORE_64: case OP_VLOADSS: case OP_VLOADSD:
        case OP_VSTORESS: case OP_VSTORESD:
            return 1;
        default:
            return 0;
    }
}

/* Hosted symbol operands carry a name pointer in imm64 (loader model).
 * Validate it without trusting it: non-null, identifier characters,
 * at most 127 chars.  Existence/kind is the loader's symbol table. */
static int hosted_symbol_ok(int64_t imm64) {
    const char *name = (const char *)(uintptr_t)imm64;
    if (!name || !*name) return 0;
    for (size_t i = 0; name[i]; i++) {
        unsigned char c = (unsigned char)name[i];
        int alpha = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                    c == '_' || c == '.' || c == '$';
        int digit = c >= '0' && c <= '9';
        if (i >= 127 || (!alpha && !(digit && i > 0))) return 0;
    }
    return 1;
}

static void diag_add(ZcIrDiagList *l, size_t max_store, const Instr *buf, size_t i,
                     ZcIrCheck chk, ZcIrSlot slot, const char *fmt, ...) {
    l->total_errors++;
    if (l->count >= max_store) return;
    ZcIrDiag *d = &l->items[l->count++];
    d->instr_index = i;
    d->opcode_id = buf[i].op;
    d->opcode_name = buf[i].op < OP__COUNT ? ir_opcode_name((Opcode)buf[i].op) : NULL;
    d->check_id = chk;
    d->slot = slot;
    d->line = buf[i].line;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(d->message, sizeof d->message, fmt, ap);
    va_end(ap);
}

/* Internal failure: one record in slot 0 (the list always holds at least one
 * record in this case, so out of memory cannot lose the report). */
static void diag_resource(ZcIrDiagList *l, ZcIrCheck chk, const char *msg) {
    l->total_errors = 1;
    l->count = 0;
    if (l->cap == 0) return;
    ZcIrDiag *d = &l->items[0];
    memset(d, 0, sizeof *d);
    d->check_id = chk;
    snprintf(d->message, sizeof d->message, "%s", msg);
    l->count = 1;
}

int zc_ir_verify(const Instr *buf, size_t n, const ZcIrVerifyOpts *opts, ZcIrDiagList *out_list) {
    if (!out_list) return -1;
    out_list->count = out_list->total_errors = out_list->flow_note_after = 0;
    out_list->flow_note = 0;
    out_list->warn_unreachable_blocks = out_list->warn_unreachable_first = 0;
    if (!opts) return -1; /* a missing options block must not pass silently as clean */
    if (!buf || n == 0) return 0;
    const size_t ntemps = opts->next_temp_id > 0 ? (size_t)opts->next_temp_id : 0;
    const size_t max_labels = opts->max_labels ? opts->max_labels : 65536;
    const size_t max_store = (opts->max_errors && opts->max_errors < out_list->cap) ? opts->max_errors : out_list->cap;

    if ((opts->max_instrs && n > opts->max_instrs) || (opts->max_temps && ntemps > opts->max_temps)) {
        diag_resource(out_list, ZC_V_LIMIT, "resource limit: function exceeds max_instrs or max_temps");
        return -1;
    }

    int bad = 0;
#define REPORT(i, CHK, SLOT, ...) do { \
        diag_add(out_list, max_store, buf, (size_t)(i), (CHK), (SLOT), __VA_ARGS__); \
        bad++; } while (0)

    unsigned char *label_seen = NULL, *leader = NULL, *reach = NULL;
    uint8_t *taken = NULL;
    int *label_block = NULL, *block_of = NULL, *label_blocks = NULL, *succ = NULL, *queue = NULL, *pred = NULL;
    size_t *blk_start = NULL, *blk_end = NULL, *succ_off = NULL, *pred_off = NULL, *pred_fill = NULL;
    uint64_t *defs = NULL, *out = NULL, *anydef = NULL, *local = NULL;
    int rc = 0;

    label_seen = calloc(65536, 1);
    label_block = malloc(65536 * sizeof(int));
    leader = calloc(n, 1);
    block_of = malloc(n * sizeof(int));
    if (!label_seen || !label_block || !leader || !block_of) goto oom;
    for (size_t i = 0; i < 65536; i++) label_block[i] = -1;

    /* Operand shape against the signature table (not in INTERNAL mode). Rows
     * with UNSEEN slots carry no rule. */
    if (opts->mode != ZC_VMODE_INTERNAL) {
        static const char *const slot_name[3] = { "dest", "src1", "src2" };
        for (size_t i = 0; i < n; i++) {
            const Instr *in = &buf[i];
            if (in->op == OP_DEAD || in->op == OP_NOP) continue;
            if (in->op >= OP__COUNT) {
                REPORT(i, ZC_V_OP_RANGE, ZC_VSLOT_NONE, "opcode id %u is at or beyond OP__COUNT", (unsigned)in->op);
                continue;
            }
            const ZcOpSig sg = ir_opcode_sig((Opcode)in->op);
            if (opts->mode == ZC_VMODE_HOSTED_V1 && !(sg.modes & ZC_SIG_MODE_HOSTED_V1)) {
                REPORT(i, ZC_V_OP_NOT_IN_MODE, ZC_VSLOT_NONE, "%s: opcode is not in the HOSTED_V1 subset",
                       ir_opcode_name((Opcode)in->op));
                continue;
            }
            const uint8_t rule[3] = { sg.dest, sg.src1, sg.src2 };
            const uint32_t val[3] = { in->temp_dest, in->temp_src1, in->temp_src2 };
            for (int k = 0; k < 3; k++) {
                if (rule[k] == ZC_SIG_REQ && val[k] == TEMP_NONE)
                    REPORT(i, ZC_V_OPERAND_MISSING, (ZcIrSlot)(k + 1), "%s: required %s operand is missing",
                           ir_opcode_name((Opcode)in->op), slot_name[k]);
                else if (rule[k] == ZC_SIG_NONE && val[k] != TEMP_NONE)
                    REPORT(i, ZC_V_OPERAND_UNEXPECTED, (ZcIrSlot)(k + 1), "%s: %s operand must be TEMP_NONE",
                           ir_opcode_name((Opcode)in->op), slot_name[k]);
            }
            /* Sprint 417 (V3b): width encoding of arithmetic results. A per-temp register
             * class rule was tried and dropped: -O0 lowering reuses a temp id across classes. */
            if (width_is_arith(in->op) && !width_ok(in->width))
                REPORT(i, ZC_V_WIDTH_RANGE, ZC_VSLOT_NONE, "%s: width %u is not 0, 1, 2, 4, 9, 10 or 12",
                       ir_opcode_name((Opcode)in->op), (unsigned)in->width);
            if (!flags_field_ok(in->flags_out, opts->mode == ZC_VMODE_HOSTED_V1) ||
                !flags_field_ok(in->flags_in, opts->mode == ZC_VMODE_HOSTED_V1))
                REPORT(i, ZC_V_FLAGS_RANGE, ZC_VSLOT_NONE,
                       "%s: invalid flags_out=%u or flags_in=%u",
                       ir_opcode_name((Opcode)in->op),
                       (unsigned)in->flags_out, (unsigned)in->flags_in);
            /* Sprint 1532 (Joint 6): call-payload containment in AOT_FULL.
             * Every producer of call_fp_regs/call_ret_size anchors on OP_CALL
             * (the only row declaring ZC_SIG_PAYLOAD_CALL); OP_CALL_INDIRECT
             * has no producer and its emitter ignores both fields, so a set
             * field anywhere else is payload escaping its schema. HOSTED_V1
             * keeps its stricter both-must-be-0 rule below (ZC_V_IMM_RANGE),
             * so this check is AOT_FULL-only and never double-reports. */
            if (opts->mode == ZC_VMODE_AOT_FULL &&
                (in->call_fp_regs != 0 || in->call_ret_size != 0) &&
                !(sg.payload & ZC_SIG_PAYLOAD_CALL))
                REPORT(i, ZC_V_PAYLOAD, ZC_VSLOT_NONE,
                       "%s: call payload (call_fp_regs=%u, call_ret_size=%u) "
                       "is only declared on OP_CALL",
                       ir_opcode_name((Opcode)in->op),
                       (unsigned)in->call_fp_regs, (unsigned)in->call_ret_size);
            /* Sprint 1536 (Joint 6): alias-payload containment in AOT_FULL.
             * alias_group producers are ir_emit's restrict tagging (the 16
             * load/store forms declaring ZC_SIG_PAYLOAD_ALIAS), the zir
             * !noalias loader (a subset of those), and OP_CALL's call flags
             * (sibling/ms_abi/fib-lea). A set alias_group anywhere else is
             * payload escaping its schema. HOSTED_V1 keeps its stricter
             * hosted-memory-op rule below (ZC_V_IMM_RANGE), so this check
             * is AOT_FULL-only and never double-reports. */
            if (opts->mode == ZC_VMODE_AOT_FULL &&
                in->alias_group != 0 &&
                !(sg.payload & ZC_SIG_PAYLOAD_ALIAS))
                REPORT(i, ZC_V_PAYLOAD, ZC_VSLOT_NONE,
                       "%s: alias payload (alias_group=%u) is only declared "
                       "on load/store ops and OP_CALL",
                       ir_opcode_name((Opcode)in->op),
                       (unsigned)in->alias_group);
            /* Sprint 1538 (Joint 6): width-payload containment in AOT_FULL.
             * width producers are C99 narrow-width marks on the 13 arithmetic
             * ops and CMP/CMP_ZERO, call/asm metadata (OP_CALL/OP_CALL_ARG/
             * OP_CALL_RANGE/OP_ASM/OP_ASM_ARG), sanitizer check widths
             * (OP_OVF_TRAP/OP_ASAN_CHECK), and OP_JCOND pair-branch markers.
             * HOSTED_V1 keeps its stricter hosted-width-op rule below
             * (ZC_V_WIDTH_RANGE), so this check is AOT_FULL-only and never
             * double-reports. */
            if (opts->mode == ZC_VMODE_AOT_FULL &&
                in->width != 0 &&
                !(sg.payload & ZC_SIG_PAYLOAD_WIDTH))
                REPORT(i, ZC_V_PAYLOAD, ZC_VSLOT_NONE,
                       "%s: width payload (width=%u) is not declared on this "
                       "opcode",
                       ir_opcode_name((Opcode)in->op),
                       (unsigned)in->width);
            /* Sprint 1539 (Joint 6): cond-payload containment in AOT_FULL.
             * cond producers are condition-code/branch ops, unsigned DIV/MOD,
             * call/param/asm/FP metadata, masked V128/V256/V512 ops, and
             * predicated SVE ops. HOSTED_V1 keeps its stricter COND_SET-only
             * rule below (ZC_V_COND_RANGE), so this check is AOT_FULL-only
             * and never double-reports. */
            if (opts->mode == ZC_VMODE_AOT_FULL &&
                in->cond != 0 &&
                !(sg.payload & ZC_SIG_PAYLOAD_COND))
                REPORT(i, ZC_V_PAYLOAD, ZC_VSLOT_NONE,
                       "%s: cond payload (cond=%u) is not declared on this "
                       "opcode",
                       ir_opcode_name((Opcode)in->op),
                       (unsigned)in->cond);
            /* Sprint 1540 (Joint 6): imm64-payload containment in AOT_FULL.
             * Closes all five payload-mask bits (cond/width/alias/call/imm64):
             * an opcode row with payload == 0 may not carry any non-zero
             * packed payload field in AOT_FULL. HOSTED_V1 keeps its stricter
             * producer rules below, and INTERNAL stays unchecked. */
            if (opts->mode == ZC_VMODE_AOT_FULL &&
                in->imm64 != 0 &&
                !(sg.payload & ZC_SIG_PAYLOAD_IMM64))
                REPORT(i, ZC_V_PAYLOAD, ZC_VSLOT_NONE,
                       "%s: imm64 payload (imm64=%lld) is not declared on "
                       "this opcode",
                       ir_opcode_name((Opcode)in->op),
                       (long long)in->imm64);
            if (opts->mode == ZC_VMODE_HOSTED_V1) {
                const char *name = ir_opcode_name((Opcode)in->op);
                if (in->op == OP_COND_SET && in->cond > CC_NE)
                    REPORT(i, ZC_V_COND_RANGE, ZC_VSLOT_NONE,
                           "COND_SET: condition %u is outside 0..5", (unsigned)in->cond);
                else if (in->op != OP_COND_SET && in->cond != 0)
                    REPORT(i, ZC_V_COND_RANGE, ZC_VSLOT_NONE,
                           "%s: cond field must be 0 in hosted IR", name);
                if (!hosted_width_op(in->op) && in->width != 0)
                    REPORT(i, ZC_V_WIDTH_RANGE, ZC_VSLOT_NONE,
                           "%s: width mark is only valid on arithmetic/compare ops", name);
                else if (hosted_width_op(in->op) && !width_ok(in->width) &&
                         !width_is_arith(in->op))
                    REPORT(i, ZC_V_WIDTH_RANGE, ZC_VSLOT_NONE,
                           "%s: width %u is not 0, 1, 2, 4, 9, 10 or 12",
                           name, (unsigned)in->width);
                if (in->alias_group != 0 && !hosted_memory_op(in->op))
                    REPORT(i, ZC_V_IMM_RANGE, ZC_VSLOT_NONE,
                           "%s: alias_group is only valid on load/store ops", name);
                if (in->call_fp_regs != 0 || in->call_ret_size != 0)
                    REPORT(i, ZC_V_IMM_RANGE, ZC_VSLOT_NONE,
                           "%s: call encoding fields must be 0 in hosted IR", name);
                if ((in->op == OP_LEA_RIP || in->op == OP_MOV_GLOBAL ||
                     in->op == OP_CALL) && !hosted_symbol_ok(in->imm64))
                    REPORT(i, ZC_V_SYMBOL, ZC_VSLOT_NONE,
                           "%s: symbol immediate is not a valid symbol name", name);
                if (in->op == OP_CALL &&
                    (in->imm < 0 || in->imm > IR_CALL_MAX_ARGS ||
                     (uint32_t)in->imm != in->temp_dest))
                    REPORT(i, ZC_V_IMM_RANGE, ZC_VSLOT_DEST,
                           "CALL: imm %d disagrees with packed argument count %u",
                           (int)in->imm, (unsigned)in->temp_dest);
                if (in->op == OP_PARAM_LOAD &&
                    (in->imm < 0 || in->imm >= 256))
                    REPORT(i, ZC_V_IMM_RANGE, ZC_VSLOT_NONE,
                           "PARAM_LOAD: parameter index %d is outside 0..255",
                           (int)in->imm);
                if ((in->op == OP_PARAM_SAVE_INT || in->op == OP_PARAM_SAVE_FP ||
                     in->op == OP_MOV || in->op == OP_MOV_MEM ||
                     in->op == OP_LEA || in->op == OP_FLOAD ||
                     in->op == OP_FSTORE) && in->imm < 0)
                    REPORT(i, ZC_V_IMM_RANGE, ZC_VSLOT_NONE,
                           "%s: frame offset %d is negative", name, (int)in->imm);
            }
        }
    }

    /* Call argument stream (not in INTERNAL mode): OP_CALL carries the count
     * in temp_dest, args 0/1 in src1/src2, and exactly count-2 OP_CALL_ARG
     * instructions follow it. Every OP_CALL_ARG belongs to such a call (or to the
     * SYSCALL / CLONE builtins, which use the same stream). */
    if (opts->mode != ZC_VMODE_INTERNAL) {
        size_t owner_end = 0;   /* index one past the last arg slot of the last call */
        for (size_t i = 0; i < n; i++) {
            const Instr *in = &buf[i];
            if (in->op == OP_CALL_ARG || in->op == OP_CALL_FPSLOT || in->op == OP_CALL_RANGE) {
                if (i >= owner_end)
                    REPORT(i, ZC_V_CALL_ARG_ORPHAN, ZC_VSLOT_NONE, "%s is not owned by a preceding CALL", ir_opcode_name((Opcode)in->op));
                continue;
            }
            if (in->op == OP_SYSCALL || in->op == OP_CLONE) {
                /* Same stream, built by the builtin lowering: only ownership is checked. */
                size_t g = 0;
                while (i + 1 + g < n && buf[i + 1 + g].op == OP_CALL_ARG) g++;
                owner_end = i + 1 + g;
                continue;
            }
            if (in->op != OP_CALL) continue;
            uint32_t cnt = in->temp_dest == TEMP_NONE ? 0 : in->temp_dest;
            if (cnt > IR_CALL_MAX_ARGS) {
                REPORT(i, ZC_V_CALL_ARGS, ZC_VSLOT_DEST, "CALL: argument count %u exceeds the limit", (unsigned)cnt);
                continue;
            }
            if ((cnt > 0) != (in->temp_src1 != TEMP_NONE))
                REPORT(i, ZC_V_CALL_ARGS, ZC_VSLOT_SRC1, "CALL: src1 %s for %u arguments", cnt ? "missing" : "set", (unsigned)cnt);
            if ((cnt > 1) != (in->temp_src2 != TEMP_NONE))
                REPORT(i, ZC_V_CALL_ARGS, ZC_VSLOT_SRC2, "CALL: src2 %s for %u arguments", cnt > 1 ? "missing" : "set", (unsigned)cnt);
            size_t want = cnt > 2 ? cnt - 2 : 0, got = 0;
            while (i + 1 + got < n && buf[i + 1 + got].op == OP_CALL_ARG) got++;
            if (got != want)
                REPORT(i, ZC_V_CALL_ARGS, ZC_VSLOT_DEST, "CALL: %u arguments need %u CALL_ARG instructions, found %u",
                       (unsigned)cnt, (unsigned)want, (unsigned)got);
            if (opts->mode == ZC_VMODE_HOSTED_V1) {
                for (size_t a = 0; a < got && a < want; a++) {
                    const Instr *arg = &buf[i + 1 + a];
                    if (arg->imm != (int16_t)(a + 2) || arg->cond != 0 ||
                        arg->width != 0 || arg->alias_group != 0)
                        REPORT(i + 1 + a, ZC_V_IMM_RANGE, ZC_VSLOT_NONE,
                               "CALL_ARG: hosted stream entry %zu must carry imm=%zu "
                               "and zero cond/width/alias_group", a + 2, a + 2);
                }
            }
            size_t meta_end = i + 1 + (got < want ? got : want);
            while (meta_end < n && (buf[meta_end].op == OP_CALL_FPSLOT || buf[meta_end].op == OP_CALL_RANGE))
                meta_end++;
            owner_end = meta_end;
        }
    }

    /* Pass 1: duplicate labels, block leaders. */
    leader[0] = 1;
    for (size_t i = 0; i < n; i++) {
        int pd, pu, r = sve_role(buf[i].op, &pd, &pu);
        if (r < 0) continue;
        int has = buf[i].temp_dest != TEMP_NONE;
        if (r && !has) REPORT(i, ZC_V_SVE_MUST_DEFINE, ZC_VSLOT_DEST, "%s: SVE op must define temp_dest", ir_opcode_name((Opcode)buf[i].op));
        if (!r && has) REPORT(i, ZC_V_SVE_NO_DEST, ZC_VSLOT_DEST, "%s: SVE op defines no temp but temp_dest is set", ir_opcode_name((Opcode)buf[i].op));
    }
    for (size_t i = 0; i < n; i++) {
        const Instr *in = &buf[i];
        if (in->op == OP_DEAD) continue;
        if (in->op == OP_LABEL) {
            if (in->label_idx >= max_labels)
                REPORT(i, ZC_V_LABEL_RANGE, ZC_VSLOT_NONE, "label L%u is at or beyond max_labels %zu", in->label_idx, max_labels);
            if (label_seen[in->label_idx]) REPORT(i, ZC_V_LABEL_DUP, ZC_VSLOT_NONE, "label L%u defined twice", in->label_idx);
            label_seen[in->label_idx] = 1;
            leader[i] = 1;
        }
        if (i + 1 < n &&
            (in->op == OP_JMP_INDIRECT ||
             ir_op_has_flags((Opcode)in->op, IR_OPF_JMP | IR_OPF_CBRANCH | IR_OPF_RET)))
            leader[i + 1] = 1;
    }

    int nblocks = 0;
    for (size_t i = 0; i < n; i++) {
        if (leader[i]) nblocks++;
        block_of[i] = nblocks - 1;
    }
    free(leader); leader = NULL;

    blk_start = malloc((size_t)nblocks * sizeof(size_t));
    blk_end = malloc((size_t)nblocks * sizeof(size_t));
    if (!blk_start || !blk_end) goto oom;
    for (size_t i = 0; i < n; i++) {
        if (i == 0 || block_of[i] != block_of[i - 1]) blk_start[block_of[i]] = i;
        blk_end[block_of[i]] = i;
    }
    for (size_t i = 0; i < n; i++)
        if (buf[i].op == OP_LABEL && label_block[buf[i].label_idx] < 0)
            label_block[buf[i].label_idx] = block_of[i];

    /* Successor edges (CSR).  An indirect jump may target any label. */
    /* Sprint 413: with opts->addr_taken set, an indirect jump reaches only
     * labels whose address is taken: the targets of OP_LEA_LABEL plus the
     * labels the caller marks (static label tables).  NULL keeps every label. */
    if (opts->addr_taken) {
        taken = calloc(65536, 1);
        if (!taken) goto oom;
        for (size_t i = 0; i < n; i++)
            if (buf[i].op == OP_LEA_LABEL) taken[buf[i].label_idx] = 1;
    }
#define ZV_IS_TARGET(i) (buf[i].op == OP_LABEL && (!taken || taken[buf[i].label_idx] || opts->addr_taken[buf[i].label_idx]))
    int n_label_blocks = 0;
    for (size_t i = 0; i < n; i++)
        if (ZV_IS_TARGET(i)) n_label_blocks++;
    label_blocks = malloc((size_t)(n_label_blocks ? n_label_blocks : 1) * sizeof(int));
    if (!label_blocks) goto oom;
    n_label_blocks = 0;
    for (size_t i = 0; i < n; i++)
        if (ZV_IS_TARGET(i)) label_blocks[n_label_blocks++] = block_of[i];
    free(taken); taken = NULL;
#undef ZV_IS_TARGET

    succ_off = calloc((size_t)nblocks + 1, sizeof(size_t));
    if (!succ_off) goto oom;
    for (int b = 0; b < nblocks; b++) {
        const Instr *e = &buf[blk_end[b]];
        size_t cnt = 0;
        if (e->op == OP_JMP_INDIRECT) cnt = (size_t)n_label_blocks;
        else if (ir_op_has_flags((Opcode)e->op, IR_OPF_CBRANCH)) {
            cnt = (label_block[e->label_idx] >= 0) ? 1 : 0;
            if (b + 1 < nblocks) cnt++;
        } else if (ir_op_has_flags((Opcode)e->op, IR_OPF_JMP)) {
            cnt = (label_block[e->label_idx] >= 0) ? 1 : 0;
        } else if (ir_op_has_flags((Opcode)e->op, IR_OPF_RET)) {
            cnt = 0;
        } else if (b + 1 < nblocks) cnt = 1;
        /* asm-goto: edges to each OP_ASM_LABEL target mid-block */
        for (size_t i = blk_start[b]; i <= blk_end[b]; i++) {
            const Instr *a = &buf[i];
            if (a->op != OP_ASM || !((a->cond >> 1) & 1)) continue;
            size_t ops = a->temp_dest > 16 ? 16 : a->temp_dest;
            size_t nlbl = a->width > 8 ? 8 : a->width;
            for (size_t g = 0; g < nlbl; g++) {
                size_t idx = i + 1 + ops + g;
                if (idx < n && buf[idx].op == OP_ASM_LABEL &&
                    label_block[buf[idx].label_idx] >= 0) cnt++;
            }
        }
        succ_off[b + 1] = succ_off[b] + cnt;
    }
    succ = malloc((succ_off[nblocks] ? succ_off[nblocks] : 1) * sizeof(int));
    if (!succ) goto oom;
    for (int b = 0; b < nblocks; b++) {
        const Instr *e = &buf[blk_end[b]];
        size_t at = succ_off[b];
        if (e->op == OP_JMP_INDIRECT) {
            for (int k = 0; k < n_label_blocks; k++) succ[at++] = label_blocks[k];
        } else if (ir_op_has_flags((Opcode)e->op, IR_OPF_CBRANCH)) {
            if (label_block[e->label_idx] >= 0) succ[at++] = label_block[e->label_idx];
            if (b + 1 < nblocks) succ[at++] = b + 1;
        } else if (ir_op_has_flags((Opcode)e->op, IR_OPF_JMP)) {
            if (label_block[e->label_idx] >= 0) succ[at++] = label_block[e->label_idx];
        } else if (ir_op_has_flags((Opcode)e->op, IR_OPF_RET)) {
            /* no successors */
        } else if (b + 1 < nblocks) succ[at++] = b + 1;
        for (size_t i = blk_start[b]; i <= blk_end[b]; i++) {
            const Instr *a = &buf[i];
            if (a->op != OP_ASM || !((a->cond >> 1) & 1)) continue;
            size_t ops = a->temp_dest > 16 ? 16 : a->temp_dest;
            size_t nlbl = a->width > 8 ? 8 : a->width;
            for (size_t g = 0; g < nlbl; g++) {
                size_t idx = i + 1 + ops + g;
                if (idx < n && buf[idx].op == OP_ASM_LABEL &&
                    label_block[buf[idx].label_idx] >= 0)
                    succ[at++] = label_block[buf[idx].label_idx];
            }
        }
    }

    /* Reachability from the entry block; unreachable code is not checked for
     * definedness (it cannot execute) and does not constrain reachable code. */
    reach = calloc((size_t)nblocks, 1);
    queue = malloc((size_t)nblocks * sizeof(int));
    if (!reach || !queue) goto oom;
    size_t qh = 0, qt = 0;
    reach[0] = 1; queue[qt++] = 0;
    while (qh < qt) {
        int b = queue[qh++];
        for (size_t s = succ_off[b]; s < succ_off[b + 1]; s++)
            if (!reach[succ[s]]) { reach[succ[s]] = 1; queue[qt++] = succ[s]; }
    }
    free(queue); queue = NULL;

    /* Unreachable code is a warning (counted, never an error). Blocks holding
     * only labels, NOP or DEAD are not counted. */
    for (int b = 0; b < nblocks; b++) {
        if (reach[b]) continue;
        for (size_t i = blk_start[b]; i <= blk_end[b]; i++) {
            if (buf[i].op == OP_DEAD || buf[i].op == OP_NOP || buf[i].op == OP_LABEL) continue;
            if (!out_list->warn_unreachable_blocks++) out_list->warn_unreachable_first = i;
            break;
        }
    }

    /* Fall off the end (HOSTED_V1 only): the last block, when reachable, must
     * finish with RET or an unconditional jump. Trailing DEAD/NOP are skipped.
     * AOT_FULL and INTERNAL allow it: today's lowering ends every function
     * with its exit label and leaves the epilogue to the backend. */
    if (opts->mode == ZC_VMODE_HOSTED_V1 && nblocks > 0 && reach[nblocks - 1]) {
        size_t e = blk_end[nblocks - 1];
        while (e > blk_start[nblocks - 1] && (buf[e].op == OP_DEAD || buf[e].op == OP_NOP)) e--;
        const Instr *le = &buf[e];
        int ends = le->op == OP_JMP_INDIRECT ||
                   (le->op < OP__COUNT && ir_op_has_flags((Opcode)le->op, IR_OPF_RET)) ||
                   (le->op < OP__COUNT && ir_op_has_flags((Opcode)le->op, IR_OPF_JMP) &&
                    !ir_op_has_flags((Opcode)le->op, IR_OPF_CBRANCH));
        if (!ends)
            REPORT(e, ZC_V_FALLS_OFF_END, ZC_VSLOT_NONE, "control can run past the last instruction (%s)",
                   le->op < OP__COUNT ? ir_opcode_name((Opcode)le->op) : "?");
    }

    /* Predecessor lists (reachable endpoints only). */
    pred_off = calloc((size_t)nblocks + 1, sizeof(size_t));
    if (!pred_off) goto oom;
    for (int b = 0; b < nblocks; b++) {
        if (!reach[b]) continue;
        for (size_t s = succ_off[b]; s < succ_off[b + 1]; s++)
            if (reach[succ[s]]) pred_off[succ[s] + 1]++;
    }
    for (int b = 0; b < nblocks; b++) pred_off[b + 1] += pred_off[b];
    pred = malloc((pred_off[nblocks] ? pred_off[nblocks] : 1) * sizeof(int));
    pred_fill = calloc((size_t)nblocks, sizeof(size_t));
    if (!pred || !pred_fill) goto oom;
    for (int b = 0; b < nblocks; b++) {
        if (!reach[b]) continue;
        for (size_t s = succ_off[b]; s < succ_off[b + 1]; s++)
            if (reach[succ[s]]) pred[pred_off[succ[s]] + pred_fill[succ[s]]++] = b;
    }
    free(pred_fill); pred_fill = NULL;

    /* Definite-assignment analysis: OUT[b] = defs[b] u intersection of
     * OUT[pred]; a read of a temp not in the reaching set is reported. */
    const size_t nwords = (ntemps + 63) / 64;
    const int flow_ok = nwords > 0 &&
        (size_t)nblocks * nwords * 2 * sizeof(uint64_t) <= VERIFY_FLOW_MAX_BYTES;
    if (flow_ok) {
        defs = calloc((size_t)nblocks * nwords, sizeof(uint64_t));
        out = malloc((size_t)nblocks * nwords * sizeof(uint64_t));
        local = malloc(nwords * sizeof(uint64_t));
        /* Definite assignment is a must-analysis: iterate DOWN from TOP
         * (everything defined) to the greatest fixed point.  Starting from
         * empty would drop loop-carried definitions at back-edge merges. */
        if (out) memset(out, 0xFF, (size_t)nblocks * nwords * sizeof(uint64_t));
    }
    anydef = calloc(nwords ? nwords : 1, sizeof(uint64_t));
    if ((flow_ok && (!defs || !out || !local)) || !anydef) goto oom;
    if (!flow_ok && nwords > 0) {
        out_list->flow_note = 1;
        out_list->flow_note_after = out_list->count;
    }

    for (int b = 0; b < nblocks; b++) {
        if (!reach[b]) continue;
        for (size_t i = blk_start[b]; i <= blk_end[b]; i++) {
            const Instr *in = &buf[i];
            if (in->op == OP_DEAD || in->op == OP_NOP) continue;
            if (in->op == OP_ASM_ARG && asm_arg_defines(in->cond) &&
                zc_temp_is_user(in->temp_src1) && in->temp_src1 < ntemps) {
                bit_set(anydef, in->temp_src1);
                if (flow_ok) bit_set(defs + (size_t)b * nwords, in->temp_src1);
            }
            uint32_t t = in->temp_dest;
            if (zc_temp_is_user(t) && !dest_is_arg_count(in->op) && t < ntemps) {
                bit_set(anydef, t);
                if (flow_ok) bit_set(defs + (size_t)b * nwords, t);
            }
        }
    }

    if (flow_ok) {
        int changed = 1;
        while (changed) {
            changed = 0;
            for (int b = 0; b < nblocks; b++) {
                if (!reach[b]) continue;
                uint64_t *outb = out + (size_t)b * nwords;
                /* local = intersection of reachable preds' OUT; the entry
                 * block has an implicit empty incoming set (first entry
                 * provides no definitions). */
                int first = (b == 0) ? 0 : 1;
                if (b == 0) memset(local, 0, nwords * sizeof(uint64_t));
                for (size_t p = pred_off[b]; p < pred_off[b + 1]; p++) {
                    const uint64_t *outp = out + (size_t)pred[p] * nwords;
                    if (first) { memcpy(local, outp, nwords * sizeof(uint64_t)); first = 0; }
                    else for (size_t w = 0; w < nwords; w++) local[w] &= outp[w];
                }
                if (first) memset(local, 0, nwords * sizeof(uint64_t));
                const uint64_t *defsb = defs + (size_t)b * nwords;
                for (size_t w = 0; w < nwords; w++) {
                    uint64_t v = local[w] | defsb[w];
                    if (v != outb[w]) { outb[w] = v; changed = 1; }
                }
            }
        }
    }

    /* Per-instruction checks. */
    for (int b = 0; b < nblocks; b++) {
        if (flow_ok) {
            if (!reach[b]) continue;
            int first = (b == 0) ? 0 : 1;
            if (b == 0) memset(local, 0, nwords * sizeof(uint64_t));
            for (size_t p = pred_off[b]; p < pred_off[b + 1]; p++) {
                const uint64_t *outp = out + (size_t)pred[p] * nwords;
                if (first) { memcpy(local, outp, nwords * sizeof(uint64_t)); first = 0; }
                else for (size_t w = 0; w < nwords; w++) local[w] &= outp[w];
            }
            if (first) memset(local, 0, nwords * sizeof(uint64_t));
        }
        for (size_t i = blk_start[b]; i <= blk_end[b]; i++) {
            const Instr *in = &buf[i];
            if (in->op == OP_DEAD || in->op == OP_NOP) continue;
            if (op_targets_label(in->op) && !label_seen[in->label_idx])
                REPORT(i, ZC_V_LABEL_UNDEFINED, ZC_VSLOT_NONE, "%s targets undefined label L%u", ir_opcode_name((Opcode)in->op), in->label_idx);
            if (in->op == OP_ASM_ARG) {
                /* kind-carrying payload: temp_src1 semantics depend on kind */
                uint32_t t = in->temp_src1;
                if (zc_temp_is_user(t)) {
                    if (t >= ntemps)
                        REPORT(i, ZC_V_TEMP_BEYOND, ZC_VSLOT_SRC1, "ASM_ARG: temp t%u is beyond next_temp_id %zu", t, ntemps);
                    else if (asm_arg_uses(in->cond) && flow_ok && !bit_get(local, t)) {
                        if (bit_get(anydef, t))
                            REPORT(i, ZC_V_TEMP_READ_BEFORE_WRITE, ZC_VSLOT_SRC1, "ASM_ARG: temp t%u is read before being written on every path", t);
                        else
                            REPORT(i, ZC_V_TEMP_NEVER_WRITTEN, ZC_VSLOT_SRC1, "ASM_ARG: temp t%u is read but never written", t);
                    } else if (asm_arg_uses(in->cond) && !flow_ok && !bit_get(anydef, t)) {
                        REPORT(i, ZC_V_TEMP_NEVER_WRITTEN, ZC_VSLOT_SRC1, "ASM_ARG: temp t%u is read but never written", t);
                    }
                    if (asm_arg_defines(in->cond) && t < ntemps && flow_ok) bit_set(local, t);
                }
                continue;
            }
            const uint32_t srcs[2] = { in->temp_src1, in->temp_src2 };
            for (int k = 0; k < 2 && !is_self_zero(in->op, in); k++) {
                uint32_t t = srcs[k];
                if (!zc_temp_is_user(t)) continue;
                if (t >= ntemps) { REPORT(i, ZC_V_TEMP_BEYOND, k ? ZC_VSLOT_SRC2 : ZC_VSLOT_SRC1, "%s: temp t%u is beyond next_temp_id %zu", ir_opcode_name((Opcode)in->op), t, ntemps); continue; }
                if (flow_ok) {
                    if (!bit_get(local, t)) {
                        if (bit_get(anydef, t))
                            REPORT(i, ZC_V_TEMP_READ_BEFORE_WRITE, k ? ZC_VSLOT_SRC2 : ZC_VSLOT_SRC1, "%s: temp t%u is read before being written on every path", ir_opcode_name((Opcode)in->op), t);
                        else
                            REPORT(i, ZC_V_TEMP_NEVER_WRITTEN, k ? ZC_VSLOT_SRC2 : ZC_VSLOT_SRC1, "%s: temp t%u is read but never written", ir_opcode_name((Opcode)in->op), t);
                    }
                } else if (!bit_get(anydef, t)) {
                    REPORT(i, ZC_V_TEMP_NEVER_WRITTEN, k ? ZC_VSLOT_SRC2 : ZC_VSLOT_SRC1, "%s: temp t%u is read but never written", ir_opcode_name((Opcode)in->op), t);
                }
            }
            uint32_t t = in->temp_dest;
            if (!zc_temp_is_user(t) || dest_is_arg_count(in->op)) continue;
            if (t >= ntemps) { REPORT(i, ZC_V_TEMP_BEYOND, ZC_VSLOT_DEST, "%s: temp t%u is beyond next_temp_id %zu", ir_opcode_name((Opcode)in->op), t, ntemps); continue; }
            if (flow_ok) bit_set(local, t);
        }
    }
    goto done;
oom:
    diag_resource(out_list, ZC_V_OOM, "out of memory; cannot verify");
    rc = -1;
done:
#undef REPORT
    free(taken);
    free(label_seen);
    free(label_block);
    free(block_of);
    free(blk_start);
    free(blk_end);
    free(label_blocks);
    free(succ_off);
    free(succ);
    free(reach);
    free(pred_off);
    free(pred);
    free(defs);
    free(out);
    free(anydef);
    free(local);
    free(queue);
    free(pred_fill);
    free(leader);
    if (rc < 0) return rc;
    return bad ? 1 : 0;
}

/* Today's behavior, unchanged: print up to VERIFY_MAX_REPORTS lines to stderr,
 * exit(70) on out of memory, return the number of problems. */
int ir_verify_instrs_marked(const Instr *buf, size_t n, uint32_t next_temp_id, const char *stage, const uint8_t *addr_taken) {
    if (!buf || n == 0) return 0;
    ZcIrDiag items[VERIFY_MAX_REPORTS];
    ZcIrDiagList list = { items, VERIFY_MAX_REPORTS, 0, 0, 0, 0, 0, 0 };
    /* ZC_VERIFY_IR_MODE=aot or =hosted selects AOT_FULL or HOSTED_V1 for -fverify-ir (an
     * opt-in used by the held-out corpus gate); unset keeps today's rules. */
    const char *m = getenv("ZC_VERIFY_IR_MODE");
    ZcIrVerifyOpts opts = { next_temp_id, (m && strcmp(m, "hosted") == 0) ? ZC_VMODE_HOSTED_V1 : (m && strcmp(m, "aot") == 0) ? ZC_VMODE_AOT_FULL : ZC_VMODE_INTERNAL, 0, 0, 0, 0, addr_taken };
    if (zc_ir_verify(buf, n, &opts, &list) < 0) {
        fprintf(stderr, "ir-verify[%s]: out of memory; cannot verify\n", stage);
        exit(70);
    }
    for (size_t k = 0; k <= list.count; k++) {
        if (list.flow_note && list.flow_note_after == k)
            fprintf(stderr, "ir-verify-note[%s]: function too large for flow analysis; "
                    "definedness check is whole-function only\n", stage);
        if (k < list.count)
            fprintf(stderr, "ir-verify[%s]: instr %zu (line %u): %s\n", stage,
                    items[k].instr_index, items[k].line, items[k].message);
    }
    return (int)list.total_errors;
}

int ir_verify_instrs(const Instr *buf, size_t n, uint32_t next_temp_id, const char *stage) {
    return ir_verify_instrs_marked(buf, n, next_temp_id, stage, NULL);
}

int ir_verify(ZeroCCCompiler *c, const char *stage) {
    const Instr *buf = ir_get_buffer(c);
    size_t n = ir_get_count(c);
    if (!buf || n == 0) return 0;
    uint32_t ntemps = c->ir.next_temp_id > 0 ? (uint32_t)c->ir.next_temp_id : 0;
    /* Labels whose address a static table holds (kind 5: &&l, kind 6: &&l1 - &&l2)
     * are indirect-jump targets that no OP_LEA_LABEL shows.  Names are matched
     * against this function's user labels; the relocs are still unresolved here. */
    uint8_t *taken = calloc(65536, 1);
    if (taken) {
        for (size_t r = 0; r < c->out.data_reloc_count; r++) {
            const ZeroCCDataReloc *dr = &c->out.data_relocs[r];
            if (dr->target_kind != 5 && dr->target_kind != 6) continue;
            for (int u = 0; u < c->label_patcher.user_label_count; u++) {
                const char *nm = c->label_patcher.user_labels[u].name;
                size_t len = strlen(nm);
                const char *e = dr->target_extern_name;
                if (dr->target_kind == 5 ? strcmp(e, nm) == 0
                                         : (strncmp(e, nm, len) == 0 && (e[len] == ' ' || e[len] == 0)) ||
                                           (strlen(e) > len + 3 && strcmp(e + strlen(e) - len, nm) == 0))
                    taken[c->label_patcher.user_labels[u].ir_label] = 1;
            }
        }
    }
    int bad = ir_verify_instrs_marked(buf, n, ntemps, stage, taken);
    free(taken);
    if (bad) {
        fprintf(stderr, "ir-verify[%s]: %d problem(s)\n", stage, bad);
        if (getenv("ZC_VERIFY_IR_DUMP")) ir_dump(c, stderr);
        exit(70);
    }
    return 0;
}
