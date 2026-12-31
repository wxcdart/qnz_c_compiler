/* Hosted startup arrays: .preinit_array, .init_array, .fini_array
 * (each optionally priority-suffixed) placed contiguously at the end
 * of .data in GNU ld order -- prioritized entries ascending, then
 * unprioritized, input order within a priority.  The runtime runs
 * preinit then init forward and fini in reverse (Sprint 1443;
 * foreign priority/fini/preinit sections were silently dropped). */
#ifndef ZERO_CC_LINKER_INIT_ARRAY_H
#define ZERO_CC_LINKER_INIT_ARRAY_H

typedef struct {
    int obj, sec;
    uint32_t priority;
    size_t order;
} ZcStartupRef;

static int startup_ref_cmp(const void *a, const void *b) {
    const ZcStartupRef *x = a, *y = b;
    if (x->priority != y->priority) return x->priority < y->priority ? -1 : 1;
    return x->order < y->order ? -1 : x->order > y->order;
}

static int place_startup_arrays(ZcLink *L, char *err, size_t errsz) {
    const size_t slot = L->is_32 ? 4 : 8;
    for (int kind = 0; kind < 3; kind++) {
        ZcStartupRef *refs = NULL;
        size_t count = 0, cap = 0;
        for (int oi = 0; oi < L->obj_count; ++oi) {
            const ZcElfObj *obj = L->objs[oi];
            for (int si = 1; si < obj->shnum; ++si) {
                const ZcSection *ins = &obj->secs[si];
                uint32_t priority = 0;
                if (startup_array_kind(ins, &priority) != kind) continue;
                if (!ins->size || !(ins->flags & SHF_ALLOC)) continue;
                if (L->gc_sections && L->sec_live[oi] && !L->sec_live[oi][si])
                    continue;
                if (ins->size % slot || ins->addralign > slot) {
                    free(refs);
                    snprintf(err, errsz,
                             "invalid startup array size or alignment");
                    return -1;
                }
                if (count >= cap) {
                    size_t nc = cap ? cap * 2 : 16;
                    ZcStartupRef *nr = realloc(refs, nc * sizeof(*nr));
                    if (!nr) {
                        free(refs);
                        snprintf(err, errsz, "out of memory staging startup array");
                        return -1;
                    }
                    refs = nr;
                    cap = nc;
                }
                refs[count] = (ZcStartupRef){oi, si, priority, count};
                count++;
            }
        }
        if (count > 1) qsort(refs, count, sizeof(*refs), startup_ref_cmp);
        if (count > 0) {
            L->startup_off[kind][0] = align_up(L->outsec[2].cursor, slot);
            if (outsec_zero_extend(&L->outsec[2],
                                   L->startup_off[kind][0]) != 0) {
                free(refs);
                snprintf(err, errsz, "out of memory staging startup array");
                return -1;
            }
            for (size_t r = 0; r < count; r++) {
                if (place_input_section(L, refs[r].obj, refs[r].sec,
                                        err, errsz) != 0) {
                    free(refs);
                    return -1;
                }
            }
            L->startup_off[kind][1] = L->outsec[2].cursor;
        }
        free(refs);
    }
    return 0;
}

/* Sprint 1484 (Joint 5): x86-64 local-exec TLS in the own linker.
 * .tdata then .tbss placed contiguously at the front of .data, then a
 * 64-byte TCB; TP (FS base, set by zero_rt from __zc_tls_tp) points at
 * the TCB, TLS variables at negative TPOFF32 offsets, stack canary at
 * TP+40 as in glibc.  Other machines / PIE diagnose in place_input. */
static int place_tls_sections(ZcLink *L, char *err, size_t errsz) {
    if (L->baremetal || L->machine != 62) return 0; /* x86-64 only */
    /* __zc_tls_tp pointer slot at the front of .data (0 = no TLS);
     * a slot, not an absolute symbol, so PIE RELATIVE relocation of
     * its address still loads 0. */
    L->tls_slot_off = align_up(L->outsec[2].cursor, 8);
    if (outsec_zero_extend(&L->outsec[2], L->tls_slot_off + 8) != 0) {
        snprintf(err, errsz, "out of memory staging TLS slot");
        return -1;
    }
    bool any = false;
    for (int oi = 0; oi < L->obj_count && !any; oi++)
        for (int si = 1; si < L->objs[oi]->shnum; si++) {
            const ZcSection *ins = &L->objs[oi]->secs[si];
            if (is_tls_section(ins) && ins->size && (ins->flags & SHF_ALLOC) &&
                !(L->gc_sections && L->sec_live[oi] && !L->sec_live[oi][si]))
                any = true;
        }
    if (!any) return 0;
    /* align TLS block start to 16 for TP-relative alignment */
    if (outsec_zero_extend(&L->outsec[2],
                           align_up(L->outsec[2].cursor, 16)) != 0) {
        snprintf(err, errsz, "out of memory staging TLS block");
        return -1;
    }
    for (int pass = 0; pass < 2; pass++) /* .tdata (PROGBITS), then .tbss */
        for (int oi = 0; oi < L->obj_count; oi++)
            for (int si = 1; si < L->objs[oi]->shnum; si++) {
                const ZcSection *ins = &L->objs[oi]->secs[si];
                if (!is_tls_section(ins)) continue;
                if ((ins->type == SHT_NOBITS) != (pass == 1)) continue;
                if (place_input_section(L, oi, si, err, errsz) != 0)
                    return -1;
            }
    uint64_t tp = align_up(L->outsec[2].cursor, 16);
    if (outsec_zero_extend(&L->outsec[2], tp + 64) != 0) {
        snprintf(err, errsz, "out of memory staging TLS block");
        return -1;
    }
    L->tls_tp_off = tp;
    return 0;
}

static void define_tls_symbol(ZcLink *L) {
    ZcLinkSym *s = sym_find(L, "__zc_tls_tp");
    if (!s || s->obj >= 0 || L->baremetal) return;
    s->vma = L->outsec[2].vma + L->tls_slot_off;
    s->obj = 0;
    if (L->tls_tp_off && L->outsec[2].content) {
        uint64_t tp = L->outsec[2].vma + L->tls_tp_off;
        memcpy(L->outsec[2].content + L->tls_slot_off, &tp, 8);
    }
}

static void define_startup_array_symbols(ZcLink *L) {
    static const char *const names[3][2] = {
        {"__preinit_array_start", "__preinit_array_end"},
        {"__init_array_start", "__init_array_end"},
        {"__fini_array_start", "__fini_array_end"},
    };
    for (int kind = 0; kind < 3; kind++) {
        for (int end = 0; end < 2; end++) {
            ZcLinkSym *s = sym_find(L, names[kind][end]);
            if (s && s->obj < 0) {
                s->vma = L->outsec[2].vma + L->startup_off[kind][end];
                s->obj = 0;
            }
        }
    }
}
#endif
