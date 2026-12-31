#ifndef ZERO_CC_IR_ASM_SYM_VIS_H
#define ZERO_CC_IR_ASM_SYM_VIS_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "zero_cc/types/type_system.h"

/* Emit text-assembly symbol binding (.globl/.weak) and ELF visibility
 * (.hidden/.protected/.internal) directives (Joint 6.1, Sprint 1505). */
static inline void zc_emit_asm_sym_binding_vis(FILE *out, const char *name,
                                               bool is_static, int is_weak,
                                               uint8_t visibility) {
    if (is_static) return;
    fprintf(out, "\t.%s\t%s\n", is_weak ? "weak" : "globl", name);
    if (visibility == ZC_SYM_VIS_HIDDEN) {
        fprintf(out, "\t.hidden\t%s\n", name);
    } else if (visibility == ZC_SYM_VIS_PROTECTED) {
        fprintf(out, "\t.protected\t%s\n", name);
    } else if (visibility == ZC_SYM_VIS_INTERNAL) {
        fprintf(out, "\t.internal\t%s\n", name);
    }
}

#endif /* ZERO_CC_IR_ASM_SYM_VIS_H */
