#ifndef ZERO_CC_ISA_AARCH32_SOFT_FLOAT_H
#define ZERO_CC_ISA_AARCH32_SOFT_FLOAT_H

#include <stdbool.h>
#include <stdint.h>

/* AArch32 soft float (Joint 15 slice 15e-1). The s registers become words in
 * the current frame and every VFP instruction becomes integer code plus an
 * __aeabi helper call. Floating values cannot cross a call yet. */

struct ZeroCCCompiler;

/* The request rules out an FPU and only an object or assembly file is made. */
bool zc_a32_softfp(const struct ZeroCCCompiler *c);
/* Reserve slots for a function that uses FP, before its frame size is fixed.
 * Starts assembly capture when emitting text. */
void zc_a32_softfp_begin(struct ZeroCCCompiler *c, bool realign);
/* Rewrite captured assembly. Call after the epilogue. */
void zc_a32_softfp_end(struct ZeroCCCompiler *c);
/* A32 word sink: true when insn was a VFP instruction and was replaced. */
bool zc_a32_softfp_insn(struct ZeroCCCompiler *c, uint32_t insn);

#endif
