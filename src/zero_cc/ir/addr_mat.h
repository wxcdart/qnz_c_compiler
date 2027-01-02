#ifndef ZERO_CC_IR_ADDR_MAT_H
#define ZERO_CC_IR_ADDR_MAT_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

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
    ZC_PIC_NONE               = 0,
    ZC_PIC_PIE                = 1, /* -fPIE/-fpie executable: own defs PC32, undefs GOT */
    ZC_PIC_SHLIB_NO_INTERPOSE = 2, /* -fPIC/-shared Stage 1 default (-fno-semantic-interposition) */
    ZC_PIC_SHLIB_INTERPOSE    = 3  /* -fPIC/-shared -fsemantic-interposition (Stage 3 full PIC) */
} ZcPicMode;

typedef enum {
    ZC_ADDR_ABS64        = 0,
    ZC_ADDR_RIP_REL      = 1,
    ZC_ADDR_GOT_PCREL    = 2,
    ZC_ADDR_PLT32        = 3,
    ZC_ADDR_TLS_GOTTPOFF = 4,
    ZC_ADDR_TLS_GD       = 5
} ZcAddrMatClass;

typedef enum {
    ZC_TLS_MODEL_AUTO           = 0,
    ZC_TLS_MODEL_LOCAL_EXEC     = 1,
    ZC_TLS_MODEL_INITIAL_EXEC   = 2,
    ZC_TLS_MODEL_GLOBAL_DYNAMIC = 3
} ZcTlsModel;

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
    /* Stage 3 (-fsemantic-interposition): exported STV_DEFAULT definitions
     * in a shared library may be interposed at runtime (e.g. LD_PRELOAD). */
    if (c && c->opts.pic_mode == ZC_PIC_SHLIB_INTERPOSE) return false;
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
    if (c && c->opts.pic_mode == ZC_PIC_SHLIB_INTERPOSE) return false;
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

/* ELF relocation legality under PIC/PIE:
 * - In -fPIE executables (ZC_PIC_PIE), strong TU-defined symbols bind to the
 *   executable and use PC32 directly, while undefined externals stay GOT so
 *   no copy relocations are needed in .bss.
 * - In -fPIC/-shared objects (ZC_PIC_SHLIB_*), GNU ld accepts PC32 only for
 *   STB_LOCAL or STV_HIDDEN/STV_INTERNAL symbols; exported STV_DEFAULT,
 *   STV_PROTECTED, STB_WEAK, and undefined symbols use GOT-indirect loads. */
static inline bool zc_symbol_uses_pcrel_pic(const ZeroCCCompiler *c,
                                            const char *symbol_name) {
    if (!c || !symbol_name || !symbol_name[0]) return false;
    bool is_pie = (c->opts.pic_mode == ZC_PIC_PIE);
    const ZeroCCGlobalVar *gv = find_global_var(c, symbol_name);
    if (gv) {
        if (gv->is_static) return true;
        if (gv->is_weak) return false;
        if (gv->visibility == ZC_SYM_VIS_HIDDEN ||
            gv->visibility == ZC_SYM_VIS_INTERNAL) return true;
        return is_pie && !gv->is_extern;
    }
    const ZeroCCFunction *fn = zero_cc_find_function_by_symbol((ZeroCCCompiler *)c, symbol_name);
    if (fn) {
        if (fn->is_static) return true;
        if (fn->is_weak) return false;
        if (fn->visibility == ZC_SYM_VIS_HIDDEN ||
            fn->visibility == ZC_SYM_VIS_INTERNAL) return true;
        return is_pie && !fn->is_prototype && !fn->is_external && !fn->is_object;
    }
    return false;
}

static inline ZcAddrMatClass zc_classify_addr_mat(const ZeroCCCompiler *c,
                                                  const char *symbol_name,
                                                  bool is_call) {
    if (is_call) return ZC_ADDR_PLT32;
    if (!c || c->jit.mode) return ZC_ADDR_ABS64;
    if ((c->tgt.isa == ISA_X86_64 || c->tgt.isa == ISA_AARCH64 ||
         c->tgt.isa == ISA_RISCV64 || c->tgt.isa == ISA_RISCV32) &&
        c->opts.pic_mode) {
        return zc_symbol_uses_pcrel_pic(c, symbol_name)
            ? ZC_ADDR_RIP_REL
            : ZC_ADDR_GOT_PCREL;
    }
    /* Joint 10.5b/c: AArch32 literal-pool PIC: local/hidden/
     * non-preemptible -> R_ARM_REL32, preemptible/extern/weak ->
     * R_ARM_GOT_PREL (canonical &fn, STV_DEFAULT interposition). */
    if (c->tgt.isa == ISA_AARCH32 && c->opts.pic_mode)
        return zc_symbol_uses_pcrel_pic(c, symbol_name)
            ? ZC_ADDR_RIP_REL : ZC_ADDR_GOT_PCREL;
    return ZC_ADDR_ABS64;
}

