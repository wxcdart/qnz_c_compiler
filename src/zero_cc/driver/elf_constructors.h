/* GNU constructor/destructor startup entries (Sprint 1474, Joint 5
 * slice 1): the one decision site every mode consumes.  Raw/object/AOT
 * and the own linker get .init_array[.NNNNN] / .fini_array[.NNNNN]
 * sections (GNU ld and the own linker sort prioritized entries
 * ascending, unprioritized last, and run fini in reverse); text mode
 * gets the same sections in asm; the JIT runs the same order directly.
 * Priority -1 is unprioritized and sorts as 65536. */
#ifndef ZERO_CC_ELF_CONSTRUCTORS_H
#define ZERO_CC_ELF_CONSTRUCTORS_H

#include "zero_cc/jit/elf_writer.h"
#include "zero_cc/types/types.h"

enum { ZC_STARTUP_CTOR = 0, ZC_STARTUP_DTOR = 1 };

static inline bool zc_emits_startup(const ZeroCCFunction *fn, int kind) {
    bool marked = kind == ZC_STARTUP_CTOR ? fn->is_constructor : fn->is_destructor;
    return marked && !fn->is_prototype && !fn->is_external && !fn->lto_eliminated;
}

static inline int zc_startup_priority(const ZeroCCFunction *fn, int kind) {
    int prio = kind == ZC_STARTUP_CTOR ? fn->constructor_priority
                                       : fn->destructor_priority;
    return prio >= 0 ? prio : 65536;
}

/* Distinct priorities present for kind, ascending; returns count. */
static inline size_t zc_startup_priorities(const ZeroCCCompiler *c, int kind,
                                           int *out, size_t cap) {
    size_t n = 0;
    for (size_t i = 0; i < c->syms.function_count; ++i) {
        const ZeroCCFunction *fn = &c->syms.functions[i];
        if (!zc_emits_startup(fn, kind)) continue;
        int prio = zc_startup_priority(fn, kind);
        size_t j = 0;
        while (j < n && out[j] < prio) ++j;
        if (j < n && out[j] == prio) continue;
        if (n >= cap) return n;
        memmove(&out[j + 1], &out[j], (n - j) * sizeof(int));
        out[j] = prio;
        ++n;
    }
    return n;
}

static inline void zc_startup_section_name(char *buf, size_t bufsz, int kind,
                                           int priority) {
    const char *base = kind == ZC_STARTUP_CTOR ? ".init_array" : ".fini_array";
    if (priority >= 65536)
        snprintf(buf, bufsz, "%s", base);
    else
        snprintf(buf, bufsz, "%s.%05d", base, priority);
}

static inline bool zc_elf_add_constructors(const ZeroCCCompiler *c, ElfWriterCtx *ctx,
                                           uint32_t reloc_abs) {
    size_t slot = zc_target_slot_size(c);
    for (int kind = 0; kind < 2; ++kind) {
        int priorities[64];
        size_t nprio = zc_startup_priorities(c, kind, priorities, 64);
        for (size_t p = 0; p < nprio; ++p) {
            size_t n = 0;
            for (size_t i = 0; i < c->syms.function_count; ++i) {
                const ZeroCCFunction *fn = &c->syms.functions[i];
                if (zc_emits_startup(fn, kind) &&
                    zc_startup_priority(fn, kind) == priorities[p])
                    ++n;
            }
            char name[32];
            zc_startup_section_name(name, sizeof name, kind, priorities[p]);
            uint8_t *empty = calloc(n, slot);
            if (!empty) return false;
            bool ok = elf_writer_add_section(
                ctx, name, empty, n * slot,
                kind == ZC_STARTUP_CTOR ? ELF_SHT_INIT_ARRAY : ELF_SHT_FINI_ARRAY,
                ELF_SHF_ALLOC | ELF_SHF_WRITE, slot);
            free(empty);
            if (!ok) return false;
            uint16_t sec = elf_writer_section_index(ctx, name);
            ctx->sections[sec - 1].entsize = slot;
            size_t offset = 0;
            for (size_t i = 0; i < c->syms.function_count; ++i) {
                const ZeroCCFunction *fn = &c->syms.functions[i];
                if (!zc_emits_startup(fn, kind) ||
                    zc_startup_priority(fn, kind) != priorities[p])
                    continue;
                const char *sym_name = zero_cc_fn_emit_symbol(fn);
                uint32_t sym = 0;
                for (size_t j = 0; j < (size_t)ctx->symbol_count; ++j) {
                    const ElfWriterSymbol *s = &ctx->symbols[j];
                    if (s->section_idx &&
                        strcmp(sym_name, ctx->strtab + s->name_offset) == 0) {
                        sym = (uint32_t)(j + 1);
                        break;
                    }
                }
                if (!sym ||
                    !elf_writer_add_relocation(ctx, sec, offset, sym, reloc_abs, 0))
                    return false;
                offset += slot;
            }
        }
    }
    return true;
}

