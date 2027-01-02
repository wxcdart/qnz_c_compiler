#ifndef ZERO_CC_ISA_RISCV32_MULDIV_H
#define ZERO_CC_ISA_RISCV32_MULDIV_H

#include <stdbool.h>
#include <stdint.h>
#include "zero_cc/types/symbols.h"

/* RV32 without the M extension (-march=rv32i): returns true when the word was
 * a mul/div/rem and a libgcc helper call was emitted instead. */
bool zc_rv32_muldiv_insn(ZeroCCCompiler *c, uint32_t insn);
/* Around one function's assembly output (no effect on machine code). */
void zc_rv32_muldiv_begin(ZeroCCCompiler *c);
void zc_rv32_muldiv_end(ZeroCCCompiler *c);

#endif