/* Joint 10.5: AArch32 text literal-pool address materialization.
 * ARM: ldr rd,.Lpool; b done; .word target-(add+8); add rd,rd,pc.
 * Thumb: ldr rd,.Lpool; b.w done; .word target-(add+4); add rd,pc
 * (add reads pc as add+4; pool is 4-aligned by .p2align). With got,
 * the word is target(GOT_PREL)+(. -(add+bias)) and a final ldr rd,[rd]
 * dereferences the GOT slot, so member offsets apply after the load. */
static inline void zc_arm_emit_pic_pool_asm(ZeroCCCompiler *c, FILE *out,
                                            const char *dst_name,
                                            const char *target, bool got) {
    uint32_t n = c->asm_st.pic_pool_seq++;
    int bias = c->tgt.is_thumb ? 4 : 8;
    fprintf(out, "\tldr\t%s, .Lpic_pool_%u\n", dst_name, n);
    fprintf(out, "\t%s\t.Lpic_add_%u\n", c->tgt.is_thumb ? "b.w" : "b", n);
    fprintf(out, "\t.p2align\t2\n.Lpic_pool_%u:\n", n);
    if (got)
        fprintf(out, "\t.word\t%s(GOT_PREL) + (. - (.Lpic_add_%u + %d))\n",
                target, n, bias);
    else {
        /* Thumb function/tramp addresses need bit 0: the assembler
         * resolves a same-section REL32 locally without the Thumb-bit
         * OR the linker applies to R_ARM_REL32 against STT_FUNC. */
        bool thumb_fn = c->tgt.is_thumb &&
            zero_cc_find_function_by_symbol(c, target) != NULL;
        fprintf(out, "\t.word\t%s%s - (.Lpic_add_%u + %d)\n", target,
                thumb_fn ? "+1" : "", n, bias);
    }
    fprintf(out, ".Lpic_add_%u:\n", n);
    if (c->tgt.is_thumb) fprintf(out, "\tadd\t%s, pc\n", dst_name);
    else fprintf(out, "\tadd\t%s, %s, pc\n", dst_name, dst_name);
    if (got) fprintf(out, "\tldr\t%s, [%s]\n", dst_name, dst_name);
    fprintf(out, ".Lpic_done_%u:\n", n);
}

/* Joint 10.5b: const globals carrying relocated pointers go to
 * .data.rel.ro(.local) under AArch32 PIC so load-time patching never
 * writes .rodata (TEXTREL). Explicit section attributes are kept;
 * -fdata-sections .rodata.<name> is overridden. */
static inline void zc_assign_data_rel_ro(ZeroCCCompiler *c) {
    if (c->tgt.isa != ISA_AARCH32 || !c->opts.pic_mode) return;
    for (size_t i = 0; i < c->syms.global_var_count; i++) {
        ZeroCCGlobalVar *gv = &c->syms.global_vars[i];
        bool obj_const = gv->type.is_const ||
            (gv->type.tag == TYPE_ARRAY && gv->type.base && gv->type.base->is_const);
        if (!gv->name[0] || !obj_const || gv->is_bss || gv->is_tls ||
            gv->is_rodata || gv->alias_target[0] || gv->lto_eliminated ||
            gv->is_extern)
            continue;
        if (gv->section[0] &&
            !(c->opts.data_sections && strncmp(gv->section, ".rodata.", 8) == 0))
            continue;
        bool relocated = false;
        for (size_t r = 0; r < c->out.data_reloc_count; r++) {
            size_t at = c->out.data_relocs[r].data_patch_offset;
            if (at >= gv->data_offset && at < gv->data_offset + gv->size)
                relocated = true;
        }
        if (relocated)
            snprintf(gv->section, sizeof(gv->section), "%s",
                     gv->is_static ? ".data.rel.ro.local" : ".data.rel.ro");
    }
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
    const char *pfx = c->tgt.is_darwin ? "_" : "";
    if (cls == ZC_ADDR_GOT_PCREL) {
        fprintf(out, "\tmovq\t%s%s@GOTPCREL(%%rip),%%%s\n", pfx, symbol_name, dst_name);
    } else if (cls == ZC_ADDR_ABS64 && !c->tgt.is_darwin && !c->tgt.is_windows) {
        /* Non-PIC ELF: same R_X86_64_64 as the raw emitter (Joint 13.3). */
        fprintf(out, "\tmovabsq\t$%s,%%%s\n", symbol_name, dst_name);
    } else {
        fprintf(out, "\tleaq\t%s%s(%%rip),%%%s\n", pfx, symbol_name, dst_name);
    }
}

