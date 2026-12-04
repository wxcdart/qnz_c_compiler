#ifndef ZERO_CC_IR_IR_VERIFY_H
#define ZERO_CC_IR_IR_VERIFY_H

typedef struct ZeroCCCompiler ZeroCCCompiler;

/* IR verifier, off by default.  Enabled by -fverify-ir (or ZC_VERIFY_IR=1).
 * ir_verify_enabled() is cheap; call ir_verify() only when it returns true.
 *
 * Checks the current function's IR:
 *   - every jump / conditional branch targets a label that exists
 *   - no label index is defined twice
 *   - every user temp that is read is written by some instruction, and no
 *     temp id is at or beyond the allocator's next id
 * On a violation it prints one line per problem to stderr (stage = the
 * pass that just ran, line = source line of the instruction) and aborts
 * with exit status 70.  Returns 0 when clean. */
int ir_verify_enabled(void);
int ir_verify(ZeroCCCompiler *c, const char *stage);

#endif
