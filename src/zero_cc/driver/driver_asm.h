#ifndef ZERO_CC_DRIVER_DRIVER_ASM_H
#define ZERO_CC_DRIVER_DRIVER_ASM_H

#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#include "zero_cc/driver/elf_constructors.h"
#include "zero_cc/ir/asm_sym_vis.h"
#include "zero_cc/types/types.h"
#include "zero_cc/types/global_vars.h"

static inline size_t zc_asm_data_reloc_size(const ZeroCCCompiler *comp,
                                           const ZeroCCDataReloc *reloc) {
    /* A difference of two labels is an integer, not an absolute address. */
    if (reloc->target_kind == 6) return reloc->rodata_offset == 4 ? 4 : 8;
    /* Sprint 840: every address reloc is pointer-width.  ILP32 text
     * previously emitted .quad for kind 0/1/2/5, skipping the next
     * 4-byte slot in a pointer array and failing to assemble. */
    (void)reloc;
    return (size_t)zc_target_ptr_size(comp);
}

static inline void zc_emit_asm_static_local_reloc(FILE *out, const char *directive,
                                                 const ZeroCCDataReloc *reloc) {
    if (reloc->target_extern_name[0]) {
        /* The addend for a kind-4 target, signed (`p - 1` decay). */
        if ((int64_t)reloc->rodata_offset < 0)
            fprintf(out, "\t%s\t%s-%zu\n", directive, reloc->target_extern_name,
                    (size_t)(-(int64_t)reloc->rodata_offset));
        else
            fprintf(out, "\t%s\t%s+%zu\n", directive, reloc->target_extern_name,
                    reloc->rodata_offset);
    } else {
        fprintf(out, "\t%s\t.Lzc_data_start+%zu\n", directive, reloc->target_data_offset);
    }
}

