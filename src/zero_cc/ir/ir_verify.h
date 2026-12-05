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

/* Testable core: verify an explicit instruction buffer.  Returns the number
 * of problems found (0 = clean), printing one line per problem (capped at
 * VERIFY_MAX_REPORTS) to stderr.  Aborts with exit status 70 on OOM. */
int ir_verify_instrs(const Instr *buf, size_t n, uint32_t next_temp_id, const char *stage);

#endif
