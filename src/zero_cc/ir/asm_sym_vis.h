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

/* Darwin spelling: leading underscore, .private_extern for hidden,
 * .weak_definition for weak definitions (Sprint 1596). */
static inline void zc_emit_asm_sym_binding_vis_darwin(FILE *out, const char *name,
                                                      bool is_static, int is_weak,
                                                      uint8_t visibility) {
    if (is_static) return;
    if (visibility == ZC_SYM_VIS_HIDDEN || visibility == ZC_SYM_VIS_INTERNAL)
        fprintf(out, "\t.private_extern\t_%s\n", name);
    fprintf(out, "\t.globl\t_%s\n", name);
    if (is_weak) fprintf(out, "\t.weak_definition\t_%s\n", name);
}

static inline void zc_emit_asm_sym_binding_vis_target(FILE *out, const char *name,
                                                      bool is_static, int is_weak,
                                                      uint8_t visibility, bool is_darwin) {
    if (is_darwin) zc_emit_asm_sym_binding_vis_darwin(out, name, is_static, is_weak, visibility);
    else zc_emit_asm_sym_binding_vis(out, name, is_static, is_weak, visibility);
}

#endif /* ZERO_CC_IR_ASM_SYM_VIS_H */
