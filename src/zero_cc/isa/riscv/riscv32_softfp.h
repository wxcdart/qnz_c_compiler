#ifndef ZERO_CC_RISCV32_SOFTFP_H
#define ZERO_CC_RISCV32_SOFTFP_H

#include <stdbool.h>
#include <stdint.h>

/* RV32 soft float (Joint 15 slice 15d-1). FP registers become 8-byte slots in
 * the current frame and every FP instruction becomes integer code plus a
 * libgcc-named helper call. Calls follow ilp32. */

struct ZeroCCCompiler;

/* The request rules out an FPU and only an object or assembly file is made. */
bool zc_rv32_softfp(const struct ZeroCCCompiler *c);
/* Switch to the ilp32 convention: no FP argument registers. Call once. */
void zc_rv32_softfp_select(struct ZeroCCCompiler *c);
/* Machine-code path: a non-helper call just returned. */
void zc_rv32_softfp_after_call(struct ZeroCCCompiler *c);
/* Reserve slots for a function that uses FP, before its frame size is fixed.
 * Starts assembly capture when emitting text. */
void zc_rv32_softfp_begin(struct ZeroCCCompiler *c, bool realign);
/* Rewrite captured assembly. Call after the epilogue. */
void zc_rv32_softfp_end(struct ZeroCCCompiler *c);
/* Raw instruction sink: true when insn was an FP instruction and was replaced. */
bool zc_rv32_softfp_insn(struct ZeroCCCompiler *c, uint32_t insn);

#endif
