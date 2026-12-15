#ifndef ZERO_CC_OPT_EXTEND_H
#define ZERO_CC_OPT_EXTEND_H

typedef struct ZeroCCCompiler ZeroCCCompiler;

/* Sprint 563 (S-F): known sign/zero-extension tracking.  A CFG dataflow
 * proves, per temp, which narrow widths the value is already
 * sign/zero-extended from; explicit SEXT/ZEXT instructions and C99
 * width marks that merely repeat a proven extension are removed. */
void opt_extend_elide(ZeroCCCompiler *c);

#endif /* ZERO_CC_OPT_EXTEND_H */