/* Raw AArch64 OP_MOV_GLOBAL emission using zc_classify_addr_mat(). */
static inline void zc_a64_emit_mov_global_raw(ZeroCCCompiler *c, int phys_dst,
                                              const char *symbol_name,
                                              ZcAddrMatClass *out_cls) {
    ZcAddrMatClass cls = zc_classify_addr_mat(c, symbol_name, false);
    if (out_cls) *out_cls = cls;
    uint32_t r = (uint32_t)(phys_dst & 0x1F);
    uint32_t adrp = 0x90000000u | r;
    uint32_t lo = (cls == ZC_ADDR_GOT_PCREL)
        ? (0xF9400000u | (r << 5) | r) /* ldr xR, [xR, #0] (LD64_GOT_LO12_NC) */
        : (0x91000000u | (r << 5) | r); /* add xR, xR, #0 (ADD_ABS_LO12_NC) */
    zero_cc_emit_u32(&c->out.text_section, adrp);
    zero_cc_emit_u32(&c->out.text_section, lo);
}

/* Text AArch64 OP_MOV_GLOBAL emission using zc_classify_addr_mat(). */
static inline void zc_a64_emit_mov_global_asm(const ZeroCCCompiler *c, FILE *out,
                                              const char *dst_name,
                                              const char *symbol_name) {
    ZcAddrMatClass cls = zc_classify_addr_mat(c, symbol_name, false);
    if (c->tgt.is_darwin) {
        /* Darwin arm64: @PAGE/@PAGEOFF, GOT via @GOTPAGE/@GOTPAGEOFF. */
        if (cls == ZC_ADDR_GOT_PCREL) {
            fprintf(out, "\tadrp\t%s, _%s@GOTPAGE\n", dst_name, symbol_name);
            fprintf(out, "\tldr\t%s, [%s, _%s@GOTPAGEOFF]\n", dst_name, dst_name, symbol_name);
        } else {
            fprintf(out, "\tadrp\t%s, _%s@PAGE\n", dst_name, symbol_name);
            fprintf(out, "\tadd\t%s, %s, _%s@PAGEOFF\n", dst_name, dst_name, symbol_name);
        }
        return;
    }
    if (cls == ZC_ADDR_GOT_PCREL) {
        fprintf(out, "\tadrp\t%s, :got:%s\n", dst_name, symbol_name);
        fprintf(out, "\tldr\t%s, [%s, :got_lo12:%s]\n", dst_name, dst_name, symbol_name);
    } else {
        fprintf(out, "\tadrp\t%s, %s\n", dst_name, symbol_name);
        fprintf(out, "\tadd\t%s, %s, :lo12:%s\n", dst_name, dst_name, symbol_name);
    }
}

/* Raw RISC-V (RV64/RV32) OP_MOV_GLOBAL emission using zc_classify_addr_mat(). */
static inline void zc_rv_emit_mov_global_raw(ZeroCCCompiler *c, int phys_dst,
                                             const char *symbol_name,
                                             ZcAddrMatClass *out_cls) {
    ZcAddrMatClass cls = zc_classify_addr_mat(c, symbol_name, false);
    if (out_cls) *out_cls = cls;
    uint32_t r = (uint32_t)(phys_dst & 0x1F);
    uint32_t auipc = (r << 7) | 0x17u;
    uint32_t lo;
    if (cls == ZC_ADDR_GOT_PCREL) {
        uint32_t funct3 = (c->tgt.isa == ISA_RISCV32) ? 2u /* lw */ : 3u /* ld */;
        lo = (funct3 << 12) | (r << 15) | (r << 7) | 0x03u;
    } else {
        lo = (r << 15) | (r << 7) | 0x13u; /* addi r, r, 0 */
    }
    zero_cc_emit_u32(&c->out.text_section, auipc);
    zero_cc_emit_u32(&c->out.text_section, lo);
}

