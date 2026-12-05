#ifndef ZERO_CC_VEC_ALIAS_H
#define ZERO_CC_VEC_ALIAS_H
#include <stdbool.h>

/* True when a loop's gather loads may read memory its stores write. The
 * masks hold one bit per TBAA class (zero_cc_tbaa_class_from_op). */
bool vec_gather_aliases_store(unsigned gather_cls, unsigned store_cls);

#endif