static inline void emit_asm_data_sections(ZeroCCCompiler *comp) {
    if (!comp->asm_st.out) return;

    /* Emit .rodata if present */
    if (comp->out.rodata_section.length > 0) {
        fprintf(comp->asm_st.out, "\t.section\t.rodata\n");
        if (comp->tgt.isa == ISA_AARCH64) {
            fprintf(comp->asm_st.out, "\t.align\t3\n");
        } else {
            fprintf(comp->asm_st.out, "\t.p2align\t3\n");
        }
        fprintf(comp->asm_st.out, ".Lrodata:\n");
        const uint8_t *ro = (const uint8_t *)comp->out.rodata_section.data;
        for (size_t i = 0; i < comp->out.rodata_section.length; i++) {
            fprintf(comp->asm_st.out, "\t.byte\t0x%02x\n", ro[i]);
        }
    }

    /* Emit .data / global variables if present */
    bool has_data = false;
    for (size_t i = 0; i < comp->syms.global_var_count; i++) {
        if (comp->syms.global_vars[i].name[0] && !comp->syms.global_vars[i].is_tls && !comp->syms.global_vars[i].is_bss &&
            !comp->syms.global_vars[i].alias_target[0] && !comp->syms.global_vars[i].lto_eliminated) {
            has_data = true;
            break;
        }
    }
    if (has_data || comp->out.data_section.length > 0) {
        fprintf(comp->asm_st.out, "\t.section\t.data\n");
        fprintf(comp->asm_st.out, ".Lzc_data_start:\n");
        const uint8_t *data_buf = (const uint8_t *)comp->out.data_section.data;
        size_t data_len = comp->out.data_section.length;
        size_t cur_offset = 0;

        for (size_t i = 0; i < comp->syms.global_var_count; i++) {
            ZeroCCGlobalVar *gv = &comp->syms.global_vars[i];
            if (!gv->name[0]) continue;
            if (gv->lto_eliminated) {
                cur_offset = gv->data_offset + gv->size;
                continue;
            }
            /* GNU alias entry: no storage of its own, no symbol to emit */
            if (gv->alias_target[0]) continue;
            /* TLS variables live in .tdata/.tbss (emitted below), not .data */
            if (gv->is_tls) continue;
            if (gv->is_bss) continue;

            /* Fill any alignment padding gap before this variable */
            if (gv->data_offset > cur_offset && cur_offset < data_len) {
                size_t pad = (gv->data_offset <= data_len) ? (gv->data_offset - cur_offset) : (data_len - cur_offset);
                for (size_t b = 0; b < pad; b++) {
                    fprintf(comp->asm_st.out, "\t.byte\t0x%02x\n", data_buf[cur_offset + b]);
                }
                cur_offset += pad;
            }

            /* Alignment directive */
            size_t align = gv->type.align ? gv->type.align : 8;
            if (comp->tgt.isa == ISA_AARCH64) {
                int p2 = 0;
                while ((1ULL << p2) < align) p2++;
                fprintf(comp->asm_st.out, "\t.align\t%d\n", p2);
            } else {
                int p2 = 0;
                while ((1ULL << p2) < align) p2++;
                fprintf(comp->asm_st.out, "\t.p2align\t%d\n", p2);
            }

            /* Visibility / symbol label */
            if (gv->section[0]) {
                fprintf(comp->asm_st.out, "\t.section\t%s,\"aw\",@progbits\n", gv->section);
            } else if (comp->opts.data_sections) {
                if (gv->type.is_const) {
                    fprintf(comp->asm_st.out, "\t.section\t.rodata.%s,\"a\",@progbits\n", gv->name);
                } else {
                    fprintf(comp->asm_st.out, "\t.section\t.data.%s,\"aw\",@progbits\n", gv->name);
                }
            }
            zc_emit_asm_sym_binding_vis(comp->asm_st.out, gv->name,
                                        gv->is_static, gv->is_weak, gv->visibility);
            fprintf(comp->asm_st.out, "%s:\n", gv->name);

            /* Emit bytes / relocations */
            size_t var_end = gv->data_offset + gv->size;
            size_t byte_pos = gv->data_offset;

            while (byte_pos < var_end) {
                /* Check if there is a relocation at byte_pos. */
                ZeroCCDataReloc *matching_reloc = NULL;
                for (size_t r = 0; r < comp->out.data_reloc_count; r++) {
                    if (comp->out.data_relocs[r].data_patch_offset == byte_pos) {
                        matching_reloc = &comp->out.data_relocs[r];
                        break;
                    }
                }

                size_t rel_sz = matching_reloc ? zc_asm_data_reloc_size(comp, matching_reloc) : 0;
                if (matching_reloc && byte_pos + rel_sz <= var_end) {
                    const char *directive = rel_sz == 4 ? ".long" : ".quad";
                    if (matching_reloc->target_kind == 0) {
                        fprintf(comp->asm_st.out, "\t%s\t.Lrodata+%zu\n", directive,
                                matching_reloc->rodata_offset + matching_reloc->target_data_offset);
                    } else if (matching_reloc->target_kind == 1 &&
                               matching_reloc->target_global_idx >= 0 &&
                               matching_reloc->target_global_idx < (int)comp->syms.global_var_count) {
                        const char *tgt_name = comp->syms.global_vars[matching_reloc->target_global_idx].name;
                        /* target_data_offset = gv->data_offset + extra: the
                         * extra (member/element offset) becomes a symbol
                         * addend, e.g. `.quad arr+16` (const-addr-expr-1).
                         * The (size_t)-1 sentinel means "the target's own
                         * storage base" - no addend. */
                        size_t extra = (matching_reloc->target_data_offset == (size_t)-1) ? 0 :
                                       matching_reloc->target_data_offset -
                                       comp->syms.global_vars[matching_reloc->target_global_idx].data_offset;
                        if ((int64_t)extra < 0)
                            fprintf(comp->asm_st.out, "\t%s\t%s-%zu\n", directive, tgt_name,
                                    (size_t)(-(int64_t)extra));
                        else if (extra > 0)
                            fprintf(comp->asm_st.out, "\t%s\t%s+%zu\n", directive, tgt_name, extra);
                        else
                            fprintf(comp->asm_st.out, "\t%s\t%s\n", directive, tgt_name);
                    } else if (matching_reloc->target_kind == 2 &&
                               matching_reloc->target_extern_name[0] != '\0') {
                        /* External symbol (undefined in this TU). */
                        if (matching_reloc->target_data_offset > 0)
                            fprintf(comp->asm_st.out, "\t%s\t%s+%zu\n", directive,
                                    matching_reloc->target_extern_name,
                                    matching_reloc->target_data_offset);
                        else
                            fprintf(comp->asm_st.out, "\t%s\t%s\n", directive,
                                    matching_reloc->target_extern_name);
                    } else if (matching_reloc->target_kind == 3 &&
                               matching_reloc->target_extern_name[0] != '\0') {
                        /* Function symbol - a function pointer initializer
                         * (`int (*fp)(void) = foo;` / `{&f}`) needs a
                         * reloc against the function, not a literal 0. */
                        fprintf(comp->asm_st.out, "\t%s\t%s\n", directive,
                                matching_reloc->target_extern_name);
                    } else if (matching_reloc->target_kind == 4) {
                        /* In-TU static local address, including an element addend.
                         * Named data consumes this slot before the trailing scan. */
                        zc_emit_asm_static_local_reloc(comp->asm_st.out, directive, matching_reloc);
                    } else if (matching_reloc->target_kind == 5 &&
                               matching_reloc->target_extern_name[0] != '\0') {
                        /* Code label symbol (&&label) */
                        fprintf(comp->asm_st.out, "\t%s\t%s\n", directive,
                                matching_reloc->target_extern_name);
                    } else if (matching_reloc->target_kind == 6 &&
                               matching_reloc->target_extern_name[0] != '\0') {
                        /* Code label difference (.L1 - .L2) */
                        fprintf(comp->asm_st.out, "\t%s\t%s\n", directive,
                                matching_reloc->target_extern_name);
                    } else {
                        fprintf(comp->asm_st.out, "\t%s\t0\n", directive);
                    }
                    byte_pos += rel_sz;
                } else if (byte_pos < data_len) {
                    fprintf(comp->asm_st.out, "\t.byte\t0x%02x\n", data_buf[byte_pos]);
                    byte_pos++;
                } else {
                    fprintf(comp->asm_st.out, "\t.byte\t0x00\n");
                    byte_pos++;
                }
            }
            cur_offset = var_end;
        }

        /* Emit any remaining trailing data bytes */
        if (cur_offset < data_len) {
            for (size_t b = cur_offset; b < data_len; b++) {
                /* Kind-4 pointer: emit a relocation instead of the raw placeholder. */
                ZeroCCDataReloc *mr4 = NULL;
                for (size_t r = 0; r < comp->out.data_reloc_count; r++) {
                    if (comp->out.data_relocs[r].target_kind == 4 &&
                        comp->out.data_relocs[r].data_patch_offset == b) {
                        mr4 = &comp->out.data_relocs[r];
                        break;
                    }
                }
                size_t rel_sz = mr4 ? zc_asm_data_reloc_size(comp, mr4) : 0;
                if (mr4 && b + rel_sz <= data_len) {
                    zc_emit_asm_static_local_reloc(comp->asm_st.out,
                                                   rel_sz == 4 ? ".long" : ".quad", mr4);
                    b += rel_sz - 1;
                    continue;
                }
                fprintf(comp->asm_st.out, "\t.byte\t0x%02x\n", data_buf[b]);
            }
        }
    }

    /* Emit .bss (zero-initialized globals above threshold) */
    bool has_bss = false;
    for (size_t i = 0; i < comp->syms.global_var_count; i++) {
        if (comp->syms.global_vars[i].name[0] && comp->syms.global_vars[i].is_bss && !comp->syms.global_vars[i].is_tls &&
            !comp->syms.global_vars[i].alias_target[0] && !comp->syms.global_vars[i].lto_eliminated) {
            has_bss = true;
            break;
        }
    }
    if (has_bss) {
        if (comp->tgt.isa == ISA_AARCH64) {
            fprintf(comp->asm_st.out, "\t.section\t.bss,\"aw\",@nobits\n");
        } else {
            fprintf(comp->asm_st.out, "\t.section\t.bss\n");
        }
        for (size_t i = 0; i < comp->syms.global_var_count; i++) {
            ZeroCCGlobalVar *gv = &comp->syms.global_vars[i];
            if (!gv->name[0] || gv->is_tls || !gv->is_bss || gv->alias_target[0] || gv->lto_eliminated) continue;

            size_t align = gv->type.align ? gv->type.align : 8;
            if (comp->tgt.isa == ISA_AARCH64) {
                int p2 = 0;
                while ((1ULL << p2) < align) p2++;
                fprintf(comp->asm_st.out, "\t.align\t%d\n", p2);
            } else {
                int p2 = 0;
                while ((1ULL << p2) < align) p2++;
                fprintf(comp->asm_st.out, "\t.p2align\t%d\n", p2);
            }
            if (gv->section[0]) {
                fprintf(comp->asm_st.out, "\t.section\t%s,\"aw\",@nobits\n", gv->section);
            } else if (comp->opts.data_sections) {
                fprintf(comp->asm_st.out, "\t.section\t.bss.%s,\"aw\",@nobits\n", gv->name);
            }
            zc_emit_asm_sym_binding_vis(comp->asm_st.out, gv->name,
                                        gv->is_static, gv->is_weak, gv->visibility);
            fprintf(comp->asm_st.out, "%s:\n", gv->name);
            fprintf(comp->asm_st.out, "\t.zero\t%zu\n", gv->size + (comp->opts.sanitize_address ? 32 : 0));
        }
    }

    /* Emit the static TLS block (initial-exec, x86-64): .tdata holds the
     * initialized variables (packed image in tls_data_section), .tbss the
     * uninitialized ones.  In-block offsets come from the TLS backend
     * (tls_backend.c); the code references them via name@tpoff. */
    if (comp->out.tls_data_section.length > 0 || comp->out.tls_bss_size > 0) {
        const uint8_t *tdata = (const uint8_t *)comp->out.tls_data_section.data;
        size_t tdata_len = comp->out.tls_data_section.length;
        size_t emitted = 0;
        fprintf(comp->asm_st.out, "\t.section\t.tdata,\"awT\",@progbits\n");
        for (size_t i = 0; i < comp->syms.global_var_count; i++) {
            ZeroCCGlobalVar *gv = &comp->syms.global_vars[i];
            if (!gv->is_tls || gv->is_extern || !gv->name[0]) continue;
            if (gv->data_offset >= tdata_len) continue;
            if (gv->data_offset > emitted) {
                for (size_t b = emitted; b < gv->data_offset && b < tdata_len; b++) {
                    fprintf(comp->asm_st.out, "\t.byte\t0x%02x\n", tdata[b]);
                }
                emitted = gv->data_offset;
            }
            size_t talign = gv->type.align ? gv->type.align : 8;
            int tp2 = 0;
            while ((1u << tp2) < talign) tp2++;
            fprintf(comp->asm_st.out, "\t.p2align\t%d\n", tp2);
            zc_emit_asm_sym_binding_vis(comp->asm_st.out, gv->name,
                                        gv->is_static, gv->is_weak, gv->visibility);
            fprintf(comp->asm_st.out, "%s:\n", gv->name);
            for (size_t b = 0; b < gv->size && emitted + b < tdata_len; b++) {
                fprintf(comp->asm_st.out, "\t.byte\t0x%02x\n", tdata[emitted + b]);
            }
            emitted += gv->size;
        }
        if (comp->out.tls_bss_size > 0) {
            size_t tbss_off = 0;
            fprintf(comp->asm_st.out, "\t.section\t.tbss,\"aw\",@nobits\n");
            for (size_t i = 0; i < comp->syms.global_var_count; i++) {
                ZeroCCGlobalVar *gv = &comp->syms.global_vars[i];
                if (!gv->is_tls || gv->is_extern || !gv->name[0]) continue;
                if (gv->data_offset < tdata_len) continue;
                size_t boff = gv->data_offset - tdata_len;
                if (boff > tbss_off) {
                    fprintf(comp->asm_st.out, "\t.space\t%zu\n", boff - tbss_off);
                    tbss_off = boff;
                }
                size_t talign = gv->type.align ? gv->type.align : 8;
                int tp2 = 0;
                while ((1u << tp2) < talign) tp2++;
                fprintf(comp->asm_st.out, "\t.p2align\t%d\n", tp2);
                zc_emit_asm_sym_binding_vis(comp->asm_st.out, gv->name,
                                            gv->is_static, gv->is_weak, gv->visibility);
                fprintf(comp->asm_st.out, "%s:\n", gv->name);
                fprintf(comp->asm_st.out, "\t.space\t%zu\n", gv->size);
                tbss_off += gv->size;
            }
        }
    }

    zc_elf_asm_constructors(comp);
    /* Sprint 1486: function alias synonyms in text mode. */
    for (size_t i = 0; i < comp->syms.function_count; i++) {
        ZeroCCFunction *fn = &comp->syms.functions[i];
        if (!fn->alias_target[0]) continue;
        zc_emit_asm_sym_binding_vis(comp->asm_st.out, fn->name,
                                    fn->is_static, fn->is_weak, fn->visibility);
        fprintf(comp->asm_st.out, "\t.set\t%s, %s\n",
                fn->name, fn->alias_target);
    }
    /* Sprint 1526: undefined symbols with non-default visibility need
     * their directive in text mode too, or assembling the -S output
     * silently re-exports them (raw -c already carries st_other). */
    for (size_t i = 0; i < comp->syms.function_count; i++) {
        ZeroCCFunction *fn = &comp->syms.functions[i];
        if (!fn->name[0] || fn->is_static || fn->alias_target[0]) continue;
        if (fn->visibility == ZC_SYM_VIS_DEFAULT && !fn->is_weak) continue;
        bool defined = false, seen = false;
        for (size_t j = 0; j < comp->syms.function_count; j++) {
            ZeroCCFunction *o = &comp->syms.functions[j];
            if (strcmp(o->name, fn->name) != 0) continue;
            if (!o->is_prototype && !o->is_external) defined = true;
            if (j < i && o->visibility == fn->visibility &&
                o->is_weak == fn->is_weak) seen = true;
        }
        for (size_t j = 0; j < comp->syms.global_var_count && !defined; j++) {
            ZeroCCGlobalVar *gv = &comp->syms.global_vars[j];
            if (strcmp(gv->name, fn->name) == 0 && !gv->is_extern &&
                !gv->alias_target[0]) defined = true;
        }
        if (seen) continue;
        /* Defined functions too: a visibility declaration after the
         * definition reaches this post-pass but not the already-emitted
         * function text; a duplicate directive is valid assembler. */
        (void)defined;
        zc_emit_asm_sym_binding_vis(comp->asm_st.out, fn->name,
                                    false, fn->is_weak, fn->visibility);
    }
    for (size_t i = 0; i < comp->syms.global_var_count; i++) {
        ZeroCCGlobalVar *gv = &comp->syms.global_vars[i];
        if (!gv->name[0] || !gv->is_extern || gv->is_static ||
            gv->alias_target[0]) continue;
        if (gv->visibility == ZC_SYM_VIS_DEFAULT && !gv->is_weak) continue;
        bool in_fn_table = false;
        for (size_t j = 0; j < comp->syms.function_count; j++) {
            if (strcmp(comp->syms.functions[j].name, gv->name) == 0)
                in_fn_table = true;
        }
        if (in_fn_table) continue;
        zc_emit_asm_sym_binding_vis(comp->asm_st.out, gv->name,
                                    false, gv->is_weak, gv->visibility);
    }
    fprintf(comp->asm_st.out, "\t.text\n");
    fclose(comp->asm_st.out);
    comp->asm_st.out = NULL;
}


