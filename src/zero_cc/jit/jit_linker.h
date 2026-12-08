/* =========================================================================
 *  jit_linker.h
 *  JIT Engine, ELF64 Object/Executable Emitter, and Linker
 *  ========================================================================= */

#ifndef ZERO_CC_JIT_LINKER_H
#define ZERO_CC_JIT_LINKER_H

#include "zero_cc/types/type_info.h"
/* compile.h (Sprint 114): implementation moved to compile.c; main.c's TU
 * doesn't call its entry points, so it no longer pulls them in. */
#include "zero_cc/jit/compile_unit.h"
#include "zero_cc/jit/execution.h"
#include "zero_cc/jit/elf_emitter.h"

#endif /* ZERO_CC_JIT_LINKER_H */
