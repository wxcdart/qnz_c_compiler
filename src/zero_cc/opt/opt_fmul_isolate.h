/* opt_fmul_isolate.h - Sprint 638: single-use double load isolation. */
#ifndef ZERO_CC_OPT_FMUL_ISOLATE_H
#define ZERO_CC_OPT_FMUL_ISOLATE_H

#include <stddef.h>
#include "zero_cc/core/core.h"

/* Sprint 638: at x86-64 -O2/-O3, give a proven single-use same-block
 * scalar double load (OP_VLOADSD) whose sole reaching use is the first
 * operand of a scalar double multiply (OP_FMUL) a fresh tagged temp.
 * Temp-ID packing (Sprint 151) can merge the load with an unrelated
 * later value that shares its recycled id; the merged interval then
 * outlives the multiply and the Sprint 561 coalescing preference
 * (live_range.h) correctly refuses it. With the proven def-use edge on
 * its own temp, the existing preference and all allocator safety checks
 * apply unchanged. Returns the number of rewrites (0 when the target,
 * level, CFG or proof allows none). */
size_t opt_fmul_isolate_single_use_loads(ZeroCCCompiler *c);

#endif
