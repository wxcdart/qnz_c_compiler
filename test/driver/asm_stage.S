#include <asm_stage_value.h>
#ifndef __ASSEMBLER__
#error expected assembly preprocessing
#endif
#ifdef UNUSED_MACRO
#error the command-line undefine was ignored
#endif

.text
.globl zc_asm_stage_value
.type zc_asm_stage_value,@function
zc_asm_stage_value:
    movl $(ASM_BASE + ASM_ADD),%eax
    ret
.size zc_asm_stage_value,.-zc_asm_stage_value
.section .note.GNU-stack,"",@progbits
