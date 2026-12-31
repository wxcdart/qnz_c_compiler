/* Linker-script validation (Sprint 1464): every script construct is
 * honored or diagnosed, never silently ignored. Included by linker.c
 * after ZcLink and section routing. Structural checks run before
 * placement; extent checks run after VMA/LMA allocation. */
#ifndef ZERO_CC_LINKER_SCRIPT_VALIDATE_H
#define ZERO_CC_LINKER_SCRIPT_VALIDATE_H

static int script_canon_idx(const char *name) {
    static const char *const names[4] = {".text", ".rodata", ".data", ".bss"};
    for (int i = 0; i < 4; i++)
        if (strcmp(name, names[i]) == 0) return i;
    return -1;
}

/* Canonical output a pattern's inputs route to, or -1. */
static int script_pattern_target(const char *pat) {
    static const struct { const char *pre; int out; } map[] = {
        {".isr_vector", 0}, {".vectors", 0}, {".text", 0},
        {".rodata", 1}, {".init_array", 2}, {".fini_array", 2},
        {".preinit_array", 2}, {".data", 2}, {".noinit", 3}, {".bss", 3},
    };
    for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++) {
        size_t n = strlen(map[i].pre);
        if (strncmp(pat, map[i].pre, n) == 0 &&
            (pat[n] == '\0' || pat[n] == '*' || pat[n] == '.'))
            return map[i].out;
    }
    return -1;
}

static bool script_pattern_matches(const char *pat, const char *name) {
    size_t n = strlen(pat);
    if (n > 0 && pat[n - 1] == '*')
        return strncmp(name, pat, n - 1) == 0;
    return strcmp(name, pat) == 0 ||
           (strncmp(name, pat, n) == 0 && name[n] == '.');
}

/* Rank of an input section under its output section's script patterns
 * (placement honors pattern order, 1464); unmatched sorts last. */
static int script_pattern_rank(const ZcLink *L, int out, const char *name) {
    if (!L->has_script) return 0;
    const ZcScriptSection *ss =
        zc_script_find_section(&L->script, L->outsec[out].name);
    if (!ss) return 0;
    for (int i = 0; i < ss->pattern_count; i++)
        if (script_pattern_matches(ss->patterns[i], name)) return i;
    return 99;
}

/* Output section commons allocate into: the *(COMMON) section when
 * scripted (.bss honored, .data is the default), else .data. */
static int script_common_out(const ZcLink *L) {
    if (!L->has_script) return 2;
    for (int i = 0; i < L->script.section_count; i++)
        if (L->script.sections[i].has_common)
            return script_canon_idx(L->script.sections[i].name);
    return 2;
}

static int script_validate_structural(ZcLink *L, char *err, size_t errsz) {
    if (!L->has_script) return 0;
    const ZcLinkScript *sc = &L->script;
    bool has_memory = sc->has_flash || sc->has_ram || sc->region_count > 0;
    for (int r = 0; r < sc->region_count; r++) {
        for (int q = r + 1; q < sc->region_count; q++) {
            uint64_t a0 = sc->regions[r].origin;
            uint64_t a1 = a0 + sc->regions[r].length;
            uint64_t b0 = sc->regions[q].origin;
            uint64_t b1 = b0 + sc->regions[q].length;
            if (sc->regions[r].length && sc->regions[q].length &&
                a0 < b1 && b0 < a1) {
                snprintf(err, errsz,
                         "memory regions '%s' and '%s' overlap in "
                         "linker script", sc->regions[r].name,
                         sc->regions[q].name);
                return -1;
            }
        }
    }
    for (int i = 0; i < sc->section_count; i++) {
        const ZcScriptSection *ss = &sc->sections[i];
        if (strcmp(ss->name, "/DISCARD/") == 0) continue;
        int out = script_canon_idx(ss->name);
        if (out < 0) {
            snprintf(err, errsz,
                     "linker script section '%s' is unsupported (only "
                     "canonical .text/.rodata/.data/.bss outputs are "
                     "placed; refusing to merge it silently)", ss->name);
            return -1;
        }
        if (!has_memory && (ss->has_explicit_vma || ss->has_explicit_lma ||
                            ss->has_vma_region || ss->has_lma_region)) {
            snprintf(err, errsz,
                     "linker script section '%s' has an explicit "
                     "address or region assignment but no MEMORY "
                     "regions are defined (refusing to ignore it)",
                     ss->name);
            return -1;
        }
        if (ss->subalign &&
            (!is_power_of_two_64(ss->subalign) ||
             ss->subalign > ZC_MAX_ALIGN)) {
            snprintf(err, errsz,
                     "linker script section '%s' SUBALIGN %llu is "
                     "unsupported (not a power of two up to %llu)",
                     ss->name, (unsigned long long)ss->subalign,
                     (unsigned long long)ZC_MAX_ALIGN);
            return -1;
        }
        if (ss->has_common && out != 2 && out != 3) {
            snprintf(err, errsz,
                     "*(COMMON) in linker script section '%s' is "
                     "unsupported (commons allocate into .data or .bss)",
                     ss->name);
            return -1;
        }
        for (int pi = 0; pi < ss->pattern_count; pi++) {
            const char *pat = ss->patterns[pi];
            if (strcmp(pat, "COMMON") == 0) continue;
            int tgt = script_pattern_target(pat);
            if (tgt >= 0 && tgt != out) {
                snprintf(err, errsz,
                         "linker script pattern '*(%s)' in section '%s' "
                         "routes to %s (cross-section patterns are "
                         "unsupported)", pat, ss->name,
                         L->outsec[tgt].name);
                return -1;
            }
        }
        for (int pi = 0; pi < ss->keep_count; pi++) {
            int tgt = script_pattern_target(ss->keep_patterns[pi]);
            if (tgt >= 0 && tgt != out) {
                snprintf(err, errsz,
                         "linker script KEEP pattern '*(%s)' in section "
                         "'%s' routes to %s (cross-section patterns are "
                         "unsupported)", ss->keep_patterns[pi], ss->name,
                         L->outsec[tgt].name);
                return -1;
            }
        }
    }
    return 0;
}

