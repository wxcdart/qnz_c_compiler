#ifndef ZERO_CC_OPT_ROW_BASE_H
#define ZERO_CC_OPT_ROW_BASE_H

typedef struct ZeroCCCompiler ZeroCCCompiler;

/* Late, scoped LICM for scalar double rows of static two-dimensional arrays. */
void opt_hoist_static_row_base(ZeroCCCompiler *c);

#endif
