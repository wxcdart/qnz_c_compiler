#ifndef ZERO_CC_IR_IR_VERIFY_H
#define ZERO_CC_IR_IR_VERIFY_H

#include <stddef.h>
#include <stdint.h>

#include "zero_cc/ir/ir.h"

typedef struct ZeroCCCompiler ZeroCCCompiler;

/* IR verifier, off by default.  Enabled by -fverify-ir (or ZC_VERIFY_IR=1).
 * ir_verify_enabled() is cheap; call ir_verify() only when it returns true.
 *
 * Checks the current function's IR:
 *   - every jump / conditional branch targets a label that exists
 *   - no label index is defined twice
 *   - every user temp that is read is written on every path reaching the
 *     read (definite assignment over the function's control-flow graph;
 *     loops are handled to a fixed point, unreachable blocks are ignored,
 *     an indirect jump is treated as targeting every label), and no temp
 *     id is at or beyond the allocator's next id
 * "User temp" is the canonical zc_temp_is_user() predicate; the packed
 * argument count that OP_CALL/OP_SYSCALL/OP_CLONE carry in temp_dest is
 * not mistaken for a temp.
 * On a violation it prints one line per problem to stderr (stage = the
 * pass that just ran, line = source line of the instruction) and aborts
 * with exit status 70.  Returns 0 when clean. */
int ir_verify_enabled(void);
int ir_verify(ZeroCCCompiler *c, const char *stage);

/* Error-returning verifier (Sprint 406, V1 of the hosted-verifier plan).
 * zc_ir_verify never prints, never exits or aborts, and keeps no global state,
 * so a host process can call it on untrusted IR.  It returns 0 when clean,
 * 1 when it found errors, and -1 on an internal failure (out of memory or a
 * limit in ZcIrVerifyOpts): then out holds one record with check_id
 * ZC_V_OOM or ZC_V_LIMIT.  Diagnostics go into a caller-owned array. */
typedef enum {
    ZC_V_NONE = 0,
    ZC_V_OOM,                 /* allocation failed (internal failure, -1) */
    ZC_V_LIMIT,               /* max_instrs or max_temps exceeded (-1) */
    ZC_V_LABEL_DUP,           /* label defined twice */
    ZC_V_LABEL_UNDEFINED,     /* jump or branch to a label that does not exist */
    ZC_V_LABEL_RANGE,         /* label index at or beyond max_labels */
    ZC_V_TEMP_BEYOND,         /* temp id at or beyond next_temp_id */
    ZC_V_TEMP_READ_BEFORE_WRITE, /* read, written on some but not every path */
    ZC_V_TEMP_NEVER_WRITTEN,  /* read, never written */
    ZC_V_SVE_MUST_DEFINE,     /* SVE op must define temp_dest */
    ZC_V_SVE_NO_DEST,         /* SVE op defines no temp but temp_dest is set */
    ZC_V_OP_RANGE,            /* opcode id at or beyond OP__COUNT (not INTERNAL mode) */
    ZC_V_OPERAND_MISSING,     /* signature requires this operand, it is TEMP_NONE (not INTERNAL mode) */
    ZC_V_OPERAND_UNEXPECTED,  /* signature says this operand must be TEMP_NONE, it is set (not INTERNAL mode) */
    ZC_V_CALL_ARGS,           /* OP_CALL argument count disagrees with its operands or OP_CALL_ARG stream (not INTERNAL mode) */
    ZC_V_CALL_ARG_ORPHAN,     /* OP_CALL_ARG not owned by a preceding OP_CALL (not INTERNAL mode) */
    ZC_V_OP_NOT_IN_MODE,      /* opcode is outside the HOSTED_V1 subset (HOSTED_V1 mode only) */
    ZC_V_FALLS_OFF_END,       /* control can run past the last instruction (HOSTED_V1 mode only) */
    ZC_V_WIDTH_RANGE,        /* arithmetic op carries a width outside 0,1,2,4,9,10,12 (not INTERNAL mode) */
    ZC_V_COND_RANGE,         /* COND_SET condition outside 0..5, or cond set on another hosted op */
    ZC_V_IMM_RANGE,          /* hosted immediate/encoding field out of range (HOSTED_V1 only) */
    ZC_V_SYMBOL,             /* hosted symbol immediate is not a valid symbol name (HOSTED_V1 only) */
    ZC_V_FLAGS_RANGE,        /* flags_out/flags_in carries an invalid flag-register sentinel (not INTERNAL mode) */
    ZC_V_PAYLOAD             /* payload on an opcode whose signature declares none (AOT_FULL only; Sprints 1532, 1536) */
} ZcIrCheck;

