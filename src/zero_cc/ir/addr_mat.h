#ifndef ZERO_CC_IR_ADDR_MAT_H
#define ZERO_CC_IR_ADDR_MAT_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "zero_cc/types/types.h"
#include "zero_cc/types/global_vars.h"
#include "zero_cc/types/symbol_mgmt.h"
#include "zero_cc/isa/isa_backend.h"

/* Joint 10 Stage 1 (Sprint 1509): single address-materialization and
 * local-binding classification consumed by the optimizer and both
 * (raw and text) emitters.
 *
 * Stage 1 PIC-lite contract (-fno-semantic-interposition semantics):
 *   - static, hidden, protected, internal, and strong TU-defined symbols
 *     bind locally -> RIP-relative (leaq sym(%rip), R_X86_64_PC32).
 *   - weak or undefined default-visibility symbols may be preempted or
 *     resolved externally -> GOT-indirect (movq sym@GOTPCREL(%rip),
 *     R_X86_64_REX_GOTPCRELX).
 *   - direct calls stay PLT32.
 *   - JIT and non-PIC raw AOT stay ABS64 (movabs). */
typedef enum {
    ZC_ADDR_ABS64     = 0,
    ZC_ADDR_RIP_REL   = 1,
    ZC_ADDR_GOT_PCREL = 2,
    ZC_ADDR_PLT32     = 3
} ZcAddrMatClass;

static inline bool zc_func_binds_locally(const ZeroCCCompiler *c,
                                         const ZeroCCFunction *fn) {
    if (!fn) return false;
    if (fn->is_static) return true;
    if (fn->is_weak) return false;
    if (fn->visibility == ZC_SYM_VIS_HIDDEN ||
        fn->visibility == ZC_SYM_VIS_INTERNAL ||
        fn->visibility == ZC_SYM_VIS_PROTECTED) {
        return true;
    }
    /* Stage 1 PIC-lite (-fno-semantic-interposition): strong TU-defined
     * functions bind locally; undefined prototypes/externs do not. */
    (void)c;
    return !fn->is_prototype && !fn->is_external && !fn->is_object;
}

static inline bool zc_global_binds_locally(const ZeroCCCompiler *c,
                                           const ZeroCCGlobalVar *gv) {
    if (!gv) return false;
    if (gv->is_static) return true;
    if (gv->is_weak) return false;
    if (gv->visibility == ZC_SYM_VIS_HIDDEN ||
        gv->visibility == ZC_SYM_VIS_INTERNAL ||
        gv->visibility == ZC_SYM_VIS_PROTECTED) {
        return true;
    }
    (void)c;
    return !gv->is_extern;
}

static inline bool zc_symbol_binds_locally(const ZeroCCCompiler *c,
                                           const char *symbol_name) {
    if (!c || !symbol_name || !symbol_name[0]) return false;
    const ZeroCCGlobalVar *gv = find_global_var(c, symbol_name);
    if (gv) return zc_global_binds_locally(c, gv);
    const ZeroCCFunction *fn = zero_cc_find_function_by_symbol((ZeroCCCompiler *)c, symbol_name);
    if (fn) {
        if (fn->is_object) {
            if (fn->is_weak) return false;
            return fn->visibility == ZC_SYM_VIS_HIDDEN ||
                   fn->visibility == ZC_SYM_VIS_INTERNAL ||
                   fn->visibility == ZC_SYM_VIS_PROTECTED;
        }
        return zc_func_binds_locally(c, fn);
    }
    return false;
}

/* ELF -shared relocation legality on x86-64 (matches gcc -fPIC
 * -fno-semantic-interposition): GNU ld accepts R_X86_64_PC32 in a shared
 * object only for STB_LOCAL or STV_HIDDEN/STV_INTERNAL symbols; exported
 * STV_DEFAULT/STV_PROTECTED/STB_WEAK/undefined symbols require
 * R_X86_64_REX_GOTPCRELX (which ld relaxes to LEA in executables or
 * -Bsymbolic links without DT_TEXTREL). */
