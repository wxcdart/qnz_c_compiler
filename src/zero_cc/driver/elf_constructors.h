/* Hosted ELF startup entries for the unprioritized GNU constructor attribute. */
#ifndef ZERO_CC_ELF_CONSTRUCTORS_H
#define ZERO_CC_ELF_CONSTRUCTORS_H

#include "zero_cc/jit/elf_writer.h"
#include "zero_cc/types/types.h"

static inline bool zc_emits_constructor(const ZeroCCFunction *fn) {
    return fn->is_constructor && !fn->is_prototype && !fn->is_external && !fn->lto_eliminated;
}

static inline bool zc_elf_add_constructors(const ZeroCCCompiler *c, ElfWriterCtx *ctx,
                                           uint32_t reloc_abs) {
    size_t n = 0;
    for (size_t i = 0; i < c->syms.function_count; ++i)
        n += zc_emits_constructor(&c->syms.functions[i]);
    if (!n) return true;
    size_t slot = zc_target_slot_size(c);
    uint8_t *empty = calloc(n, slot);
    if (!empty) return false;
    bool ok = elf_writer_add_section(ctx, ".init_array", empty, n * slot,
                                    ELF_SHT_INIT_ARRAY, ELF_SHF_ALLOC | ELF_SHF_WRITE, slot);
    free(empty);
    if (!ok) return false;
    uint16_t sec = elf_writer_section_index(ctx, ".init_array");
    ctx->sections[sec - 1].entsize = slot;
    size_t offset = 0;
    for (size_t i = 0; i < c->syms.function_count; ++i) {
        const ZeroCCFunction *fn = &c->syms.functions[i];
        if (!zc_emits_constructor(fn)) continue;
        const char *name = zero_cc_fn_emit_symbol(fn);
        uint16_t sym = 0;
        for (size_t j = 0; j < ctx->symbol_count; ++j) {
            const ElfWriterSymbol *s = &ctx->symbols[j];
            if (s->section_idx && strcmp(name, ctx->strtab + s->name_offset) == 0) {
                sym = (uint16_t)(j + 1);
                break;
            }
        }
        if (!sym || !elf_writer_add_relocation(ctx, sec, offset, sym, reloc_abs, 0)) return false;
        offset += slot;
    }
    return true;
}

static inline void zc_elf_asm_constructors(const ZeroCCCompiler *c) {
    FILE *out = c->asm_st.out;
    size_t slot = zc_target_slot_size(c);
    bool section = false;
    for (size_t i = 0; i < c->syms.function_count; ++i) {
        const ZeroCCFunction *fn = &c->syms.functions[i];
        if (!zc_emits_constructor(fn)) continue;
        if (!section) {
            fprintf(out, "\t.section\t.init_array,\"aw\"\n\t.balign\t%zu\n", slot);
            section = true;
        }
        fprintf(out, "\t.%s\t%s\n", slot == 4 ? "long" : "quad", zero_cc_fn_emit_symbol(fn));
    }
}
#endif
