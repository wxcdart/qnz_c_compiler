#ifndef ZERO_CC_PARSER_OPT_PROMOTE_LOCALS_H
#define ZERO_CC_PARSER_OPT_PROMOTE_LOCALS_H

#include <stdbool.h>

/* Forward declaration */
typedef struct ZeroCCCompiler ZeroCCCompiler;

/**
 * Whole-function local slot promotion (Sprint 468, 64-bit speed plan S-B).
 *
 * The existing mem2reg passes handle narrow shapes (one load / one store in
 * a loop with a preheader init, a straight-line forward, a diamond join).
 * This pass promotes every remaining non-address-taken scalar local to one
 * mutable temp for the whole function: each OP_MOV load of the slot becomes
 * a copy from the temp and each OP_MOV_MEM store becomes a copy into it.
 *
 * Eligibility comes from the front end's own symbol table (c->loc.syms):
 * the symbol must be a plain int / pointer / enum / _Bool scalar of at most
 * 8 bytes (4 on 32-bit targets), not a parameter, not static, not volatile
 * or atomic, not VLA, and not address-taken (the lowering pre-scan sets
 * addr_taken on any `&` use). A slot is dropped if ANY other instruction
 * touches its frame offset (LEA, FLOAD/FSTORE, narrow STORE/LOAD forms),
 * which also covers locals of inlined callees and captured variables whose
 * address escapes without the flag.
 */

/**
 * Promote eligible scalar local slots to temps for the current function.
 *
 * @param c Compiler instance
 * @return true when at least one slot was promoted
 */
bool opt_promote_locals(ZeroCCCompiler *c);

/* Late x86-64 promotion for one proven, call-free scalar double recurrence. */
bool opt_promote_fp_accumulator(ZeroCCCompiler *c);

#endif /* ZERO_CC_PARSER_OPT_PROMOTE_LOCALS_H */
