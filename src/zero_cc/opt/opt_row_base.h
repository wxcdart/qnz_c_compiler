#ifndef ZERO_CC_OPT_ROW_BASE_H
#define ZERO_CC_OPT_ROW_BASE_H

#include <stdint.h>

/* Register RHS OP_ADD does not use imm64. Private 645-column mark passed
 * to late, allocated x86 emission without changing fallback liveness. */
#define X86_COLUMN_LOAD_ADD INT64_C(0x645647)
#define X86_ROW_LOAD_ADD INT64_C(0x649649)

/* Marked on proven in-range loop-counter SEXT32 ops (latch increment and
 * header compare). SEXT32 does not use imm64, so marking changes neither
 * liveness nor allocation. */
#define X86_COUNTER_INC INT64_C(0x648641)
#define X86_COUNTER_CMP INT64_C(0x648642)

typedef struct ZeroCCCompiler ZeroCCCompiler;

/* Late, scoped LICM for scalar double row/column bases of static arrays. */
void opt_hoist_static_row_base(ZeroCCCompiler *c);

#endif
