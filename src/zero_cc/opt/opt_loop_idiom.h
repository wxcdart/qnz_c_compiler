#ifndef ZERO_CC_OPT_LOOP_IDIOM_H
#define ZERO_CC_OPT_LOOP_IDIOM_H

#include "zero_cc/core/core.h"

/* Prove large, fixed-trip fills or copies of internal arrays and lower
 * them to inline x86-64 string instructions or target-specific byte chunks. */
void opt_loop_idiom(ZeroCCCompiler *c);

/* Check the byte-copy priority shared with the vectorizer. This does not
 * prove IR legality; opt_loop_idiom still checks the whole promoted loop. */
bool opt_loop_idiom_byte_copy_candidate(ZeroCCCompiler *c, const char *src_name,
                                       const char *dst_name, uint64_t bytes);

bool opt_loop_idiom_byte_fill_candidate(ZeroCCCompiler *c, const char *dst_name, uint64_t bytes);

#endif /* ZERO_CC_OPT_LOOP_IDIOM_H */