static bool script_extent_in_region(const ZcMemoryRegion *r, uint64_t addr,
                                    uint64_t size) {
    return addr >= r->origin && addr + size >= addr &&
           addr + size <= r->origin + r->length;
}

/* After VMA/LMA allocation in the MEMORY branch: overlap, containment,
 * alignment, and emit-order checks on final extents. */
static int script_validate_extents(ZcLink *L, const ZcLinkScript *sc,
                                   const int vidx[4], const int lidx[4],
                                   char *err, size_t errsz) {
    for (int i = 0; i < 4; i++) {
        ZcOutSec *os = &L->outsec[i];
        uint64_t memsz = os->nobits ? os->memsz : os->cursor;
        if (memsz == 0) continue;
        const ZcScriptSection *ss = zc_script_find_section(sc, os->name);
        if (vidx[i] < 0) {
            snprintf(err, errsz,
                     "section %s has no memory region (no default "
                     "region for it in linker script)", os->name);
            return -1;
        }
        if (!os->nobits && os->cursor > 0 && lidx[i] < 0 &&
            !(ss && ss->has_explicit_lma)) {
            snprintf(err, errsz,
                     "section %s load address has no memory region",
                     os->name);
            return -1;
        }
        if (ss && ss->has_explicit_vma) {
            uint64_t al = os->max_align < 8 ? 8 : os->max_align;
            if (os->vma % al != 0) {
                snprintf(err, errsz,
                         "section %s explicit address 0x%llx is not "
                         "%llu-aligned", os->name,
                         (unsigned long long)os->vma,
                         (unsigned long long)al);
                return -1;
            }
            bool contained = false;
            if (ss->has_vma_region)
                contained = script_extent_in_region(
                    &sc->regions[vidx[i]], os->vma, memsz);
            else
                for (int r = 0; r < sc->region_count && !contained; r++)
                    contained = script_extent_in_region(
                        &sc->regions[r], os->vma, memsz);
            if (!contained) {
                snprintf(err, errsz,
                         "section %s at 0x%llx (size 0x%llx) is outside "
                         "its memory region", os->name,
                         (unsigned long long)os->vma,
                         (unsigned long long)memsz);
                return -1;
            }
        }
        if (ss && ss->has_explicit_lma && !os->nobits) {
            bool contained = false;
            if (ss->has_lma_region && lidx[i] >= 0)
                contained = script_extent_in_region(
                    &sc->regions[lidx[i]], os->lma, os->cursor);
            else
                for (int r = 0; r < sc->region_count && !contained; r++)
                    contained = script_extent_in_region(
                        &sc->regions[r], os->lma, os->cursor);
            if (!contained) {
                snprintf(err, errsz,
                         "section %s load address 0x%llx (size 0x%llx) "
                         "is outside its memory region", os->name,
                         (unsigned long long)os->lma,
                         (unsigned long long)os->cursor);
                return -1;
            }
        }
        for (int j = i + 1; j < 4; j++) {
            ZcOutSec *qs = &L->outsec[j];
            uint64_t qmem = qs->nobits ? qs->memsz : qs->cursor;
            if (qmem && os->vma < qs->vma + qmem &&
                qs->vma < os->vma + memsz) {
                snprintf(err, errsz,
                         "sections %s and %s overlap in memory "
                         "(0x%llx and 0x%llx)", os->name, qs->name,
                         (unsigned long long)os->vma,
                         (unsigned long long)qs->vma);
                return -1;
            }
            if (!os->nobits && !qs->nobits && os->cursor && qs->cursor &&
                os->lma < qs->lma + qs->cursor &&
                qs->lma < os->lma + os->cursor) {
                snprintf(err, errsz,
                         "sections %s and %s overlap in load image "
                         "(LMA 0x%llx and 0x%llx)", os->name, qs->name,
                         (unsigned long long)os->lma,
                         (unsigned long long)qs->lma);
                return -1;
            }
        }
    }
    /* Emit derives RX/RW segment bases from section order; reversed
     * explicit addresses would corrupt the ELF header or strand a
     * section outside its PT_LOAD. */
    if (L->outsec[0].cursor && L->outsec[1].cursor &&
        L->outsec[1].vma < L->outsec[0].vma) {
        snprintf(err, errsz,
                 ".rodata (0x%llx) is placed before .text (0x%llx); "
                 "reversed RX section order is unsupported",
                 (unsigned long long)L->outsec[1].vma,
                 (unsigned long long)L->outsec[0].vma);
        return -1;
    }
    if (L->outsec[2].cursor && L->outsec[3].memsz &&
        L->outsec[3].vma < L->outsec[2].vma) {
        snprintf(err, errsz,
                 ".bss (0x%llx) is placed before .data (0x%llx); "
                 "reversed RW section order is unsupported",
                 (unsigned long long)L->outsec[3].vma,
                 (unsigned long long)L->outsec[2].vma);
        return -1;
    }
    return 0;
}


