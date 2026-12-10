#ifndef ZERO_CC_OPT_LOOP_IDIOM_H
#define ZERO_CC_OPT_LOOP_IDIOM_H

#include "zero_cc/core/core.h"

/* Prove large, fixed-trip fills or copies of internal arrays and lower
 * them to inline x86-64 string instructions when profitable. */
void opt_loop_idiom(ZeroCCCompiler *c);

#endif /* ZERO_CC_OPT_LOOP_IDIOM_H */
