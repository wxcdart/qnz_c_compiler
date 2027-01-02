#ifndef ZERO_CC_ARMV6M_LOWER_H
#define ZERO_CC_ARMV6M_LOWER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* An isolated A32-to-ARMv6-M integer lowering primitive. The caller owns
 * relocations and control flow. On refusal, no instruction is returned. */
typedef struct {
    uint16_t hw[32];
    size_t count;
} Armv6mSequence;

bool zc_armv6m_lower_alu(uint32_t word, Armv6mSequence *result);

#endif
