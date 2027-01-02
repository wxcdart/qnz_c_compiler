#ifndef ZERO_CC_ARMV6M_LOWER_H
#define ZERO_CC_ARMV6M_LOWER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* An isolated A32-to-ARMv6-M integer lowering primitive: ALU, single
 * loads/stores and push/pop. The caller owns relocations and control flow.
 * On refusal, no instruction is returned. ARMv6-M faults on unaligned
 * accesses, so the caller must only pass naturally aligned ones. Scratch
 * registers are saved just below SP, so no access may target memory below
 * SP (already invalid under AAPCS, where an exception can overwrite it). */
typedef struct {
    uint16_t hw[48];
    size_t count;
} Armv6mSequence;

bool zc_armv6m_lower(uint32_t word, Armv6mSequence *result);

#endif
