#ifndef ZERO_CC_PARSER_CLEANUP_H
#define ZERO_CC_PARSER_CLEANUP_H

#include "zero_cc/parser/parser.h"
#include "zero_cc/types/types.h"

void zero_cc_parse_cleanup_attr(ZeroCCCompiler *c, const char **out);

/* Expand GNU automatic-local cleanups to ordinary calls before semantics. */
bool zero_cc_expand_cleanups(ZeroCCCompiler *c, SemContext *sem,
                             ASTRef body, ZeroCCType return_type, bool has_nested);

#endif