/* Text RISC-V (RV64/RV32) OP_MOV_GLOBAL emission using zc_classify_addr_mat(). */
static inline void zc_rv_emit_mov_global_asm(const ZeroCCCompiler *c, FILE *out,
                                             const char *dst_name,
                                             const char *symbol_name) {
    ZcAddrMatClass cls = zc_classify_addr_mat(c, symbol_name, false);
    if (cls == ZC_ADDR_GOT_PCREL) {
        const char *ld = (c->tgt.isa == ISA_RISCV32) ? "lw" : "ld";
        fprintf(out, "1:\n\tauipc\t%s, %%got_pcrel_hi(%s)\n", dst_name, symbol_name);
        fprintf(out, "\t%s\t%s, %%pcrel_lo(1b)(%s)\n", ld, dst_name, dst_name);
    } else {
        fprintf(out, "\tlla\t%s, %s\n", dst_name, symbol_name);
    }
}

/* Joint 10 Stage 2 (Sprint 1512): TLS access model classification consumed by
 * both raw and text x86-64 OP_TLS_LEA emitters. */
static inline ZcTlsModel zc_classify_tls_model(const ZeroCCCompiler *c) {
    if (!c || c->jit.mode || c->tgt.isa != ISA_X86_64) return ZC_TLS_MODEL_LOCAL_EXEC;
    /* Darwin TLS is thread-vars, not ELF IE/GD: keep local-exec codegen
     * and let the Mach-O writer diagnose until thread-vars land. */
    if (c->tgt.is_darwin) return ZC_TLS_MODEL_LOCAL_EXEC;
    if (c->opts.tls_model == ZC_TLS_MODEL_GLOBAL_DYNAMIC) return ZC_TLS_MODEL_GLOBAL_DYNAMIC;
    if (c->opts.tls_model == ZC_TLS_MODEL_INITIAL_EXEC) return ZC_TLS_MODEL_INITIAL_EXEC;
    if (c->opts.tls_model == ZC_TLS_MODEL_LOCAL_EXEC) return ZC_TLS_MODEL_LOCAL_EXEC;
    return c->opts.pic_mode ? ZC_TLS_MODEL_INITIAL_EXEC : ZC_TLS_MODEL_LOCAL_EXEC;
}

/* Raw x86-64 OP_TLS_LEA emission (LE TPOFF32, IE GOTTPOFF, or GD TLSGD).
 * LE and IE preserve EFLAGS; GD emits the canonical 16-byte relaxable
 * __tls_get_addr call sequence (caller-saved regs & leaf status handled by
 * live_range.h and core.c). Stores the symbol relocation patch offset in
 * *out_patch_off (for GD, the paired __tls_get_addr PLT32 lives at +8) and
 * the relocation class in *out_cls. */