/* Allocation order: script section order, unnamed sections last in
 * canonical order (1464). */
static void script_alloc_order(const ZcLink *L, int order[4]) {
    for (int i = 0; i < 4; i++) order[i] = i;
    for (int a = 0; a < 4; a++)
        for (int b = a + 1; b < 4; b++) {
            int ka = 100 + order[a], kb = 100 + order[b];
            for (int si = 0; si < L->script.section_count; si++) {
                if (strcmp(L->script.sections[si].name,
                           L->outsec[order[a]].name) == 0) ka = si;
                if (strcmp(L->script.sections[si].name,
                           L->outsec[order[b]].name) == 0) kb = si;
            }
            if (kb < ka) { int t = order[a]; order[a] = order[b]; order[b] = t; }
        }
}

/* Advance the containing region cursor past an explicit load extent,
 * like explicit VMA (1464). */
static void script_advance_lma_cursor(const ZcLinkScript *sc,
                                      uint64_t *reg_curr, uint64_t lma,
                                      uint64_t size) {
    for (int r = 0; r < sc->region_count; r++) {
        uint64_t lo = sc->regions[r].origin;
        uint64_t hi = lo + sc->regions[r].length;
        if (lma >= lo && lma < hi && reg_curr[r] < lma + size)
            reg_curr[r] = lma + size;
    }
}

/* Commons before VMA allocation (928), into the *(COMMON) section
 * when scripted (.bss honored, 1464), else .data. */
static int script_allocate_commons(ZcLink *L, char *err, size_t errsz) {
    for (size_t i = 0; i < L->sym_count; i++) {
        ZcLinkSym *ls = &L->syms[i];
        if (!ls->is_common) continue;
        if (L->gc_sections && !ls->is_referenced) continue;
        uint64_t al = ls->common_align;
        if (al < 8) al = 8;
        if (!is_power_of_two_64(al) || al > ZC_MAX_ALIGN) {
            snprintf(err, errsz,
                     "common symbol `%s' alignment %llu is unsupported "
                     "(not a power of two up to %llu)",
                     ls->name, (unsigned long long)ls->common_align,
                     (unsigned long long)ZC_MAX_ALIGN);
            return -1;
        }
        int cout = script_common_out(L);
        ZcOutSec *d = &L->outsec[cout];
        if (al > d->max_align) d->max_align = al;
        int (*extend)(ZcOutSec *, uint64_t) =
            d->nobits ? outsec_nobits_extend : outsec_zero_extend;
        if (extend(d, align_up(d->cursor, al)) != 0) {
            snprintf(err, errsz, "out of memory");
            return -1;
        }
        ls->sec_off = d->cursor;
        if (extend(d, d->cursor + ls->size) != 0) {
            snprintf(err, errsz, "out of memory");
            return -1;
        }
        if (cout == 3) L->have_bss = true;
    }
    return 0;
}

#endif
