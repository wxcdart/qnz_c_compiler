/* A hosted static link uses a contiguous table at the end of .data. */
#ifndef ZERO_CC_LINKER_INIT_ARRAY_H
#define ZERO_CC_LINKER_INIT_ARRAY_H

static int place_init_arrays(ZcLink *L, char *err, size_t errsz) {
    const size_t slot = L->is_32 ? 4 : 8;
    bool have_array = false;
    for (int oi = 0; oi < L->obj_count; ++oi) {
        const ZcElfObj *obj = L->objs[oi];
        for (int si = 1; si < obj->shnum; ++si) {
            const ZcSection *ins = &obj->secs[si];
            if (!is_default_init_array(ins) || !ins->size || !(ins->flags & SHF_ALLOC)) continue;
            if (L->gc_sections && L->sec_live[oi] && !L->sec_live[oi][si]) continue;
            if (ins->size % slot || ins->addralign > slot) {
                snprintf(err, errsz, "invalid startup array size or alignment");
                return -1;
            }
            if (!have_array) {
                L->init_array_start = align_up(L->outsec[2].cursor, slot);
                if (outsec_zero_extend(&L->outsec[2], L->init_array_start) != 0) {
                    snprintf(err, errsz, "out of memory staging startup array");
                    return -1;
                }
                L->outsec[2].cursor = L->init_array_start;
                have_array = true;
            }
            if (place_input_section(L, oi, si, err, errsz) != 0) return -1;
        }
    }
    if (have_array) L->init_array_end = L->outsec[2].cursor;
    return 0;
}

static void define_init_array_symbols(ZcLink *L) {
    const char *const names[] = {"__init_array_start", "__init_array_end"};
    const uint64_t offsets[] = {L->init_array_start, L->init_array_end};
    for (size_t i = 0; i < 2; ++i) {
        ZcLinkSym *s = sym_find(L, names[i]);
        if (s && s->obj < 0) {
            s->vma = L->outsec[2].vma + offsets[i];
            s->obj = 0;
        }
    }
}
#endif
