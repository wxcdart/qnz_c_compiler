/* ARM synthesized GOT for R_ARM_GOT_BREL, at the end of .data.
 * Included by linker.c after ZcLink and section routing.
 * Sprint 1463: the reservation is sized from live GOT_BREL demand
 * (one slot per relocation, an upper bound on distinct targets).
 * The old fixed 256-entry table silently wrote offset 0 for targets
 * past the cap, and its unconditional 1 KiB reserve broke tight-RAM
 * links with no GOT use at all. */
#ifndef ZERO_CC_LINKER_ARM_GOT_H
#define ZERO_CC_LINKER_ARM_GOT_H

static int arm_got_reserve(ZcLink *L, char *err, size_t errsz) {
    if (L->machine != EM_ARM) return 0;
    uint64_t demand = 0;
    for (int oi = 0; oi < L->obj_count; oi++) {
        ZcElfObj *o = L->objs[oi];
        for (int si = 0; si < o->shnum; si++) {
            const ZcSection *rs = &o->secs[si];
            if (rs->type != SHT_RELA && rs->type != SHT_REL) continue;
            if (rs->info >= o->shnum) continue;
            if (L->gc_sections && L->sec_live[oi] &&
                !L->sec_live[oi][rs->info]) continue;
            if (outsec_for_section(L, &o->secs[rs->info]) < 0) continue;
            for (size_t r = 0; r < rs->reloc_count; r++)
                if (rs->relocs[r].type == 26 || rs->relocs[r].type == 96) demand++;
        }
    }
    L->arm_got_count = 0;
    L->arm_got_cap = 0;
    L->arm_got_off = 0;
    if (demand == 0) return 0;
    if (demand > UINT32_MAX / 4) {
        snprintf(err, errsz, "too many R_ARM_GOT_BREL relocations");
        return -1;
    }
    L->arm_got_vals = calloc((size_t)demand, sizeof(uint32_t));
    if (!L->arm_got_vals) {
        snprintf(err, errsz, "out of memory");
        return -1;
    }
    uint64_t got_off = (L->outsec[2].cursor + 3) & ~3ULL;
    if (outsec_zero_extend(&L->outsec[2], got_off + demand * 4) != 0) {
        snprintf(err, errsz, "out of memory");
        return -1;
    }
    L->arm_got_off = (uint32_t)got_off;
    L->arm_got_cap = (uint32_t)demand;
    return 0;
}

uint32_t linker_arm_got_slot(ZcLink *L, uint32_t target) {
    for (uint32_t i = 0; i < L->arm_got_count; i++) {
        if (L->arm_got_vals[i] == target) return L->arm_got_off + i * 4;
    }
    if (L->arm_got_count < L->arm_got_cap && L->outsec[2].content) {
        uint32_t idx = L->arm_got_count++;
        L->arm_got_vals[idx] = target;
        uint32_t off = L->arm_got_off + idx * 4;
        uint8_t *p = L->outsec[2].content + off;
        p[0] = (uint8_t)target;
        p[1] = (uint8_t)(target >> 8);
        p[2] = (uint8_t)(target >> 16);
        p[3] = (uint8_t)(target >> 24);
        return off;
    }
    return 0;
}

#endif
