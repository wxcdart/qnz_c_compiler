/* Input-section placement into the four canonical output sections.
 * Included by linker.c after ZcLink and the GC/thunk helpers.
 * Sprint 1443: nothing silent -- unsupported alloc section types,
 * startup name/type mismatches, NOBITS-into-content heap gaps, and
 * PROGBITS initializers routed into .bss are all handled or
 * diagnosed, never dropped. */
#ifndef ZERO_CC_LINKER_PLACE_H
#define ZERO_CC_LINKER_PLACE_H

/* Sections a static ET_EXEC need not carry (unwind info, notes). */
static bool place_section_droppable(const ZcSection *ins) {
    return strncmp(ins->name, ".eh_frame", 9) == 0 ||
           strncmp(ins->name, ".ARM.extab", 10) == 0 ||
           strncmp(ins->name, ".ARM.exidx", 10) == 0 ||
           strncmp(ins->name, ".note", 5) == 0;
}

static int place_input_section(ZcLink *L, int oi, int si, char *err, size_t errsz) {
    const ZcSection *ins = &L->objs[oi]->secs[si];
    if (!(ins->flags & SHF_ALLOC)) return 0;
    if (L->gc_sections && L->sec_live[oi] && !L->sec_live[oi][si]) return 0;
    int kind = startup_array_kind(ins, NULL);
    if (kind == -2) {
        snprintf(err, errsz,
                 "%s: startup section `%s' has mismatched type %u "
                 "(refusing to drop its entries)",
                 L->objs[oi]->path, ins->name, ins->type);
        return -1;
    }
    if (ins->type != SHT_PROGBITS && ins->type != SHT_NOBITS && kind < 0) {
        if (place_section_droppable(ins)) return 0;
        snprintf(err, errsz,
                 "%s: unsupported alloc section `%s' of type %u "
                 "(the own linker merges .text*/.rodata*/.data*/.bss*)",
                 L->objs[oi]->path, ins->name, ins->type);
        return -1;
    }
    if (place_section_droppable(ins)) return 0;
    if (is_tls_section(ins) && (L->machine != 62 || L->pie || L->baremetal)) {
        snprintf(err, errsz,
                 "%s: TLS section `%s' is only supported in x86-64 "
                 "own-linker/static mode (not PIE/baremetal/other ISA)",
                 L->objs[oi]->path, ins->name);
        return -1;
    }
    int out = outsec_for_section(L, ins);
    if (out < 0) {
        if (place_section_droppable(ins)) return 0;
        snprintf(err, errsz,
                 "%s: unsupported alloc section `%s' "
                 "(the own linker merges .text*/.rodata*/.data*/.bss*)",
                 L->objs[oi]->path, ins->name);
        return -1;
    }
    uint64_t al = ins->addralign;
    /* Script SUBALIGN overrides input alignment (1464, validated
     * power-of-two in the structural pass). */
    if (L->has_script) {
        const ZcScriptSection *ss =
            zc_script_find_section(&L->script, L->outsec[out].name);
        if (ss && ss->subalign) al = ss->subalign;
    }
    if (al < 8) al = 8;
    if (!is_power_of_two_64(al) || al > ZC_MAX_ALIGN) {
        snprintf(err, errsz,
                 "%s: section `%s' alignment %llu is unsupported "
                 "(not a power of two up to %llu)",
                 L->objs[oi]->path, ins->name,
                 (unsigned long long)ins->addralign,
                 (unsigned long long)ZC_MAX_ALIGN);
        return -1;
    }
    ZcOutSec *os = &L->outsec[out];
    if (al > os->max_align) os->max_align = al;
    if (out == 0 && os->cursor == 0 && L->stub_at_front) {
        const TargetLinkerOps *lops = zero_cc_get_linker_ops(L->machine);
        size_t stub_sz = lops ? lops->plt_stub_size : 16;
        if (L->pie) stub_sz = ZC_PIE_STUB_SIZE; /* self-relocating */
        if (outsec_zero_extend(os, stub_sz) != 0) {
            snprintf(err, errsz, "out of memory");
            return -1;
        }
    }
    /* A nonzero PROGBITS input routed into .bss keeps its initializer
     * (GNU ld makes the output PROGBITS): flip the output section to
     * content, zero-filling the extent placed so far.  A script
     * (NOLOAD) flip later still drops the contents, as scripted. */
    bool has_content = ins->type == SHT_PROGBITS || kind >= 0;
    if (has_content && os->nobits) {
        const uint8_t *bytes = L->objs[oi]->data + ins->offset;
        bool nonzero = false;
        for (uint64_t b = 0; b < ins->size; b++)
            if (bytes[b]) { nonzero = true; break; }
        if (nonzero) {
            os->nobits = false;
            if (outsec_zero_extend(os, os->cursor) != 0) {
                snprintf(err, errsz, "out of memory");
                return -1;
            }
        }
    }
    /* Align the cursor; for content sections zero-extend through the
     * gap (size later becomes cursor, so gap bytes reach the file
     * and must not be uninitialized heap). */
    if (os->nobits) {
        if (outsec_nobits_extend(os, align_up(os->cursor, al)) != 0) {
            snprintf(err, errsz, "layout frozen");
            return -1;
        }
    } else if (outsec_zero_extend(os, align_up(os->cursor, al)) != 0) {
        snprintf(err, errsz, "out of memory");
        return -1;
    }
    if (L->map_count >= L->map_cap) {
        size_t nc = L->map_cap ? L->map_cap * 2 : 64;
        ZcInsecMap *nm = realloc(L->map, nc * sizeof(ZcInsecMap));
        if (!nm) {
            snprintf(err, errsz, "out of memory");
            return -1;
        }
        L->map = nm;
        L->map_cap = nc;
    }
    L->map[L->map_count].obj = L->objs[oi];
    L->map[L->map_count].insec = si;
    L->map[L->map_count].out_off = os->cursor;
    L->map_count++;
    if (has_content && !os->nobits) {
        if (outsec_add(os, L->objs[oi]->data + ins->offset,
                       ins->size) != 0) {
            snprintf(err, errsz, "out of memory");
            return -1;
        }
    } else if (!os->nobits) {
        /* NOBITS input into a content section: zero-fill its extent
         * in the file image instead of advancing the cursor over
         * uninitialized heap (order-dependent garbage, 1443). */
        if (outsec_zero_extend(os, os->cursor + ins->size) != 0) {
            snprintf(err, errsz, "out of memory");
            return -1;
        }
    } else {
        /* NOBITS: cursor/memsz advance together, gap included (934). */
        if (outsec_nobits_extend(os, os->cursor + ins->size) != 0) {
            snprintf(err, errsz, "layout frozen");
            return -1;
        }
    }
    if (out == 3) L->have_bss = true;
    return 0;
}

#endif