/* Darwin -S data sections (Sprint 1596): __TEXT,__cstring /
 * __DATA,__data / __DATA,__bss / __mod_init_func / __mod_term_func
 * with leading-underscore symbols. Text emission already happened. */
static inline void emit_asm_data_sections_darwin(ZeroCCCompiler *comp) {
    FILE *out = comp->asm_st.out;
    if (!out) return;
    if (comp->out.rodata_section.length > 0) {
        fprintf(out, "\t.section\t__TEXT,__cstring,cstring_literals\n");
        fprintf(out, ".Lrodata:\n");
        const uint8_t *ro = (const uint8_t *)comp->out.rodata_section.data;
        for (size_t i = 0; i < comp->out.rodata_section.length; i++)
            fprintf(out, "\t.byte\t0x%02x\n", ro[i]);
    }
    const uint8_t *data_buf = (const uint8_t *)comp->out.data_section.data;
    size_t data_len = comp->out.data_section.length;
    bool any_data = data_len > 0;
    if (any_data) {
        fprintf(out, "\t.section\t__DATA,__data\n");
        size_t cur = 0;
        for (size_t i = 0; i < comp->syms.global_var_count; i++) {
            ZeroCCGlobalVar *gv = &comp->syms.global_vars[i];
            if (!gv->name[0] || gv->is_tls || gv->is_bss || gv->alias_target[0] ||
                gv->lto_eliminated || gv->is_extern) continue;
            while (cur < gv->data_offset && cur < data_len)
                fprintf(out, "\t.byte\t0x%02x\n", data_buf[cur++]);
            size_t align = gv->type.align ? gv->type.align : 8;
            int p2 = 0; while ((1ULL << p2) < align) p2++;
            fprintf(out, "\t.p2align\t%d\n", p2);
            zc_emit_asm_sym_binding_vis_darwin(out, gv->name, gv->is_static,
                                               gv->is_weak, gv->visibility);
            fprintf(out, "_%s:\n", gv->name);
            size_t end = gv->data_offset + gv->size;
            size_t pos = gv->data_offset;
            while (pos < end) {
                ZeroCCDataReloc *mr = NULL;
                for (size_t r = 0; r < comp->out.data_reloc_count; r++)
                    if (comp->out.data_relocs[r].data_patch_offset == pos) {
                        mr = &comp->out.data_relocs[r]; break;
                    }
                if (mr && pos + 8 <= end) {
                    if (mr->target_kind == 0)
                        fprintf(out, "\t.quad\t.Lrodata+%zu\n",
                                mr->rodata_offset + mr->target_data_offset);
                    else if (mr->target_kind == 1 &&
                             mr->target_global_idx >= 0 &&
                             mr->target_global_idx < (int)comp->syms.global_var_count)
                        fprintf(out, "\t.quad\t_%s\n",
                                comp->syms.global_vars[mr->target_global_idx].name);
                    else if ((mr->target_kind == 2 || mr->target_kind == 3) &&
                             mr->target_extern_name[0])
                        fprintf(out, "\t.quad\t_%s\n", mr->target_extern_name);
                    else if (mr->target_kind == 4 && mr->target_extern_name[0])
                        fprintf(out, "\t.quad\t_%s\n", mr->target_extern_name);
                    else
                        fprintf(out, "\t.quad\t0\n");
                    pos += 8;
                } else {
                    fprintf(out, "\t.byte\t0x%02x\n", pos < data_len ? data_buf[pos] : 0);
                    pos++;
                }
            }
            cur = end;
        }
        while (cur < data_len) fprintf(out, "\t.byte\t0x%02x\n", data_buf[cur++]);
    }
    bool any_bss = false;
    for (size_t i = 0; i < comp->syms.global_var_count; i++) {
        ZeroCCGlobalVar *gv = &comp->syms.global_vars[i];
        if (gv->name[0] && gv->is_bss && !gv->is_tls && !gv->alias_target[0] &&
            !gv->lto_eliminated && !gv->is_extern) any_bss = true;
    }
    if (any_bss) {
        fprintf(out, "\t.section\t__DATA,__bss\n");
        for (size_t i = 0; i < comp->syms.global_var_count; i++) {
            ZeroCCGlobalVar *gv = &comp->syms.global_vars[i];
            if (!gv->name[0] || !gv->is_bss || gv->is_tls || gv->alias_target[0] ||
                gv->lto_eliminated || gv->is_extern) continue;
            size_t align = gv->type.align ? gv->type.align : 8;
            int p2 = 0; while ((1ULL << p2) < align) p2++;
            fprintf(out, "\t.p2align\t%d\n", p2);
            zc_emit_asm_sym_binding_vis_darwin(out, gv->name, gv->is_static,
                                               gv->is_weak, gv->visibility);
            fprintf(out, "_%s:\n\t.zero\t%zu\n", gv->name, gv->size);
        }
    }
    for (int kind = 0; kind < 2; kind++) {
        uint32_t offs[256];
        size_t n = zc_startup_offsets(comp, kind, offs, 256);
        if (!n) continue;
        fprintf(out, "\t.section\t__DATA,%s,mod_%s_func_pointers\n\t.p2align\t3\n",
                kind == ZC_STARTUP_CTOR ? "__mod_init_func" : "__mod_term_func",
                kind == ZC_STARTUP_CTOR ? "init" : "term");
        /* Emit in run order by matching offsets back to functions. */
        for (size_t k = 0; k < n && k < 256; k++) {
            for (size_t i = 0; i < comp->syms.function_count; i++) {
                ZeroCCFunction *fn = &comp->syms.functions[i];
                if (zc_emits_startup(fn, kind) && fn->text_offset == offs[k]) {
                    fprintf(out, "\t.quad\t_%s\n", zero_cc_fn_emit_symbol(fn));
                    break;
                }
            }
        }
    }
    fprintf(out, "\t.section\t__TEXT,__text\n");
    fclose(out);
    comp->asm_st.out = NULL;
}

#endif /* ZERO_CC_DRIVER_DRIVER_ASM_H */