static inline void zc_x86_emit_tls_lea_raw(ZeroCCCompiler *c, int phys_dst,
                                           size_t *out_patch_off,
                                           ZcAddrMatClass *out_cls) {
    ZcTlsModel model = zc_classify_tls_model(c);
    if (model == ZC_TLS_MODEL_GLOBAL_DYNAMIC) {
        static const uint8_t gd_seq[16] = {
            0x66, 0x48, 0x8D, 0x3D, 0x00, 0x00, 0x00, 0x00,
            0x66, 0x66, 0x48, 0xE8, 0x00, 0x00, 0x00, 0x00
        };
        for (size_t i = 0; i < sizeof(gd_seq); i++)
            zero_cc_emit_u8(&c->out.text_section, gd_seq[i]);
        size_t end_off = BE(c)->core.get_code_offset(c);
        if (out_patch_off) *out_patch_off = end_off - 12;
        if (out_cls) *out_cls = ZC_ADDR_TLS_GD;
        if (phys_dst != 0 && BE(c)->core.emit_mov_reg) {
            BE(c)->core.emit_mov_reg(c, phys_dst, 0);
        }
        return;
    }

    int d = phys_dst & 7;
    int r_bit = (phys_dst >> 3) & 1;
    /* movq %fs:0, dst */
    zero_cc_emit_u8(&c->out.text_section, 0x64);
    zero_cc_emit_u8(&c->out.text_section, (uint8_t)(0x48u | (r_bit << 2)));
    zero_cc_emit_u8(&c->out.text_section, 0x8B);
    zero_cc_emit_u8(&c->out.text_section, (uint8_t)((d << 3) | 4));
    zero_cc_emit_u8(&c->out.text_section, 0x25);
    zero_cc_emit_u32(&c->out.text_section, 0);

    if (model == ZC_TLS_MODEL_INITIAL_EXEC) {
        /* Initial-Exec (R_X86_64_GOTTPOFF, -4), preserving flags:
         *   movq sym@gottpoff(%rip), %tmp   (tmp = r11 unless dst==r11 -> r10)
         *   leaq (%tmp,%dst,1), %dst */
        int tmp = (phys_dst == 11) ? 10 : 11;
        int tmp_d = tmp & 7;
        zero_cc_emit_u8(&c->out.text_section, 0x4C); /* REX.W|R (tmp >= 8) */
        zero_cc_emit_u8(&c->out.text_section, 0x8B);
        zero_cc_emit_u8(&c->out.text_section, (uint8_t)((tmp_d << 3) | 5));
        zero_cc_emit_u32(&c->out.text_section, 0);
        if (out_patch_off) *out_patch_off = BE(c)->core.get_code_offset(c) - 4;
        if (out_cls) *out_cls = ZC_ADDR_TLS_GOTTPOFF;
        /* leaq (%tmp,%dst,1), %dst: REX.W|R(dst)|X(dst)|B(tmp=1) */
        zero_cc_emit_u8(&c->out.text_section,
                        (uint8_t)(0x49u | (r_bit << 2) | (r_bit << 1)));
        zero_cc_emit_u8(&c->out.text_section, 0x8D);
        zero_cc_emit_u8(&c->out.text_section, (uint8_t)((d << 3) | 4));
        zero_cc_emit_u8(&c->out.text_section, (uint8_t)((d << 3) | tmp_d));
        return;
    }

    /* Local-Exec (R_X86_64_TPOFF32, 0): leaq var@tpoff(dst), dst */
    zero_cc_emit_u8(&c->out.text_section, (uint8_t)(0x48u | (r_bit << 2) | r_bit));
    zero_cc_emit_u8(&c->out.text_section, 0x8D);
    zero_cc_emit_u8(&c->out.text_section, (uint8_t)(0x80u | (d << 3) | d));
    if (d == 4) zero_cc_emit_u8(&c->out.text_section, 0x24);
    zero_cc_emit_u32(&c->out.text_section, 0);
    if (out_patch_off) *out_patch_off = BE(c)->core.get_code_offset(c) - 4;
    if (out_cls) *out_cls = ZC_ADDR_ABS64;
}

/* Text x86-64 OP_TLS_LEA emission matching zc_x86_emit_tls_lea_raw(). */
static inline void zc_x86_emit_tls_lea_asm(const ZeroCCCompiler *c, FILE *out,
                                           int phys_dst,
                                           const char *dst_name,
                                           const char *symbol_name) {
    ZcTlsModel model = zc_classify_tls_model(c);
    if (model == ZC_TLS_MODEL_GLOBAL_DYNAMIC) {
        fprintf(out, "\tdata16\tleaq\t%s@tlsgd(%%rip),%%rdi\n", symbol_name);
        fprintf(out, "\t.value\t0x6666\n\trex64\n\tcall\t__tls_get_addr@PLT\n");
        if (phys_dst != 0) fprintf(out, "\tmovq\t%%rax,%%%s\n", dst_name);
        return;
    }
    fprintf(out, "\tmovq\t%%fs:0,%%%s\n", dst_name);
    if (model == ZC_TLS_MODEL_INITIAL_EXEC) {
        const char *tmp_name = (phys_dst == 11) ? "r10" : "r11";
        fprintf(out, "\tmovq\t%s@gottpoff(%%rip),%%%s\n", symbol_name, tmp_name);
        fprintf(out, "\tleaq\t(%%%s,%%%s,1),%%%s\n", tmp_name, dst_name, dst_name);
    } else {
        fprintf(out, "\tleaq\t%s@tpoff(%%%s),%%%s\n", symbol_name, dst_name, dst_name);
    }
}

/* Map ZcAddrMatClass for an x86-64 TLS relocation to ELF type + addend. */
static inline void zc_x86_tls_elf_reloc(uint8_t addr_mat_kind,
                                        int *out_type, int64_t *out_addend) {
    if (addr_mat_kind == ZC_ADDR_TLS_GOTTPOFF) {
        *out_type = 0x16; /* R_X86_64_GOTTPOFF */
        *out_addend = -4;
    } else if (addr_mat_kind == ZC_ADDR_TLS_GD) {
        *out_type = 0x13; /* R_X86_64_TLSGD */
        *out_addend = -4;
    } else {
        *out_type = 0x17; /* R_X86_64_TPOFF32 */
        *out_addend = 0;
    }
}

#endif /* ZERO_CC_IR_ADDR_MAT_H */
