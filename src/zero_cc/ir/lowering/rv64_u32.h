#ifndef ZERO_CC_LOWERING_RV64_U32_H
#define ZERO_CC_LOWERING_RV64_U32_H

/* The RV64 psABI widens every 32-bit scalar to 64 bits by sign extension,
 * `uint32_t` included. ZeroCC keeps unsigned values zero-extended inside a
 * function, so arguments and return values are widened at the boundary. */

#include "zero_cc/core/core.h"
#include "zero_cc/ir/ir_emitter.h"

/* `formal` is the declared parameter or return type; NULL for an argument
 * with none (variadic tail or `()` call), whose own type `actual` governs. */
static inline bool zc_rv64_is_u32(const ZeroCCCompiler *c, const ZeroCCType *formal,
                                  const TypeInfo *actual) {
    if (c->tgt.isa != ISA_RISCV64) return false;
    if (formal) return formal->tag == TYPE_UINT32 && !formal->is_complex && !formal->is_decimal;
    return actual && type_is_integer(actual) && type_is_unsigned(actual) &&
           type_size(actual) == 4;
}

/* Called at the function's single exit, which every return path reaches. */
static inline void zc_rv64_widen_u32_result(ZeroCCCompiler *c, const ZeroCCType *ret) {
    if (zc_rv64_is_u32(c, ret, NULL)) ir_emit_sext(c, VREG_0, 4);
}

#endif /* ZERO_CC_LOWERING_RV64_U32_H */