typedef enum { ZC_VSLOT_NONE = 0, ZC_VSLOT_DEST, ZC_VSLOT_SRC1, ZC_VSLOT_SRC2 } ZcIrSlot;

/* INTERNAL keeps today's relaxed rules (what -fverify-ir runs). AOT_FULL and
 * HOSTED_V1 also check operand shape against ir_opcode_sig.h (Sprint 408): an
 * opcode below OP__COUNT, REQ operands present, NONE operands TEMP_NONE.
 * AOT_FULL additionally enforces payload containment: only an opcode whose
 * signature payload mask carries ZC_SIG_PAYLOAD_CALL (OP_CALL, Sprint 1532)
 * may set call_fp_regs/call_ret_size, and only a row carrying
 * ZC_SIG_PAYLOAD_ALIAS (16 load/store forms + OP_CALL call flags,
 * Sprint 1536) may set alias_group. The
 * HOSTED_V1 additionally checks producer payload encodings (cond/width
 * placement, call-stream fields, symbol immediates, alias-group
 * containment); operand class, call-signature and RET-class checks need
 * declared signatures and live in the zir loader, which runs this
 * verifier on the synthesized stream. */
typedef enum { ZC_VMODE_INTERNAL = 0, ZC_VMODE_AOT_FULL, ZC_VMODE_HOSTED_V1 } ZcIrMode;

typedef struct {
    uint32_t next_temp_id;
    ZcIrMode mode;
    size_t max_instrs;   /* 0 = no limit */
    size_t max_temps;    /* 0 = no limit */
    size_t max_labels;   /* 0 = 65536 (the label_idx range) */
    size_t max_errors;   /* records stored; 0 = the capacity of the list */
    const uint8_t *addr_taken; /* NULL: an indirect jump reaches every label. Else a 65536-entry
                                * table by label_idx: labels marked non-zero, plus the targets
                                * of OP_LEA_LABEL, are the only indirect-jump targets. */
} ZcIrVerifyOpts;

typedef struct {
    size_t instr_index;
    uint16_t opcode_id;
    const char *opcode_name;   /* static string from ir_opcode_name, or NULL */
    ZcIrCheck check_id;
    ZcIrSlot slot;
    uint32_t line;             /* Instr.line */
    char message[160];
} ZcIrDiag;

typedef struct {
    ZcIrDiag *items;           /* caller-owned array */
    size_t cap;                /* capacity of items */
    size_t count;              /* records stored */
    size_t total_errors;       /* all errors found, stored or not */
    int flow_note;             /* flow analysis fell back to whole-function */
    size_t flow_note_after;    /* stored records that precede the note */
    size_t warn_unreachable_blocks; /* warning, not an error: reachable-from-entry analysis found
                                     * blocks with real instructions that no path reaches */
    size_t warn_unreachable_first;  /* instruction index of the first such block */
} ZcIrDiagList;

int zc_ir_verify(const Instr *buf, size_t n, const ZcIrVerifyOpts *opts, ZcIrDiagList *out);

/* Testable core: verify an explicit instruction buffer (a wrapper over
 * zc_ir_verify in INTERNAL mode that keeps the printing and exit behavior).  Returns the number
 * of problems found (0 = clean), printing one line per problem (capped at
 * VERIFY_MAX_REPORTS) to stderr.  Aborts with exit status 70 on OOM. */
int ir_verify_instrs(const Instr *buf, size_t n, uint32_t next_temp_id, const char *stage);
int ir_verify_instrs_marked(const Instr *buf, size_t n, uint32_t next_temp_id, const char *stage, const uint8_t *addr_taken);

#endif
