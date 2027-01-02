#ifndef ZERO_CC_ARMV6M_LOWER_H
#define ZERO_CC_ARMV6M_LOWER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* An isolated A32-to-ARMv6-M integer lowering primitive: ALU (including
 * register shifts and extends), single loads/stores, push/pop and BX/BLX.
 * The caller owns relocations and, with the slot encoders below, branches.
 * On refusal, no instruction is returned. ARMv6-M faults on unaligned
 * accesses, so the caller must only pass naturally aligned ones. Scratch
 * registers are saved just below SP, so no access may target memory below
 * SP (already invalid under AAPCS, where an exception can overwrite it). */
typedef struct {
    uint16_t hw[48];
    size_t count;
} Armv6mSequence;

/* `any_address` makes halfword and word transfers work when misaligned. */
bool zc_armv6m_lower(uint32_t word, bool any_address, Armv6mSequence *result);

/* Fixed-size direct branch or call, so a target can be patched in later.
 * The size depends only on `cond` and `link`: 2 halfwords for an
 * unconditional slot, 3 for a conditional one. `offset` is the byte
 * distance from the first halfword of the slot to the target.
 *
 * Both forms use BL for range (+-16 MB), so LR is CLOBBERED even for a
 * plain branch: the caller must have saved LR in its prologue. False (and
 * no output) for an odd or out-of-range offset, or cond above 14. */
bool zc_armv6m_branch_slot(unsigned cond, int32_t offset, Armv6mSequence *result);

#endif