static inline bool zc_symbol_uses_pcrel_pic(const ZeroCCCompiler *c,
                                            const char *symbol_name) {
    if (!c || !symbol_name || !symbol_name[0]) return false;
    const ZeroCCGlobalVar *gv = find_global_var(c, symbol_name);
    if (gv) {
        if (gv->is_static) return true;
        if (gv->is_weak) return false;
        return gv->visibility == ZC_SYM_VIS_HIDDEN ||
               gv->visibility == ZC_SYM_VIS_INTERNAL;
    }
    const ZeroCCFunction *fn = zero_cc_find_function_by_symbol((ZeroCCCompiler *)c, symbol_name);
    if (fn) {
        if (fn->is_static) return true;
        if (fn->is_weak) return false;
        return fn->visibility == ZC_SYM_VIS_HIDDEN ||
               fn->visibility == ZC_SYM_VIS_INTERNAL;
    }
    return false;
}

static inline ZcAddrMatClass zc_classify_addr_mat(const ZeroCCCompiler *c,
                                                  const char *symbol_name,
                                                  bool is_call) {
    if (is_call) return ZC_ADDR_PLT32;
    if (!c || c->jit.mode) return ZC_ADDR_ABS64;
    if (c->tgt.isa == ISA_X86_64 && c->opts.pic_mode) {
        return zc_symbol_uses_pcrel_pic(c, symbol_name)
            ? ZC_ADDR_RIP_REL
            : ZC_ADDR_GOT_PCREL;
    }
    return ZC_ADDR_ABS64;
}

/* Raw x86-64 OP_MOV_GLOBAL emission using zc_classify_addr_mat().
 * Returns the trailing relocation field size in bytes (4 for RIP_REL /
 * GOT_PCREL, 8 for ABS64) and stores the chosen class in *out_cls. */
static inline size_t zc_x86_emit_mov_global_raw(ZeroCCCompiler *c, int phys_dst,
                                                const char *symbol_name,
                                                ZcAddrMatClass *out_cls) {
    ZcAddrMatClass cls = zc_classify_addr_mat(c, symbol_name, false);
    if (out_cls) *out_cls = cls;
    if (cls == ZC_ADDR_RIP_REL || cls == ZC_ADDR_GOT_PCREL) {
        uint8_t rex = (uint8_t)(0x48u | ((phys_dst >= 8) ? 0x04u : 0x00u));
        uint8_t opc = (cls == ZC_ADDR_GOT_PCREL) ? 0x8Bu : 0x8Du;
        uint8_t modrm = (uint8_t)(((phys_dst & 7) << 3) | 5u);
        zero_cc_emit_u8(&c->out.text_section, rex);
        zero_cc_emit_u8(&c->out.text_section, opc);
        zero_cc_emit_u8(&c->out.text_section, modrm);
        zero_cc_emit_u32(&c->out.text_section, 0);
        return 4;
    }
    if (BE(c)->core.emit_mov_imm) {
        BE(c)->core.emit_mov_imm(c, phys_dst, 0);
    }
    return 8;
}

/* Text x86-64 OP_MOV_GLOBAL emission using zc_classify_addr_mat(). */
static inline void zc_x86_emit_mov_global_asm(const ZeroCCCompiler *c, FILE *out,
                                              const char *dst_name,
                                              const char *symbol_name) {
    ZcAddrMatClass cls = zc_classify_addr_mat(c, symbol_name, false);
    if (cls == ZC_ADDR_GOT_PCREL) {
        fprintf(out, "\tmovq\t%s@GOTPCREL(%%rip),%%%s\n", symbol_name, dst_name);
    } else {
        fprintf(out, "\tleaq\t%s(%%rip),%%%s\n", symbol_name, dst_name);
    }
}

#endif /* ZERO_CC_IR_ADDR_MAT_H */
