#ifndef ZERO_CC_OPT_PAIR64_H
#define ZERO_CC_OPT_PAIR64_H

typedef struct ZeroCCCompiler ZeroCCCompiler;

/* Fold and simplify the 64-bit pair ops (OP_ADD64 family) used on 32-bit
 * targets. Called from opt_fold_constants. No-op when the IR has none. */
void opt_fold_pair64(ZeroCCCompiler *c);

#endif