static inline void zc_elf_asm_constructors(const ZeroCCCompiler *c) {
    FILE *out = c->asm_st.out;
    size_t slot = zc_target_slot_size(c);
    for (int kind = 0; kind < 2; ++kind) {
        int priorities[64];
        size_t nprio = zc_startup_priorities(c, kind, priorities, 64);
        for (size_t p = 0; p < nprio; ++p) {
            char name[32];
            zc_startup_section_name(name, sizeof name, kind, priorities[p]);
            fprintf(out, "\t.section\t%s,\"aw\"\n\t.balign\t%zu\n", name, slot);
            for (size_t i = 0; i < c->syms.function_count; ++i) {
                const ZeroCCFunction *fn = &c->syms.functions[i];
                if (!zc_emits_startup(fn, kind) ||
                    zc_startup_priority(fn, kind) != priorities[p])
                    continue;
                fprintf(out, "\t.%s\t%s\n", slot == 4 ? "long" : "quad",
                        zero_cc_fn_emit_symbol(fn));
            }
        }
    }
}

/* JIT: constructors ascending priority (unprioritized last, declaration
 * order within a priority); destructors the exact reverse, matching
 * .fini_array reverse execution.  base is the JIT image base. */
static inline void zc_jit_run_startup(const ZeroCCCompiler *c, char *base, int kind) {
    int priorities[64];
    size_t nprio = zc_startup_priorities(c, kind, priorities, 64);
    for (size_t p = 0; p < nprio; ++p) {
        int prio = kind == ZC_STARTUP_CTOR ? priorities[p] : priorities[nprio - 1 - p];
        for (size_t k = 0; k < c->syms.function_count; ++k) {
            size_t i = kind == ZC_STARTUP_CTOR ? k : c->syms.function_count - 1 - k;
            const ZeroCCFunction *fn = &c->syms.functions[i];
            if (!zc_emits_startup(fn, kind) ||
                zc_startup_priority(fn, kind) != prio)
                continue;
            void (*entry)(void) = (void (*)(void))(base + fn->text_offset);
            entry();
        }
    }
}

/* Startup text offsets in run order (ctors ascending, dtors exact
 * reverse); returns total count, storing up to cap.  PE stub consumer. */
static inline size_t zc_startup_offsets(const ZeroCCCompiler *c, int kind,
                                        uint32_t *out, size_t cap) {
    int priorities[64];
    size_t nprio = zc_startup_priorities(c, kind, priorities, 64);
    size_t n = 0;
    for (size_t p = 0; p < nprio; p++) {
        int prio = kind == ZC_STARTUP_CTOR ? priorities[p]
                                           : priorities[nprio - 1 - p];
        for (size_t k = 0; k < c->syms.function_count; k++) {
            size_t i = kind == ZC_STARTUP_CTOR
                           ? k : c->syms.function_count - 1 - k;
            const ZeroCCFunction *fn = &c->syms.functions[i];
            if (!zc_emits_startup(fn, kind) ||
                zc_startup_priority(fn, kind) != prio)
                continue;
            if (n < cap) out[n] = (uint32_t)fn->text_offset;
            n++;
        }
    }
    return n;
}

/* Destructor offsets in ascending priority (section-order for tables iterated
 * in reverse by the dynamic linker, such as Mach-O __mod_term_func). */
static inline size_t zc_startup_dtor_table_offsets(const ZeroCCCompiler *c,
                                                   uint32_t *out, size_t cap) {
    size_t n = zc_startup_offsets(c, ZC_STARTUP_DTOR, out, cap);
    size_t m = n < cap ? n : cap;
    for (size_t i = 0; i < m / 2; i++) {
        uint32_t t = out[i]; out[i] = out[m - 1 - i]; out[m - 1 - i] = t;
    }
    return n;
}

/* Modes that cannot run startup entries diagnose by name. */
static inline bool zc_reject_startup(const ZeroCCCompiler *c,
                                     const char *mode, const char *spelling) {
    for (int kind = 0; kind < 2; kind++)
        for (size_t i = 0; i < c->syms.function_count; i++)
            if (zc_emits_startup(&c->syms.functions[i], kind)) {
                fprintf(stderr, "zerocc: error: %s is not supported in %s "
                                "mode (%s)\n",
                        kind == ZC_STARTUP_CTOR ? "constructor" : "destructor",
                        mode, spelling);
                return true;
            }
    return false;
}
#endif
